"""What .github/tools/codeql_results.sh does with each report. It decides if CI fails, so it cannot pass when it has not
read anything.
"""

import json
import subprocess
from pathlib import Path
from typing import Any

import pytest
from version import REPOSITORY

LIBRARY = "build/release/_deps/glfw-src/src/linux_joystick.c"


def result(file: str, line: int) -> dict[str, Any]:
    place = {"artifactLocation": {"uri": file}, "region": {"startLine": line}}
    return {
        "ruleId": "cpp/overrunning-write",
        "message": {"text": "It writes 57 bytes in 33."},
        "locations": [{"physicalLocation": place}],
    }


def report(*results: dict[str, Any]) -> dict[str, Any]:
    run = {"tool": {"driver": {"name": "CodeQL"}}, "automationDetails": {"id": "/language:c-cpp/"}}
    return {"version": "2.1.0", "runs": [run | {"results": list(results)}]}


def write(folder: Path, content: dict[str, Any] | str, name: str = "cpp.sarif") -> Path:
    folder.mkdir(exist_ok=True)
    text = content if isinstance(content, str) else json.dumps(content)
    (folder / name).write_text(text, encoding="utf-8")
    return folder


def run(command: str, *folders: Path) -> tuple[int, str]:
    script = REPOSITORY / ".github/tools/codeql_results.sh"
    process = subprocess.run([script, command, *folders], capture_output=True, text=True, check=False)
    return process.returncode, process.stdout + process.stderr


def test_what_is_in_a_library_is_shown_and_what_is_in_the_project_fails(tmp_path: Path) -> None:
    reports = write(tmp_path / "reports", report(result(LIBRARY, 177), result("src/graphics/image.cpp", 12)))
    of_the_library = f"{LIBRARY}:177: cpp/overrunning-write: It writes 57 bytes in 33.\n"
    of_the_project = "src/graphics/image.cpp:12: cpp/overrunning-write: It writes 57 bytes in 33.\n"

    code, output = run("split", reports, tmp_path / "project")
    assert code == 0
    assert of_the_library in output
    assert of_the_project not in output

    code, output = run("check", tmp_path / "project")
    assert code == 1
    assert of_the_project in output
    assert of_the_library not in output


@pytest.mark.parametrize("results", [[], [result(LIBRARY, 177), result("build/release/_deps/stb-src/stb_image.h", 1)]])
def test_it_passes_when_there_is_nothing_in_the_project(tmp_path: Path, results: list[dict[str, Any]]) -> None:
    reports = write(tmp_path / "reports", report(*results))
    assert run("split", reports, tmp_path / "project")[0] == 0
    assert run("check", tmp_path / "project")[0] == 0


def test_only_the_results_change_in_what_is_published(tmp_path: Path) -> None:
    ours = result("src/graphics/image.cpp", 12)
    reports = write(tmp_path / "reports", report(result(LIBRARY, 177), ours))
    assert run("split", reports, tmp_path / "project")[0] == 0
    assert json.loads((tmp_path / "project/cpp.sarif").read_text(encoding="utf-8")) == report(ours)


@pytest.mark.parametrize(
    "file",
    [
        "build/release/generated/version.cpp",
        "build/release/_deps.cpp",
        "src/build/release/_deps/copy.cpp",
        "third_party/glad/gl.c",
        "file:///usr/include/stdio.h",
    ],
)
def test_nothing_else_is_taken_for_a_library(tmp_path: Path, file: str) -> None:
    reports = write(tmp_path / "reports", report(result(file, 1)))
    assert run("split", reports, tmp_path / "project")[0] == 0
    code, output = run("check", tmp_path / "project")
    assert code == 1
    assert f"{file}:1: " in output


def test_a_result_without_a_file_is_of_the_project(tmp_path: Path) -> None:
    alone = {"ruleId": "cpp/something", "message": {"text": "Nobody knows where."}}
    reports = write(tmp_path / "reports", report(alone))
    assert run("split", reports, tmp_path / "project")[0] == 0
    code, output = run("check", tmp_path / "project")
    assert code == 1
    assert "no file:0: cpp/something: Nobody knows where.\n" in output


@pytest.mark.parametrize(
    "content",
    [
        "",
        "\n",
        "{",
        "[]",
        "{}",
        '{"runs": null}',
        '{"runs": []}',
        '{"runs": [{}]}',
        '{"runs": [{"results": null}]}',
        '{"runs": [{"results": []}, {}]}',
        '{"runs": [{"results": []}]} {"runs": [{"results": []}]}',
    ],
)
def test_a_report_that_says_nothing_is_an_error(tmp_path: Path, content: str) -> None:
    good = report(result(LIBRARY, 177))
    reports = write(write(tmp_path / "reports", good, "a.sarif"), content, "b.sarif")
    for arguments in ((reports, tmp_path / "project"), (reports,)):
        code, output = run("split" if len(arguments) == 2 else "check", *arguments)
        assert code == 1
        assert f"this report cannot be trusted: {reports / 'b.sarif'}" in output


def test_a_folder_without_reports_is_an_error(tmp_path: Path) -> None:
    (tmp_path / "reports").mkdir()
    assert run("split", tmp_path / "reports", tmp_path / "project")[0] == 1
    assert run("check", tmp_path / "reports")[0] == 1
    assert run("check", tmp_path / "missing")[0] == 1


@pytest.mark.parametrize("command", ["", "split", "publish"])
def test_a_command_that_is_not_complete_is_an_error(tmp_path: Path, command: str) -> None:
    code, output = run(command, tmp_path)
    assert code == 2
    assert "usage:" in output
