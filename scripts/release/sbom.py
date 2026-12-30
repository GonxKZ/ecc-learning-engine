"""Print the list of what the packages of a release contain, in the SPDX 2.3 format.

    python3 scripts/release/sbom.py <folder with the packages> --commit <SHA> --epoch <seconds>

The tools that write these lists read the files of package managers, so they find neither the libraries that CMake
downloads nor the ones that are copied in third_party. This one reads third_party/licenses, where each dependency has
its version, its commit, its license and what it is used for. The test build.licenses compares those files with what
CMake downloads.

A dependency is in the sources if it has a folder in third_party. It is in the package for Linux, which has every
module, unless its file says that it is not installed.
"""

import argparse
import hashlib
import json
import re
import sys
from datetime import UTC, datetime
from pathlib import Path
from typing import Any

from version import REPOSITORY, ReleaseError, print_result, project_version

ADDRESS = "https://github.com/GonxKZ/ecc-learning-engine"


def archive(identifier: str, file: Path, version: str, commit: str, purpose: str) -> dict[str, Any]:
    return {
        "SPDXID": identifier,
        "name": "ecscope",
        "versionInfo": version,
        "packageFileName": file.name,
        "primaryPackagePurpose": purpose,
        "checksums": [{"algorithm": "SHA256", "checksumValue": hashlib.sha256(file.read_bytes()).hexdigest()}],
        **origin(ADDRESS, commit, "MIT"),
    }


def origin(source: str, commit: str, license_name: str) -> dict[str, Any]:
    return {
        "downloadLocation": f"git+{source}@{commit}",
        "filesAnalyzed": False,
        "licenseConcluded": license_name,
        "licenseDeclared": license_name,
        "externalRefs": [
            {
                "referenceCategory": "PACKAGE-MANAGER",
                "referenceType": "purl",
                "referenceLocator": f"pkg:github/{source.removeprefix('https://github.com/').lower()}@{commit}",
            }
        ],
    }


def dependency_fields(file: Path) -> dict[str, str]:
    title, _, rest = file.read_text(encoding="utf-8").partition("\n\n")
    header = rest.partition("\n\n")[0]
    items = re.findall(r"^- (\w+): (.+(?:\n +.+)*)", header, re.MULTILINE)
    fields = {"Name": title.removeprefix("# "), **{name: " ".join(value.split()).strip("`") for name, value in items}}
    for name in ("Version", "Commit", "Source", "License", "Use"):
        if name not in fields:
            raise ReleaseError(f'{file} has to have a line that begins with "- {name}: " below its title')
    return fields


def spdx_document(repository: Path, folder: Path, version: str, commit: str, epoch: int) -> dict[str, Any]:
    sources = folder / f"ecscope-{version}.tar.gz"
    linux = next(folder.glob(f"ecscope-{version}-linux-*.tar.gz"), None)
    if linux is None or not sources.exists():
        raise ReleaseError(f"{folder} has to have the packages of version {version}")

    packages = [
        archive("SPDXRef-sources", sources, version, commit, "SOURCE"),
        archive("SPDXRef-linux", linux, version, commit, "ARCHIVE"),
    ]
    relationships = [
        ("SPDXRef-DOCUMENT", "DESCRIBES", "SPDXRef-sources"),
        ("SPDXRef-DOCUMENT", "DESCRIBES", "SPDXRef-linux"),
        ("SPDXRef-linux", "GENERATED_FROM", "SPDXRef-sources"),
    ]
    for file in sorted((repository / "third_party/licenses").glob("*.md")):
        fields = dependency_fields(file)
        identifier = f"SPDXRef-{file.stem.replace('_', '-')}"
        packages.append(
            {
                "SPDXID": identifier,
                "name": fields["Name"],
                "versionInfo": fields["Version"],
                "comment": f"Used for {fields['Use']}",
                **origin(fields["Source"], fields["Commit"], fields["License"]),
            }
        )
        copied = (repository / "third_party" / file.stem).is_dir()
        installed = "not installed" not in fields["Use"]
        if copied:
            relationships.append(("SPDXRef-sources", "CONTAINS", identifier))
        if installed:
            relationships.append(("SPDXRef-linux", "CONTAINS", identifier))
        if not copied and not installed:
            relationships.append((identifier, "DEV_DEPENDENCY_OF", "SPDXRef-sources"))

    return {
        "spdxVersion": "SPDX-2.3",
        "dataLicense": "CC0-1.0",
        "SPDXID": "SPDXRef-DOCUMENT",
        "name": f"ecscope-{version}",
        "documentNamespace": f"{ADDRESS}/spdx/ecscope-{version}-{commit}",
        "creationInfo": {
            "created": datetime.fromtimestamp(epoch, UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "creators": [f"Tool: ecscope-sbom-{version}"],
        },
        "packages": packages,
        "relationships": [
            {"spdxElementId": subject, "relationshipType": kind, "relatedSpdxElement": other}
            for subject, kind, other in relationships
        ],
    }


def main(arguments: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--epoch", type=int, required=True, help="when the commit was made")
    options = parser.parse_args(arguments)

    def document() -> str:
        version = project_version(REPOSITORY)
        return json.dumps(spdx_document(REPOSITORY, options.folder, version, options.commit, options.epoch), indent=2)

    return print_result(document)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
