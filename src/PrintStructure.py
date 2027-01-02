
from pathlib import Path

ROOT = Path(__file__).parent


def print_structure(directory: Path, indent: int = 0):
    entries = sorted(
        directory.iterdir(),
        key=lambda p: (p.is_file(), p.name.lower())
    )

    for entry in entries:
        prefix = "    " * indent

        if entry.is_dir():
            print(f"{prefix}{entry.name}/")
            print_structure(entry, indent + 1)
        elif entry.name != Path(__file__).name:
            print(f"{prefix}{entry.name}")


if __name__ == "__main__":
    print(f"{ROOT.name}/")
    print_structure(ROOT)
