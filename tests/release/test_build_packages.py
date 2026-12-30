"""What build_packages.sh writes in the packages cannot depend on the computer. CMake and the compiler would take some
minutes, so here a script takes their place, and only leaves the path of a source in a library. The workflow "Release"
builds the real packages.
"""

import os
import subprocess
import tarfile
from pathlib import Path

from version import REPOSITORY

# Like the compiler, it takes out of the path what it is told to. The date is of 1970 so that it is never the one of the
# commit, not even if that has just been made.
CMAKE = """#!/usr/bin/env bash
if [[ "$1" == --install ]]; then
  mkdir --parents "$4/lib"
  removed="${CXXFLAGS#-ffile-prefix-map=}"
  source="$PWD/src/core/log.cpp"
  echo "${source#"${removed%=}"}" >"$4/lib/libecscope_core.a"
  touch --date=@0 "$4/lib/libecscope_core.a"
fi
"""


def build(
    folder: Path, *tag: str, cmake: str = CMAKE, ctest: str = "#!/bin/sh\n", umask: int = 0o022, **configuration: str
) -> subprocess.CompletedProcess[str]:
    """Build the packages of the last commit in a new folder."""
    programs, temporary = folder / "bin", folder / "tmp"
    programs.mkdir(parents=True)
    temporary.mkdir()
    for name, text in (("cmake", cmake), ("ctest", ctest)):
        (programs / name).write_text(text, encoding="utf-8")
        (programs / name).chmod(0o755)
    environment = os.environ | {"PATH": f"{programs}:{os.environ['PATH']}", "TMPDIR": str(temporary)} | configuration
    command = [REPOSITORY / "scripts/release/build_packages.sh", folder / "packages", *tag]
    return subprocess.run(command, env=environment, umask=umask, capture_output=True, text=True, check=False)


def test_two_computers_give_the_same_packages(tmp_path: Path) -> None:
    git = {"GIT_CONFIG_COUNT": "1", "GIT_CONFIG_KEY_0": "tar.umask", "GIT_CONFIG_VALUE_0": "user"}
    one = build(tmp_path / "one", umask=0o077, **git)
    other = build(tmp_path / "other", umask=0o002)
    assert (one.returncode, other.returncode) == (0, 0), one.stderr + other.stderr
    hashes = (tmp_path / "one/packages/SHA256SUMS").read_text(encoding="utf-8")
    assert hashes == (tmp_path / "other/packages/SHA256SUMS").read_text(encoding="utf-8")

    # The same user has built both, so the hashes do not say if the owner is in the packages.
    command = ["git", "show", "--no-patch", "--format=%ct", "HEAD"]
    date = int(subprocess.run(command, cwd=REPOSITORY, capture_output=True, text=True, check=True).stdout)
    packages = list((tmp_path / "one/packages").glob("*.tar.gz"))
    assert len(packages) == 2
    for package in packages:
        with tarfile.open(package) as archive:
            assert {(file.uid, file.gid, file.mtime) for file in archive} == {(0, 0, date)}


def test_the_path_of_the_folder_in_what_is_installed_is_an_error(tmp_path: Path) -> None:
    result = build(tmp_path / "one", cmake=CMAKE.replace('"${source#"${removed%=}"}"', '"$source"'))
    assert result.returncode == 1
    assert "lib/libecscope_core.a\n" in result.stderr
    assert "cannot have the path of the folder where it was built" in result.stderr
    assert not list((tmp_path / "one/packages").glob("*-linux-*"))


def test_the_tag_of_another_version_is_an_error(tmp_path: Path) -> None:
    result = build(tmp_path / "one", "v9.9.9")
    assert result.returncode == 1
    assert 'the tag is "v9.9.9"' in result.stderr


def test_nothing_is_packaged_if_a_test_fails(tmp_path: Path) -> None:
    assert build(tmp_path / "one", ctest="#!/bin/sh\nexit 8\n").returncode == 8
    assert not list((tmp_path / "one/packages").glob("*-linux-*"))
