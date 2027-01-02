#!/usr/bin/env python3
"""
Repair quoted C/C++ include paths beneath the directory containing this script.

For each #include "..." directive:
  1. Ignore the directory portion of the existing include path.
  2. Find files beneath src with the same filename.
  3. If exactly one match exists, calculate the correct relative path from
     the including file to that target and replace the quoted path.
  4. Leave missing or ambiguous filenames unchanged.

Place this script directly inside src and run:
    python fix_include_paths.py

The script edits files in place. It only changes quoted #include directives.
"""

from pathlib import Path
import re
from collections import defaultdict

ROOT = Path(__file__).resolve().parent
SCRIPT_PATH = Path(__file__).resolve()

# Matches: #include "some/path/header.hpp"
INCLUDE_RE = re.compile(
    r'^(\s*#\s*include\s*")([^"]+)(".*)$'
)


def collect_files(root: Path):
    """Return all regular files beneath root, excluding this script."""
    return [
        path
        for path in root.rglob("*")
        if path.is_file() and path.resolve() != SCRIPT_PATH
    ]


def build_filename_index(files):
    """Map each filename to every file with that name."""
    index = defaultdict(list)

    for path in files:
        index[path.name].append(path)

    return index


def correct_include_path(source: Path, old_include: str, index):
    """
    Resolve an include by its filename, ignoring incorrect existing folders.
    Return (new_path, status).
    """
    # Handle both Windows and POSIX separators in the existing include.
    filename = old_include.replace("\\", "/").rsplit("/", 1)[-1]

    matches = index.get(filename, [])

    if not matches:
        return old_include, "missing"

    if len(matches) > 1:
        return old_include, "ambiguous"

    target = matches[0]

    # Relative path from the directory containing the source file to target.
    relative = Path(
        __import__("os").path.relpath(target, start=source.parent)
    )

    # C/C++ include paths conventionally use forward slashes.
    return relative.as_posix(), "ok"


def main():
    files = collect_files(ROOT)
    index = build_filename_index(files)

    changed_files = 0
    changed_includes = 0
    missing = []
    ambiguous = []

    for source in files:
        # Only text files can contain source-code include directives.
        try:
            original = source.read_text(encoding="utf-8")
        except (UnicodeDecodeError, OSError):
            continue

        lines = original.splitlines(keepends=True)
        updated_lines = []
        file_changed = False

        for line_number, line in enumerate(lines, start=1):
            # Preserve the line ending separately from the directive.
            content = line.rstrip("\r\n")
            ending = line[len(content):]

            match = INCLUDE_RE.match(content)
            if not match:
                updated_lines.append(line)
                continue

            old_include = match.group(2)
            new_include, status = correct_include_path(
                source, old_include, index
            )

            if status == "missing":
                missing.append((source, line_number, old_include))
            elif status == "ambiguous":
                ambiguous.append((source, line_number, old_include))
            elif new_include != old_include:
                updated_lines.append(
                    match.group(1) + new_include + match.group(3) + ending
                )
                file_changed = True
                changed_includes += 1
                print(
                    f"UPDATED {source.relative_to(ROOT)}:{line_number}\n"
                    f"    {old_include} -> {new_include}"
                )
                continue

            updated_lines.append(line)

        if file_changed:
            source.write_text("".join(updated_lines), encoding="utf-8")
            changed_files += 1

    print("\nFinished.")
    print(f"Files changed: {changed_files}")
    print(f"Include paths corrected: {changed_includes}")
    print(f"Missing targets: {len(missing)}")
    print(f"Ambiguous filenames: {len(ambiguous)}")

    if missing:
        print("\nIncludes whose target filename was not found:")
        for source, line_number, include in missing:
            print(f"  {source.relative_to(ROOT)}:{line_number}: {include}")

    if ambiguous:
        print("\nIncludes whose filename exists in multiple locations:")
        for source, line_number, include in ambiguous:
            print(f"  {source.relative_to(ROOT)}:{line_number}: {include}")


if __name__ == "__main__":
    main()
