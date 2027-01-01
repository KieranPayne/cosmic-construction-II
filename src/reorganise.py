
from pathlib import Path
import re

SRC = Path("src").resolve()
EXTENSIONS = {".cpp", ".hpp", ".h", ".cc", ".cxx"}
DRY_RUN = False

INCLUDE_PATTERN = re.compile(
    r'^(\s*#\s*include\s*)"([^"]+)"',
    re.MULTILINE
)


def main():
    files = [
        p for p in SRC.rglob("*")
        if p.is_file()
        and p.suffix.lower() in EXTENSIONS
        and "imgui" not in p.parts
        and "RmlUi_Backend" not in p.parts
    ]

    # Index project headers by filename.
    headers = {}
    for path in files:
        if path.suffix.lower() in {".hpp", ".h"}:
            headers.setdefault(path.name, []).append(path)

    changes = 0
    unresolved = []
    ambiguous = []

    for source in files:
        original = source.read_text(encoding="utf-8")
        updated = original

        def replace_include(match):
            nonlocal changes

            include = match.group(2)
            include_path = Path(include)

            # First check whether it already resolves relative
            # to the including file.
            local_target = (source.parent / include_path).resolve()

            if local_target.is_file():
                return match.group(0)

            # Then check whether it was written relative to src.
            src_target = (SRC / include_path).resolve()

            if src_target.is_file():
                target = src_target
            else:
                # Finally, try finding the header by filename.
                candidates = headers.get(include_path.name, [])

                if len(candidates) == 0:
                    unresolved.append((source, include))
                    return match.group(0)

                if len(candidates) > 1:
                    ambiguous.append((source, include, candidates))
                    return match.group(0)

                target = candidates[0]

            # Calculate the path from the including file's folder.
            relative = Path(
                __import__("os").path.relpath(
                    target, source.parent
                )
            )

            new_include = relative.as_posix()

            if new_include != include:
                changes += 1
                print(f"{source.relative_to(SRC)}")
                print(f"  {include} -> {new_include}")

            return f'{match.group(1)}"{new_include}"'

        updated = INCLUDE_PATTERN.sub(replace_include, updated)

        if updated != original and not DRY_RUN:
            source.write_text(updated, encoding="utf-8")

    print(f"\nUpdated includes: {changes}")

    if unresolved:
        print(f"\nUnresolved includes ({len(unresolved)}):")
        for source, include in unresolved:
            print(f"  {source.relative_to(SRC)}: {include}")

    if ambiguous:
        print(f"\nAmbiguous includes ({len(ambiguous)}):")
        for source, include, candidates in ambiguous:
            print(f"  {source.relative_to(SRC)}: {include}")
            for candidate in candidates:
                print(f"    -> {candidate.relative_to(SRC)}")


if __name__ == "__main__":
    main()
