#!/usr/bin/env bash
# Runs the commands under "Quick start" in README.md as they are written, in an
# empty folder. Only the address of the clone changes: it comes from this copy,
# so what is tested is this commit and not the one on GitHub.
set -euo pipefail

repository="$(cd "$(dirname "$0")/.." && pwd)"
commands="$(awk '/^## /{here = $0 == "## Quick start"} /^```/{inside = here && $0 == "```sh"; next} inside' "$repository/README.md")"
if [[ -z "$commands" ]]; then
  echo 'README.md has no commands under "Quick start"' >&2
  exit 1
fi

folder="$(mktemp -d)"
trap 'rm -rf "$folder"' EXIT
cd "$folder"
export GIT_CONFIG_COUNT=1
export GIT_CONFIG_KEY_0="url.$repository.insteadOf"
export GIT_CONFIG_VALUE_0="https://github.com/GonxKZ/ecc-learning-engine.git"
bash -euxo pipefail -c "$commands"
