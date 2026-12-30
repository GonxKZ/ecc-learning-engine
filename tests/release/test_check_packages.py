"""What scripts/release/check_packages.sh has to notice. The workflow of the release runs it with real packages."""

import hashlib
import io
import json
import subprocess
import tarfile
from collections.abc import Callable
from pathlib import Path

import pytest
from version import REPOSITORY

SOURCES = "ecscope-0.1.0"
LINUX = "ecscope-0.1.0-linux-x86_64"
CONSOLE = f"{LINUX}/bin/ecscope_console"
MINIMAL = f"{LINUX}/bin/ecscope_minimal"
LIBRARY = f"{LINUX}/lib/libecscope_ecs.a"


def release(
    folder: Path,
    change: Callable[[dict[str, str]], object] = lambda files: None,
    mark: Callable[[tarfile.TarInfo], object] = lambda entry: None,
) -> None:
    """Write a release whose programs are only scripts, after changing the files that go in its packages. The last
    argument changes what the package says of each file.
    """
    files = {CONSOLE: "#!/bin/sh\necho 'ECScope 0.1.0'\n", f"{SOURCES}/src/ecs/CMakeLists.txt": "", LIBRARY: ""}
    for file in ("LICENSE", "THIRD_PARTY_NOTICES.md", "third_party/licenses/tool.md"):
        files[f"{SOURCES}/{file}"] = files[f"{LINUX}/share/doc/ECScope/{file}"] = f"The text of {file}\n"
    change(files)
    for package in (SOURCES, LINUX):
        with tarfile.open(folder / f"{package}.tar.gz", "w:gz") as archive:
            for name, text in files.items():
                if name.startswith(f"{package}/"):
                    entry = tarfile.TarInfo(name)
                    entry.size, entry.mode = len(text), 0o755
                    mark(entry)
                    archive.addfile(entry, io.BytesIO(text.encode()))
    document = {"creationInfo": {"created": "1970-01-01T00:00:00Z", "creators": ["Tool: test"]}}
    (folder / f"{SOURCES}.spdx.json").write_text(json.dumps(document, indent=2), encoding="utf-8")
    write_hashes(folder, [f"{SOURCES}.tar.gz", f"{LINUX}.tar.gz", f"{SOURCES}.spdx.json"])


def write_hashes(folder: Path, names: list[str]) -> None:
    lines = [f"{hashlib.sha256((folder / name).read_bytes()).hexdigest()}  {name}\n" for name in names]
    (folder / "SHA256SUMS").write_text("".join(lines), encoding="utf-8")


def check(folder: Path) -> tuple[int, str]:
    script = REPOSITORY / "scripts/release/check_packages.sh"
    result = subprocess.run([script, folder], capture_output=True, text=True, check=False)
    return result.returncode, result.stdout + result.stderr


def test_a_package_that_has_changed(tmp_path: Path) -> None:
    release(tmp_path)
    with (tmp_path / f"{LINUX}.tar.gz").open("ab") as package:
        package.write(b"\0")
    code, output = check(tmp_path)
    assert code == 1
    assert f"{LINUX}.tar.gz: FAILED" in output


def test_a_file_without_a_hash(tmp_path: Path) -> None:
    release(tmp_path)
    write_hashes(tmp_path, [f"{SOURCES}.tar.gz", f"{SOURCES}.spdx.json"])
    code, output = check(tmp_path)
    assert code == 1
    assert "SHA256SUMS has 2 files and there are 3" in output


@pytest.mark.parametrize("package", [SOURCES, LINUX])
@pytest.mark.parametrize(
    ("field", "value"), [("uid", 1000), ("gid", 1000), ("mode", 0o700), ("mode", 0o775), ("mtime", 1798459200)]
)
def test_a_file_with_something_of_the_computer_that_built_it(
    tmp_path: Path, package: str, field: str, value: int
) -> None:
    marked = {SOURCES: f"{SOURCES}/src/ecs/CMakeLists.txt", LINUX: LIBRARY}[package]
    release(tmp_path, mark=lambda entry: setattr(entry, field, value) if entry.name == marked else None)
    code, output = check(tmp_path)
    assert code == 1
    assert marked in output
    assert "the owner, the permissions or the date" in output


@pytest.mark.parametrize("file", ["LICENSE", "THIRD_PARTY_NOTICES.md", "third_party/licenses/tool.md"])
@pytest.mark.parametrize("text", [None, "Another text"])
def test_a_license_that_is_missing_or_is_another_one(tmp_path: Path, file: str, text: str | None) -> None:
    installed = f"{LINUX}/share/doc/ECScope/{file}"
    release(tmp_path, lambda files: files.pop(installed) if text is None else files.update({installed: text}))
    code, output = check(tmp_path)
    assert code != 0
    assert "share/doc/ECScope/" in output


def test_a_module_that_is_not_in_the_package(tmp_path: Path) -> None:
    release(tmp_path, lambda files: files.pop(LIBRARY))
    code, output = check(tmp_path)
    assert code == 1
    assert "the package for Linux does not have the module ecs" in output


def test_a_program_of_another_version(tmp_path: Path) -> None:
    release(tmp_path, lambda files: files.update({CONSOLE: "#!/bin/sh\necho 'ECScope 0.2.0'\n"}))
    code, output = check(tmp_path)
    assert code == 1
    assert "ecscope_console does not say that it is version 0.1.0" in output


@pytest.mark.parametrize("program", [CONSOLE, MINIMAL])
def test_a_program_that_fails(tmp_path: Path, program: str) -> None:
    release(tmp_path, lambda files: files.update({program: "#!/bin/sh\necho 'ECScope 0.1.0'\nexit 7\n"}))
    assert check(tmp_path)[0] == 7


def test_the_project_that_uses_the_library_has_to_be_there(tmp_path: Path) -> None:
    release(tmp_path, lambda files: files.update({MINIMAL: "#!/bin/sh\n"}))
    code, output = check(tmp_path)
    assert code == 1
    assert "tests/package" in output


def test_a_folder_without_a_release(tmp_path: Path) -> None:
    code, output = check(tmp_path)
    assert code == 2
    assert "usage:" in output
