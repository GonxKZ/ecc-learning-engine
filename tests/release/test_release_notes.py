from pathlib import Path

import pytest
from release_notes import main, release_notes
from version import ReleaseError, project_version

REPOSITORY = Path(__file__).resolve().parents[2]

CHANGELOG = """\
# Changelog

What changes for those who use it.

## Unreleased

- It can fly.

## 0.2.0 - 2027-03-01

### Added

- It can run.

### Fixed

- It no longer falls.

## 0.1.0 - 2027-01-15

- It can walk.
"""


def project(folder: Path, version: str, changelog: str) -> Path:
    cmake = f"cmake_minimum_required(VERSION 3.25)\n\nproject(ECScope\n  VERSION {version}\n  LANGUAGES CXX)\n"
    (folder / "CMakeLists.txt").write_text(cmake, encoding="utf-8")
    (folder / "CHANGELOG.md").write_text(changelog, encoding="utf-8")
    return folder


def test_the_notes_are_the_text_of_that_version_and_no_other() -> None:
    assert release_notes(CHANGELOG, "0.1.0", tag="v0.1.0") == "- It can walk."
    assert release_notes(CHANGELOG, "0.2.0", tag="v0.2.0") == (
        "### Added\n\n- It can run.\n\n### Fixed\n\n- It no longer falls."
    )


def test_the_date_is_optional() -> None:
    assert release_notes("## 1.0.0\n\n- Stable.\n", "1.0.0", tag="v1.0.0") == "- Stable."


def test_a_version_that_is_missing_is_an_error_that_says_which_ones_there_are() -> None:
    with pytest.raises(ReleaseError, match=r'no section "## 0\.3\.0".*Unreleased, 0\.2\.0 - 2027-03-01, 0\.1\.0'):
        release_notes(CHANGELOG, "0.3.0", tag="v0.3.0")


@pytest.mark.parametrize("title", ["0.1.0.1", "0.1.01", "10.1.0", "0x1y0", "0.1.0-rc.1", "0.1.0 soon"])
def test_a_similar_version_is_not_enough(title: str) -> None:
    with pytest.raises(ReleaseError, match="no section"):
        release_notes(f"## {title}\n\n- Text.\n", "0.1.0", tag="v0.1.0")


@pytest.mark.parametrize("tag", ["v0.1.0", "0.2.0", "v0.2", "v0.2.0-rc.1", "vv0.2.0", ""])
def test_a_tag_that_is_not_the_version_is_an_error_that_says_both(tag: str) -> None:
    with pytest.raises(ReleaseError, match=rf'the tag is "{tag}".*has to be "v0\.2\.0"'):
        release_notes(CHANGELOG, "0.2.0", tag=tag)


def test_a_section_without_text_is_an_error() -> None:
    with pytest.raises(ReleaseError, match="is empty"):
        release_notes("## 0.2.0 - 2027-03-01\n\n## 0.1.0\n\n- Text.\n", "0.2.0", tag="v0.2.0")


def test_a_tag_is_not_published_with_the_text_of_unreleased() -> None:
    with pytest.raises(ReleaseError, match="no section"):
        release_notes("## Unreleased\n\n- It can fly.\n", "0.1.0", tag="v0.1.0")


def test_a_rehearsal_without_a_tag_takes_the_text_of_unreleased() -> None:
    assert release_notes(CHANGELOG, "0.3.0", tag=None) == "- It can fly."


def test_a_rehearsal_prefers_the_section_of_its_version() -> None:
    assert release_notes(CHANGELOG, "0.2.0", tag=None).startswith("### Added")


def test_a_rehearsal_with_nothing_to_say_is_an_error() -> None:
    with pytest.raises(ReleaseError, match="Unreleased"):
        release_notes("## 0.1.0\n\n- Text.\n", "0.3.0", tag=None)


def test_the_command_prints_the_notes(tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
    assert main(["--tag", "v0.1.0"], project(tmp_path, "0.1.0", CHANGELOG)) == 0
    assert capsys.readouterr().out == "- It can walk.\n"


def test_the_command_fails_and_prints_only_the_reason(
    tmp_path: Path, capsys: pytest.CaptureFixture[str], monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.delenv("GITHUB_ACTIONS", raising=False)
    assert main(["--tag", "v0.9.0"], project(tmp_path, "0.1.0", CHANGELOG)) == 1
    output = capsys.readouterr()
    assert output.out == ""
    assert (
        output.err == 'error: the tag is "v0.9.0" and the version in CMakeLists.txt is 0.1.0: it has to be "v0.1.0"\n'
    )


def test_in_github_the_reason_is_shown_in_the_page_of_the_run(
    tmp_path: Path, capsys: pytest.CaptureFixture[str], monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setenv("GITHUB_ACTIONS", "true")
    assert main(["--tag", "v0.9.0"], project(tmp_path, "0.1.0", CHANGELOG)) == 1
    assert capsys.readouterr().err.startswith("::error::the tag is")


def test_the_version_is_the_one_of_cmake(tmp_path: Path) -> None:
    assert project_version(project(tmp_path, "12.0.34", CHANGELOG)) == "12.0.34"


def test_a_project_without_a_version_is_an_error(tmp_path: Path) -> None:
    (tmp_path / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(ECScope LANGUAGES CXX)\n", encoding="utf-8"
    )
    with pytest.raises(ReleaseError, match=r"CMakeLists\.txt"):
        project_version(tmp_path)


def test_this_repository_can_be_rehearsed(capsys: pytest.CaptureFixture[str]) -> None:
    assert main([], REPOSITORY) == 0
    assert capsys.readouterr().out.strip()
