"""Print the version of ECScope, which only CMakeLists.txt gives. It also has what the scripts of this folder share."""

import os
import re
import sys
from collections.abc import Callable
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


def print_result(command: Callable[[], str]) -> int:
    """Print what the command returns, or the reason if it is an error. Return the exit code."""
    try:
        print(command())
    except ReleaseError as error:
        # GitHub shows what begins like this at the top of the page of the run.
        prefix = "::error::" if os.environ.get("GITHUB_ACTIONS") == "true" else "error: "
        print(f"{prefix}{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(print_result(lambda: project_version(REPOSITORY)))
