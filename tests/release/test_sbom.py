"""The structure of the document is always the same. What changes is what each file of third_party/licenses says, and
these tests check it. After changing the structure, check a document with the tool of SPDX too:

    uvx --from spdx-tools==0.8.5 pyspdxtools --infile <file>
"""

import hashlib
import json
import re
from pathlib import Path
from typing import Any

import pytest
from packaging.licenses import canonicalize_license_expression
from sbom import dependency_fields, main, spdx_document
from version import REPOSITORY, ReleaseError, project_version

VERSION = project_version(REPOSITORY)
COMMIT = "0123456789abcdef0123456789abcdef01234567"
EPOCH = 1798459200  # 2026-12-28 12:00 UTC
LICENSES = sorted((REPOSITORY / "third_party/licenses").glob("*.md"))


def packages(folder: Path) -> Path:
    folder.mkdir(exist_ok=True)
    (folder / f"ecscope-{VERSION}.tar.gz").write_bytes(b"the sources")
    (folder / f"ecscope-{VERSION}-linux-x86_64.tar.gz").write_bytes(b"the programs")
    return folder


def dependency(repository: Path, name: str, use: str, *, without: str = "") -> None:
    fields = {
        "Version": "1.2.3",
        "Commit": f"`{hashlib.sha1(name.encode(), usedforsecurity=False).hexdigest()}`",
        "Source": f"https://github.com/someone/{name}",
        "License": "Zlib",  # Not the one of ECScope, so that the document cannot take one for the other.
        "Use": use,
    }
    lines = "\n".join(f"- {field}: {value}" for field, value in fields.items() if field != without)
    folder = repository / "third_party/licenses"
    folder.mkdir(parents=True, exist_ok=True)
    text = f"# The {name}\n\n{lines}\n\n```text\nThe license\n\n- License: is the name of this text\n```\n"
    (folder / f"{name}.md").write_text(text, encoding="utf-8")


def relationships(document: dict[str, Any]) -> set[tuple[str, ...]]:
    return {tuple(relationship.values()) for relationship in document["relationships"]}


def test_the_command_prints_the_document(tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
    assert main([str(packages(tmp_path)), "--commit", COMMIT, "--epoch", str(EPOCH)]) == 0
    document = json.loads(capsys.readouterr().out)
    assert document == spdx_document(REPOSITORY, tmp_path, VERSION, COMMIT, EPOCH)
    assert document["creationInfo"]["created"] == "2026-12-28T12:00:00Z"


def test_the_names_of_this_repository_are_the_ones_that_spdx_allows(tmp_path: Path) -> None:
    document = spdx_document(REPOSITORY, packages(tmp_path), VERSION, COMMIT, EPOCH)
    identifiers = [package["SPDXID"] for package in document["packages"]]
    assert len(set(identifiers)) == len(identifiers)
    for identifier in identifiers:
        assert re.fullmatch(r"SPDXRef-[A-Za-z0-9.-]+", identifier)
    for subject, _, other in relationships(document):
        assert {subject, other} <= {"SPDXRef-DOCUMENT", *identifiers}


@pytest.mark.parametrize("file", LICENSES, ids=[file.stem for file in LICENSES])
def test_the_license_of_each_dependency_is_an_spdx_expression(file: Path) -> None:
    expression = dependency_fields(file)["License"]
    assert canonicalize_license_expression(expression) == expression


def test_every_dependency_of_this_repository_is_in_the_document(tmp_path: Path) -> None:
    document = spdx_document(REPOSITORY, packages(tmp_path), VERSION, COMMIT, EPOCH)
    text = json.dumps(document)
    assert LICENSES
    for file in LICENSES:
        commit = re.search(r"^- Commit: `([0-9a-f]{40})`$", file.read_text(encoding="utf-8"), re.MULTILINE)
        assert commit is not None
        assert commit[1] in text


def test_the_packages_go_with_their_hashes(tmp_path: Path) -> None:
    document = spdx_document(REPOSITORY, packages(tmp_path), VERSION, COMMIT, EPOCH)
    assert [package["checksums"] for package in document["packages"][:2]] == [
        [{"algorithm": "SHA256", "checksumValue": hashlib.sha256(content).hexdigest()}]
        for content in (b"the sources", b"the programs")
    ]


def test_it_says_where_each_dependency_is(tmp_path: Path) -> None:
    dependency(tmp_path, "test_tool", "the tests. CMake downloads it, and it is\n  not installed.")
    dependency(tmp_path, "linked", "the windows. It is part of the graphics library.")
    dependency(tmp_path, "copied", "the interface. There is a copy in `third_party/copied`, and it is not installed.")
    (tmp_path / "third_party/copied").mkdir()

    document = spdx_document(tmp_path, packages(tmp_path / "packages"), VERSION, COMMIT, EPOCH)

    assert relationships(document) == {
        ("SPDXRef-DOCUMENT", "DESCRIBES", "SPDXRef-sources"),
        ("SPDXRef-DOCUMENT", "DESCRIBES", "SPDXRef-linux"),
        ("SPDXRef-linux", "GENERATED_FROM", "SPDXRef-sources"),
        ("SPDXRef-test-tool", "DEV_DEPENDENCY_OF", "SPDXRef-sources"),
        ("SPDXRef-linux", "CONTAINS", "SPDXRef-linked"),
        ("SPDXRef-sources", "CONTAINS", "SPDXRef-copied"),
    }


def test_what_it_says_of_a_dependency_comes_from_the_list_and_not_from_the_text_of_the_license(tmp_path: Path) -> None:
    dependency(tmp_path, "linked", "the windows.")
    document = spdx_document(tmp_path, packages(tmp_path / "packages"), VERSION, COMMIT, EPOCH)
    commit = hashlib.sha1(b"linked", usedforsecurity=False).hexdigest()
    assert document["packages"][2:] == [
        {
            "SPDXID": "SPDXRef-linked",
            "name": "The linked",
            "versionInfo": "1.2.3",
            "comment": "Used for the windows.",
            "downloadLocation": f"git+https://github.com/someone/linked@{commit}",
            "filesAnalyzed": False,
            "licenseDeclared": "Zlib",
            "externalRefs": [
                {
                    "referenceCategory": "PACKAGE-MANAGER",
                    "referenceType": "purl",
                    "referenceLocator": f"pkg:github/someone/linked@{commit}",
                }
            ],
        }
    ]


def test_the_same_packages_give_the_same_document(tmp_path: Path) -> None:
    first = spdx_document(REPOSITORY, packages(tmp_path), VERSION, COMMIT, EPOCH)
    assert json.dumps(first) == json.dumps(spdx_document(REPOSITORY, packages(tmp_path), VERSION, COMMIT, EPOCH))


@pytest.mark.parametrize("field", ["Version", "Commit", "Source", "License", "Use"])
def test_a_dependency_with_a_field_missing_is_an_error(tmp_path: Path, field: str) -> None:
    dependency(tmp_path, "incomplete", "the tests, and it is not installed.", without=field)
    with pytest.raises(ReleaseError, match=rf"incomplete\.md.*{field}"):
        spdx_document(tmp_path, packages(tmp_path / "packages"), VERSION, COMMIT, EPOCH)


def test_a_folder_without_the_packages_is_an_error_that_the_command_explains(
    tmp_path: Path, capsys: pytest.CaptureFixture[str], monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.delenv("GITHUB_ACTIONS", raising=False)
    assert main([str(tmp_path), "--commit", COMMIT, "--epoch", str(EPOCH)]) == 1
    assert capsys.readouterr().err == f"error: {tmp_path} has to have the packages of version {VERSION}\n"
