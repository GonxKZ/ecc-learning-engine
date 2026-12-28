#!/usr/bin/env bash
# Checks the format of the files that the project compiles, and of the small
# projects that its tests build in other folders. The rest of the repository
# does not compile yet, and is formatted when it joins the build.
#
#   scripts/check_format.sh [--fix] <build folder>
#
# The build folder says which files the project compiles, and only has to be
# configured.
set -euo pipefail

options=(--dry-run --Werror)
if [[ "${1:-}" == --fix ]]; then
  options=(-i)
  shift
fi
if [[ $# -ne 1 || ! -f "$1/ecscope_files.txt" ]]; then
  echo "usage: scripts/check_format.sh [--fix] <build folder>" >&2
  exit 2
fi

files="$(realpath "$1/ecscope_files.txt")"
cd "$(dirname "$0")/.."
{
  cat "$files"
  find tests/package tests/support -name '*.cpp' -o -name '*.hpp'
} | sort -u | xargs uvx clang-format@23.1.8 "${options[@]}"
