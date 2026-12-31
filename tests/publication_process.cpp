// SPDX-License-Identifier: LGPL-3.0-only
// DDM-04, 2026-12-27. Linux process and interruption tests only.
#include "ddm/mapped_edit.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace ddm;
namespace fs = std::filesystem;
using Bytes = std::vector<std::byte>;

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "publication process %ld: %s\n", static_cast<long>(getpid()), message);
        std::exit(EXIT_FAILURE);
    }
}

enum class Phase { none, created, partial, written, flushed, staged, visible, synced };
Phase pause_at = Phase::none;
int stage_fd = -1;

void checkpoint(Phase point) {
    if (pause_at == point) {
        raise(SIGSTOP);
        _exit(99); // The parent must kill this process without stack unwinding.
    }
}

Bytes candidate(unsigned char fill) {
    const Bytes payload(256 * 1024, static_cast<std::byte>(fill));
    const std::array fields{StandardField{1, "payload", ValueType::bytes, payload}};
    return std::get<Bytes>(encode_standard_fields_v1_1(fields));
}

Bytes observe(const fs::path& path, const Bytes& a, const Bytes& b) {
    std::ifstream file(path, std::ios::binary);
    Bytes bytes(a.size());
    require(file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) &&
            file.peek() == EOF && (bytes == a || bytes == b), "missing, truncated or mixed snapshot");
    require(!std::get<DocumentReader>(DocumentReader::open_memory(bytes)).validate_all(),
            "snapshot failed validation");
    return bytes;
}

void signal_peer(int fd, char value) {
    require(send(fd, &value, 1, MSG_NOSIGNAL) == 1, "send barrier");
}

char receive(int fd) {
    char value{};
    require(recv(fd, &value, 1, 0) == 1, "receive barrier");
    return value;
}

void reap(pid_t child) {
    int status{};
    require(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
            "worker exit");
}

// Both writers and two reopening readers must finish the current round
// before the coordinator permits another replacement.
void race(const fs::path& path, const Bytes& a, const Bytes& b, int rounds) {
    std::array<int, 4> peers{};
    std::array<pid_t, 4> children{};
    for (std::size_t i = 0; i < peers.size(); ++i) {
        int pair[2];
        require(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) == 0, "create barrier");
        const auto child = fork();
        require(child >= 0, "fork competitor");
        if (!child) {
            alarm(90);
            close(pair[0]);
            for (std::size_t j = 0; j < i; ++j) close(peers[j]);
            const auto& version = i == 0 ? a : b;
            const int fd = pair[1];
            signal_peer(fd, 'R');
            require(receive(fd) == 'C', "start creation");
            if (i < 2) {
                const auto err = publish_snapshot(path, version);
                require(!err || err->code == DocumentErrorCode::destination_exists, "fresh writer status");
                signal_peer(fd, err ? 'L' : 'W');
            } else {
                signal_peer(fd, 'R');
            }
            for (int step = 0; step < rounds; ++step) {
                require(receive(fd) == 'G', "start round");
                if (i < 2) {
                    require(!publish_document(path, version), "replacement failed");
                } else {
                    for (int n = 0; n < 3; ++n) observe(path, a, b);
                }
                signal_peer(fd, 'D');
            }
            _exit(0);
        }
        close(pair[1]);
        peers[i] = pair[0];
        children[i] = child;
    }
    for (int fd : peers) require(receive(fd) == 'R', "ready");
    for (int fd : peers) signal_peer(fd, 'C');
    const auto first = receive(peers[0]);
    const auto second = receive(peers[1]);
    require((first == 'W' && second == 'L') || (first == 'L' && second == 'W'), "single winner");
    require(receive(peers[2]) == 'R' && receive(peers[3]) == 'R', "readers ready");
    const auto winner = observe(path, a, b);
    require(winner == (first == 'W' ? a : b), "wrong winning bytes");
    const auto retained = std::get<DocumentReader>(DocumentReader::open_file(path));
    for (int step = 0; step < rounds; ++step) {
        for (int fd : peers) signal_peer(fd, 'G');
        for (int fd : peers) require(receive(fd) == 'D', "round completed");
        observe(path, a, b);
    }
    for (int fd : peers) close(fd);
    for (auto child : children) reap(child);
    const auto old = std::get<std::optional<FieldValue>>(retained.field(1));
    const auto expected = std::get<DocumentReader>(DocumentReader::open_memory(winner));
    require(old && old->bytes == std::get<std::optional<FieldValue>>(expected.field(1))->bytes,
            "retained handle changed");
}

// 5.2.7. Suspend a real conditional writer just before rename, while
// its baseline still matches the file and only the lock prevents loss.
int rename_barrier = -1;
bool rename_denied = false;

void field_race(const fs::path& path, const Bytes& a, const Bytes& b, bool deny) {
    require(!publish_document(path, a), "field baseline");
    auto stale = std::get<MappedEdit>(MappedEdit::open_conditional(path));
    int pair[2];
    require(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0, "field barrier");
    const auto change = [&](unsigned char fill) {
        const Bytes payload(256 * 1024, static_cast<std::byte>(fill));
        const std::array changes{FieldMutation{1, payload}};
        return commit_standard_fields_if_unchanged(path, a, {{}, {}, changes}, WidthGrowthPolicy::reject);
    };
    const auto child = fork();
    require(child >= 0, "fork field writer");
    if (!child) {
        alarm(10);
        close(pair[0]);
        rename_barrier = pair[1];
        const auto result = change(0xaa);
        if (deny) {
            const auto* error = std::get_if<DocumentError>(&result);
            _exit(rename_denied && error && error->code == DocumentErrorCode::io_error ? 0 : 1);
        }
        _exit(std::holds_alternative<WidthPlanOutcome>(result) ? 0 : 1);
    }
    close(pair[1]);
    require(receive(pair[0]) == 'S', "writer staged");
    require(observe(path, a, b) == a, "reader before rename");
    require(std::get<DocumentError>(change(0x33)).code == DocumentErrorCode::conflict,
            "second field writer must conflict");
    auto blocked = stale.commit(path, EditPolicy::replace_if_unchanged);
    require(blocked && blocked->code == DocumentErrorCode::conflict && stale.active(),
            "mapped writer shares directory lock");
    auto retained = std::get<FileSource>(FileSource::open(path));
    signal_peer(pair[0], deny ? 'D' : 'R');
    close(pair[0]);
    reap(child);
    const auto clean = [&] {
        return std::distance(fs::directory_iterator(path.parent_path()), fs::directory_iterator{}) == 1;
    };
    if (deny) {
        require(observe(path, a, b) == a && clean(), "failed rename changed original or leaked stage");
        require(std::holds_alternative<WidthPlanOutcome>(change(0x33)), "retry competing update");
    }
    const auto winner = deny ? candidate(0x33) : b;
    require(observe(path, a, winner) == winner && clean(), "winning field snapshot");
    Bytes old(a.size());
    require(!retained.read_at(0, old) && old == a, "old reader across field race");
    auto outdated = stale.commit(path, EditPolicy::replace_if_unchanged);
    require(outdated && outdated->code == DocumentErrorCode::conflict && stale.active() &&
            observe(path, a, winner) == winner, "mapped writer detects field replacement");
}

void conditional(const fs::path& path, const Bytes& a, const Bytes& b) {
    require(!publish_document(path, a), "conditional baseline");
    auto stale = std::get<MappedEdit>(MappedEdit::open_conditional(path));
    const auto child = fork();
    require(child >= 0, "fork conditional writer");
    if (!child) {
        alarm(10);
        auto edit = std::get<MappedEdit>(MappedEdit::open_conditional(path));
        std::ranges::copy(b, edit.bytes().begin());
        _exit(edit.commit(path, EditPolicy::replace_if_unchanged) ? 1 : 0);
    }
    reap(child);
    const auto err = stale.commit(path, EditPolicy::replace_if_unchanged);
    require(err && err->code == DocumentErrorCode::conflict && stale.active() &&
            observe(path, a, b) == b, "stale conditional writer");
}

void interrupt(const fs::path& path, const Bytes& a, const Bytes& b, Phase phase) {
    require(!publish_durable_document(path, a), "crash baseline");
    const auto parent = getpid();
    const auto child = fork();
    require(child >= 0, "fork interrupted writer");
    if (!child) {
        alarm(10);
        // A stopped process cannot run its alarm handler. Do not orphan
        // it if the test coordinator is itself terminated.
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent) _exit(96);
        pause_at = phase;
        static_cast<void>(publish_durable_document(path, b));
        _exit(98);
    }
    int status{};
    require(waitpid(child, &status, WUNTRACED) == child && WIFSTOPPED(status) &&
            WSTOPSIG(status) == SIGSTOP, "did not reach requested phase");
    const bool published = phase == Phase::visible || phase == Phase::synced;
    const auto& expected = published ? b : a;
    const bool matching = observe(path, a, b) == expected;
    require(kill(child, SIGKILL) == 0 && waitpid(child, &status, 0) == child &&
            WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL, "simulated process loss");
    require(matching && observe(path, a, b) == expected, "visibility across process death");
    fs::path orphan;
    for (const auto& entry : fs::directory_iterator(path.parent_path())) {
        if (entry.path() == path) continue;
        require(orphan.empty() && entry.path().filename().string().starts_with(".ddm-"),
                "unexpected file after interruption");
        orphan = entry.path();
    }
    require(orphan.empty() == published, "unexpected orphan count");
    require(!publish_durable_document(path, b) && observe(path, a, b) == b, "recovery retry");
    if (!orphan.empty()) {
        const auto size = phase == Phase::created ? 0 : phase == Phase::partial ? 1 : b.size();
        require(fs::file_size(orphan) == size,
                "retry changed abandoned stage");
        fs::remove(orphan); // Only this isolated coordinator knows its dead child owned it.
    }
}
} // namespace

extern "C" {
int __real_mkostemp(char*, int);
int __wrap_mkostemp(char* name, int flags) {
    stage_fd = __real_mkostemp(name, flags);
    if (stage_fd >= 0) checkpoint(Phase::created);
    return stage_fd;
}
ssize_t __real_write(int, const void*, size_t);
ssize_t __wrap_write(int fd, const void* bytes, size_t count) {
    if (pause_at == Phase::partial && fd == stage_fd && count > 1) {
        if (__real_write(fd, bytes, 1) == 1) checkpoint(Phase::partial);
        _exit(97);
    }
    return __real_write(fd, bytes, count);
}
int __real_fsync(int);
int __wrap_fsync(int fd) {
    struct stat info{};
    if (fstat(fd, &info) != 0) return -1;
    const bool directory = S_ISDIR(info.st_mode);
    if (fd == stage_fd && !directory) checkpoint(Phase::written);
    const int result = __real_fsync(fd);
    if (result == 0) checkpoint(directory ? Phase::synced : Phase::flushed);
    return result;
}
int __real_rename(const char*, const char*);
int __wrap_rename(const char* from, const char* to) {
    if (rename_barrier >= 0) {
        signal_peer(rename_barrier, 'S');
        const auto action = receive(rename_barrier);
        if (action == 'D') {
            rename_denied = true;
            errno = EACCES;
            return -1;
        }
        require(action == 'R', "resume field writer");
    }
    checkpoint(Phase::staged);
    const int result = __real_rename(from, to);
    if (result == 0) checkpoint(Phase::visible);
    return result;
}
}

int main(int argc, char** argv) {
    require(argc == 2 || argc == 3, "pass a fresh directory and optional rounds");
    const int rounds = argc == 3 ? std::stoi(argv[2]) : 8;
    require(rounds > 0 && rounds <= 1000, "rounds must be 1..1000");
    alarm(100);
    const fs::path directory(argv[1]);
    require(fs::create_directory(directory), "fresh private test directory required");
    const auto path = directory / "current.ddm";
    const auto a = candidate(0x55);
    const auto b = candidate(0xaa);
    race(path, a, b, rounds);
    conditional(path, a, b);
    field_race(path, a, b, false);
    field_race(path, a, b, true);
    for (auto point : {Phase::created, Phase::partial, Phase::written, Phase::flushed,
                       Phase::staged, Phase::visible, Phase::synced}) {
        interrupt(path, a, b, point);
    }
    require(fs::remove(path) && fs::remove(directory), "clean scratch directory");
    std::printf("rounds=%d replacements=%d reader_checks=%d crashes=7 conflicts=8 bytes=%zu\n",
                rounds, rounds*2, rounds*6, a.size());
}
