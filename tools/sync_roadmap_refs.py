#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
"""Synchronize or check exact architecture references in ROADMAP.md and AGENTS.md."""
import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADING = re.compile(r"^#{2,6} (\d+(?:\.\d+)*)\. ")
TASK = re.compile(r"^\s*- \[[ x]\] (\d+(?:\.\d+)*) ")
REF = re.compile(r" — \[Architecture L\d+(?:–L\d+)?\]\(ARCHITECTURE\.md#L\d+(?:-L\d+)?\)$")


def ranges(architecture):
    lines = architecture.splitlines()
    starts = []
    in_fence = False
    end = len(lines)
    for i, line in enumerate(lines):
        if line.startswith("```"):
            in_fence = not in_fence
        if in_fence:
            continue
        if line.startswith("## Appendix"):
            end = i
            break
        match = HEADING.match(line)
        if match:
            starts.append((match.group(1), i))
    result = {}
    for n, (identity, start) in enumerate(starts):
        if identity in result:
            raise ValueError(f"duplicate architecture heading {identity}")
        stop = starts[n + 1][1] if n + 1 < len(starts) else end
        # Stop at an intervening unnumbered heading, excluding any fenced code.
        fenced = False
        for j in range(start + 1, stop):
            if lines[j].startswith("```"):
                fenced = not fenced
            if not fenced and re.match(r"^#{1,6} ", lines[j]):
                stop = j
                break
        while stop > start + 1 and not lines[stop - 1].strip():
            stop -= 1
        result[identity] = (start + 1, stop)
    return result


def synchronize(architecture, roadmap):
    locations = ranges(architecture)
    seen = set()
    output = []
    for line in roadmap.splitlines(keepends=True):
        raw = line.rstrip("\r\n")
        newline = line[len(raw):]
        match = TASK.match(raw)
        if match:
            identity = match.group(1)
            if identity in seen or identity not in locations:
                raise ValueError(f"duplicate or missing task heading {identity}")
            seen.add(identity)
            start, end = locations[identity]
            label = f"L{start}" if start == end else f"L{start}–L{end}"
            anchor = f"L{start}" if start == end else f"L{start}-L{end}"
            raw = REF.sub("", raw) + f" — [Architecture {label}](ARCHITECTURE.md#{anchor})"
        output.append(raw + newline)
    if not seen:
        raise ValueError("no numbered roadmap tasks")
    return "".join(output), len(seen)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="fail if references need regeneration")
    args = parser.parse_args()
    arch = (ROOT / "ARCHITECTURE.md").read_text(encoding="utf-8")
    path = ROOT / "ROADMAP.md"
    old = path.read_text(encoding="utf-8")
    agent_path = ROOT / "AGENTS.md"
    old_agent = agent_path.read_text(encoding="utf-8")
    try:
        updated, count = synchronize(arch, old)
        first_section = ranges(arch).get("1")
        if first_section is None or first_section[0] <= 1:
            raise ValueError("missing shared architecture preamble")
        preamble_end = first_section[0] - 1
        def sync_preamble(text):
            return re.sub(r"ARCHITECTURE\.md#L1-L\d+",
                          f"ARCHITECTURE.md#L1-L{preamble_end}", text)
        updated = sync_preamble(updated)
        updated_agent = sync_preamble(old_agent)
    except ValueError as error:
        parser.error(str(error))
    if args.check and (updated != old or updated_agent != old_agent):
        parser.exit(1, "Architecture references are stale; run python3 tools/sync_roadmap_refs.py\n")
    if not args.check:
        if updated != old:
            path.write_text(updated, encoding="utf-8")
        if updated_agent != old_agent:
            agent_path.write_text(updated_agent, encoding="utf-8")
    print(f"{count} numbered architecture references and shared preamble verified")


if __name__ == "__main__":
    main()
