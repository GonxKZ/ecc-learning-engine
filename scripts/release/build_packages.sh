#!/usr/bin/env bash
# Builds what a release publishes, in a new folder:
#
#   ecscope-<version>.tar.gz                  the sources
#   ecscope-<version>-linux-<machine>.tar.gz  the programs and all the modules, compiled from those sources
#   ecscope-<version>.spdx.json               what both contain, with versions and licenses
#   SHA256SUMS                                the hashes of the three
#   notes.md                                  the text of the release
#
#   scripts/release/build_packages.sh <folder> [<tag>]
#
# It takes the last commit, without what is changed and not in it yet. With a tag, that version has to be ready to be
# published, as release_notes.py explains.
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 || -e "$1" ]]; then
  echo "usage: scripts/release/build_packages.sh <folder that does not exist> [<tag>]" >&2
  exit 2
fi
mkdir --parents "$1"
output="$(realpath "$1")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cd "$(dirname "$0")/../.."
commit="$(git rev-parse HEAD)"
epoch="$(git show --no-patch --format=%ct HEAD)"
name="ecscope-$(python3 scripts/release/version.py)"
# Without this option, the permissions depend on the configuration of Git.
git -c tar.umask=0022 archive --prefix="$name/" HEAD | gzip --no-name --best >"$output/$name.tar.gz"

# From here on, only what is in that package is used. If it lacked a file, this would fail.
tar --extract --file "$output/$name.tar.gz" --directory "$work"
cd "$work/$name"
python3 scripts/release/release_notes.py ${2:+--tag "$2"} | tee "$output/notes.md"

# The messages have the path of their source, and the packages the time, the owner and the permissions of each file.
# Without the ones of this computer, the same commit and the same compiler always give the same packages.
export CXXFLAGS="-ffile-prefix-map=$PWD/="
cmake --preset release -DECSCOPE_ENABLE_ALL=ON
cmake --build --preset release
ctest --preset release
linux="$name-linux-$(uname -m)"
cmake --install build/release --prefix "$work/$linux"
# grep only ends with 1 if it has read everything and the path is not there.
found=0
grep --recursive --fixed-strings --files-with-matches "$work" "$work/$linux" >&2 || found=$?
if [[ "$found" -ne 1 ]]; then
  echo "what is installed cannot have the path of the folder where it was built, $work" >&2
  exit 1
fi
tar --create --directory "$work" --sort=name --mtime="@$epoch" --owner=0 --group=0 --numeric-owner \
  --mode=u=rwX,go=rX "$linux" | gzip --no-name --best >"$output/$linux.tar.gz"

python3 scripts/release/sbom.py "$output" --commit "$commit" --epoch "$epoch" >"$output/$name.spdx.json"
cd "$output"
sha256sum -- *.tar.gz *.spdx.json | tee SHA256SUMS
