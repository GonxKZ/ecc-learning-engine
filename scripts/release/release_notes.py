"""Check that a version can be published, and print its notes.

    python3 scripts/release/release_notes.py --tag v0.1.0
    python3 scripts/release/release_notes.py

With --tag, as in a release, the tag, CMakeLists.txt and CHANGELOG.md have to give the same version, and the notes are
its section in CHANGELOG.md. Without it, as in a rehearsal before that section is written, "Unreleased" will do.
"""

import argparse
import os
import re
import sys
from pathlib import Path

from version import REPOSITORY, ReleaseError, project_version


def release_notes(changelog: str, version: str, tag: str | None) -> str:
    if tag is not None and tag != f"v{version}":
        raise ReleaseError(
            f'the tag is "{tag}" and the version in CMakeLists.txt is {version}: it has to be "v{version}"'
        )
    parts = re.split(r"^## (.+)$", changelog, flags=re.MULTILINE)
    sections = dict(zip(parts[1::2], parts[2::2], strict=True))
    heading = re.compile(rf"{re.escape(version)}(?: - \d{{4}}-\d{{2}}-\d{{2}})?")
    title = next((title for title in sections if heading.fullmatch(title)), None)
    if title is None and tag is None and "Unreleased" in sections:
        title = "Unreleased"
    if title is None:
        wanted = f'"## {version}"' if tag else f'"## {version}" or "## Unreleased"'
        raise ReleaseError(f"CHANGELOG.md has no section {wanted}. It has: {', '.join(sections)}")
    notes = sections[title].strip()
    if not notes:
        raise ReleaseError(f'the section "## {title}" of CHANGELOG.md is empty')
    return notes


def main(arguments: list[str], repository: Path = REPOSITORY) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--tag", help="the tag that is going to be published")
    tag: str | None = parser.parse_args(arguments).tag
    try:
        changelog = (repository / "CHANGELOG.md").read_text(encoding="utf-8")
        print(release_notes(changelog, project_version(repository), tag))
    except ReleaseError as error:
        # GitHub shows what begins like this at the top of the page of the run.
        prefix = "::error::" if os.environ.get("GITHUB_ACTIONS") == "true" else "error: "
        print(f"{prefix}{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
