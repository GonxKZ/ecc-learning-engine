"""A version is only published from main. The repositories of these tests are real, and a folder takes the place of
GitHub.
"""

import os
import subprocess
from pathlib import Path

import pytest
from version import REPOSITORY

# Nothing of the configuration of this computer, such as its hooks.
ENVIRONMENT = os.environ | {
    "GIT_CONFIG_GLOBAL": os.devnull,
    "GIT_CONFIG_NOSYSTEM": "1",
    "GIT_AUTHOR_NAME": "Somebody",
    "GIT_AUTHOR_EMAIL": "somebody@example.org",
    "GIT_COMMITTER_NAME": "Somebody",
    "GIT_COMMITTER_EMAIL": "somebody@example.org",
}


def git(folder: Path, *arguments: str | Path) -> str:
    command = ["git", *arguments]
    return subprocess.run(command, cwd=folder, env=ENVIRONMENT, capture_output=True, text=True, check=True).stdout


def check(folder: Path) -> tuple[int, str]:
    script = REPOSITORY / "scripts/release/check_commit.sh"
    result = subprocess.run([script], cwd=folder, env=ENVIRONMENT, capture_output=True, text=True, check=False)
    return result.returncode, result.stdout + result.stderr


@pytest.fixture
def clone(tmp_path: Path) -> Path:
    """Clone a project after the branch "version" has been squashed in main."""
    github = tmp_path / "github"
    git(tmp_path, "init", "--initial-branch=main", github)
    git(github, "commit", "--allow-empty", "--message=Begin")
    git(github, "switch", "--create", "version")
    (github / "CHANGELOG.md").write_text("## 0.1.0\n", encoding="utf-8")
    git(github, "add", "CHANGELOG.md")
    git(github, "commit", "--message=Write the version")
    git(github, "switch", "main")
    git(github, "merge", "--squash", "version")
    git(github, "commit", "--message=Write the version (#1)")
    git(tmp_path, "clone", github, "clone")
    return tmp_path / "clone"


@pytest.mark.parametrize("commit", ["origin/main", "origin/main~1"])
def test_a_commit_of_main_can_be_published(clone: Path, commit: str) -> None:
    git(clone, "checkout", "--detach", commit)
    assert check(clone) == (0, "")


def test_the_commit_that_stays_in_the_branch_after_a_squash_cannot(clone: Path) -> None:
    git(clone, "checkout", "--detach", "origin/version")
    assert git(clone, "diff", "origin/main") == ""  # No other check can tell them apart: the files are the same.
    code, output = check(clone)
    assert code == 1
    assert output.startswith(f"{git(clone, 'rev-parse', 'HEAD').strip()} is not in main")


def test_without_main_there_is_nothing_to_compare_with(clone: Path) -> None:
    git(clone, "update-ref", "-d", "refs/remotes/origin/main")
    assert check(clone)[0] == 1
