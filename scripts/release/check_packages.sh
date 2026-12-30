#!/usr/bin/env bash
# Uses the packages of a release as somebody who has just downloaded them. In an empty folder it checks the hashes,
# unpacks everything, runs the programs and builds tests/package, which is another project, with the library.
#
#   scripts/release/check_packages.sh <folder with the packages>
#
# It needs CMake, Ninja and the compiler, as whoever uses the library does.
set -euo pipefail

if [[ $# -ne 1 || ! -f "$1/SHA256SUMS" ]]; then
  echo "usage: scripts/release/check_packages.sh <folder with the packages>" >&2
  exit 2
fi

empty="$(mktemp -d)"
trap 'rm -rf "$empty"' EXIT
cp "$1"/SHA256SUMS "$1"/*.tar.gz "$1"/*.spdx.json "$empty"
cd "$empty"

files=(*.tar.gz *.spdx.json)
sha256sum --check --strict SHA256SUMS
listed="$(wc -l <SHA256SUMS)"
if [[ "$listed" -ne ${#files[@]} ]]; then
  echo "SHA256SUMS has $listed files and there are ${#files[@]}: ${files[*]}" >&2
  exit 1
fi

# Nothing in the packages says who built them. They belong to root, with the permissions that Git knows, and have the
# date of the commit, which is the one of the list of components.
created="$(sed -nE 's/^ *"created": "(.+)T(.+)Z",$/\1 \2/p' ./*.spdx.json)"
for file in *.tar.gz; do
  if tar --list --verbose --numeric-owner --full-time --utc --file "$file" |
    grep --invert-match --extended-regexp "^(drwxr-xr-x|-rwxr-xr-x|-rw-r--r--) 0/0 +[0-9]+ $created "; then
    echo "those files of $file have the owner, the permissions or the date of the computer that built it" >&2
    exit 1
  fi
  tar --extract --file "$file"
done
sources="$PWD/$(basename -- *.spdx.json .spdx.json)"
installed=("$sources"-linux-*/)
version="${sources##*/ecscope-}"

for file in LICENSE THIRD_PARTY_NOTICES.md third_party/licenses; do
  diff --unified --recursive "$sources/$file" "${installed[0]}share/doc/ECScope/$file"
done

# The list of components takes for granted that every module is there, also the ones that are off by default.
for file in "$sources"/src/*/CMakeLists.txt; do
  module="$(basename "$(dirname "$file")")"
  if ! compgen -G "${installed[0]}lib*/libecscope_$module.a"; then
    echo "the package for Linux does not have the module $module" >&2
    exit 1
  fi
done

"${installed[0]}bin/ecscope_console" | tee console.txt
if ! grep --quiet --fixed-strings --word-regexp "ECScope $version" console.txt; then
  echo "ecscope_console does not say that it is version $version" >&2
  exit 1
fi
"${installed[0]}bin/ecscope_minimal"

cmake -S "$sources/tests/package" -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="${installed[0]}"
cmake --build build
./build/uses_ecscope
