#!/usr/bin/env bash
# Checks that the commit of this folder is in main, because only that is published. After a pull request is squashed, its
# branch still has a commit with the same files, and a tag on it would pass all the other checks.
#
#   scripts/release/check_commit.sh
#
# It compares the commit with the origin/main of the clone, so that has to be up to date.
set -euo pipefail

if ! git merge-base --is-ancestor HEAD refs/remotes/origin/main; then
  echo "$(git rev-parse HEAD) is not in main, and a version is only published from there" >&2
  exit 1
fi
