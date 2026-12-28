"""Print the version of ECScope. CMakeLists.txt gives it, and nothing else repeats it."""

import re
from pathlib import Path

REPOSITORY = Path(__file__).resolve().parents[2]


class ReleaseError(Exception):
    """A reason not to publish, written for the person who has to correct it."""


def project_version(repository: Path) -> str:
    text = (repository / "CMakeLists.txt").read_text(encoding="utf-8")
    found = re.search(r"^project\(ECScope\s+VERSION (\d+\.\d+\.\d+)\s", text, re.MULTILINE)
    if found is None:
        raise ReleaseError("CMakeLists.txt does not have project(ECScope VERSION <major>.<minor>.<patch>")
    return found[1]


if __name__ == "__main__":
    print(project_version(REPOSITORY))
