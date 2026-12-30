#!/usr/bin/env bash
# Tells what CodeQL finds in the project from what it finds in the libraries that CMake downloads. Those are corrected
# in their own projects, so here they are only shown. security.yml publishes the rest, and fails if there is something.
#
#   .github/tools/codeql_results.sh split <folder with the reports> <new folder>
#   .github/tools/codeql_results.sh check <folder with the reports>
#
# "split" shows what is in the libraries, and leaves in the new folder the reports without it. "check" shows everything
# that is in the reports, and fails if there is something.
set -euo pipefail

# The preset that security.yml builds downloads the libraries to that folder. The rest of build/ is of the project.
functions='
  def place: .locations[0].physicalLocation;
  def file: place.artifactLocation.uri // "no file";
  def in_a_library: file | startswith("build/release/_deps/");
  def lines(condition):
    .runs[].results[] | select(condition) | "\(file):\(place.region.startLine // 0): \(.ruleId): \(.message.text)";
'

# jq says nothing about an empty file, and a report without a list of results has not looked at anything.
stop_if_one_cannot_be_trusted() {
  local report
  for report in "$1"/*.sarif; do
    if ! jq --exit-status --slurp 'length == 1 and (.[0].runs | length > 0 and all(.results | type == "array"))' \
      "$report" >/dev/null; then
      echo "this report cannot be trusted: $report" >&2
      exit 1
    fi
  done
}

if [[ $# -eq 3 && "$1" == split ]]; then
  stop_if_one_cannot_be_trusted "$2"
  mkdir "$3"
  for report in "$2"/*.sarif; do
    jq "$functions .runs[].results |= map(select(in_a_library | not))" "$report" >"$3/${report##*/}"
  done
  found="$(jq --raw-output "$functions lines(in_a_library)" "$2"/*.sarif)"
  printf '%s\n' "In the libraries that CMake downloads:" "${found:-nothing}"
elif [[ $# -eq 2 && "$1" == check ]]; then
  stop_if_one_cannot_be_trusted "$2"
  found="$(jq --raw-output "$functions lines(true)" "$2"/*.sarif)"
  printf '%s\n' "In the code of the project:" "${found:-nothing}"
  test -z "$found"
else
  echo "usage: codeql_results.sh split <folder with the reports> <new folder>, or check <folder with the reports>" >&2
  exit 2
fi
