// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#ifndef _WIN32
#include "ddm/document.hpp"

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace ddm::detail {

// Lock the stable parent because rename replaces the target inode.
class DirectoryLock {
public:
    explicit DirectoryLock(const std::filesystem::path& target) {
        using enum DocumentErrorCode;
        fd_ = ::open(target.has_parent_path() ? target.parent_path().c_str() : ".",
                     O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd_ < 0) throw DocumentError{io_error, 0, {}};
        if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
            const auto code = errno == EWOULDBLOCK ? conflict : unsupported_feature;
            ::close(fd_);
            throw DocumentError{code, 0, {}};
        }
    }
    DirectoryLock(const DirectoryLock&) = delete;
    DirectoryLock& operator=(const DirectoryLock&) = delete;
    ~DirectoryLock() { ::close(fd_); }

private:
    int fd_;
};

}  // namespace ddm::detail
#endif
