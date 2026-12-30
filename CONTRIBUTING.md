# Contributing

The [README](README.md#quick-start) says what the project needs and how to build it. The [build guide](docs/build-system/BUILD_AND_SETUP.md) explains the presets, the tests, the sanitizers, what CI checks and how to add a module or a dependency. This page is about sending a change and publishing a version.

## Before sending a change

Build it with the warnings as errors, run the tests and check the format. [uv](https://docs.astral.sh/uv/getting-started/installation/) downloads the exact version of the tools that are not in Ubuntu:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
scripts/check_format.sh build/debug
```

If it changes a script, of Python or of the shell:

```sh
uv sync --locked
uv run ruff check
uv run ruff format --check
uv run pyright
uv run pytest
git ls-files '*.sh' | xargs shellcheck
```

The tests need `jq`. It is a package of Ubuntu, as [ShellCheck](https://www.shellcheck.net/) is.

If it changes a workflow, the Docker image or the packages of a version, these commands check it as CI does. The first four need Docker:

```sh
docker compose --file .github/tools/compose.yaml run --rm actionlint
docker compose --file .github/tools/compose.yaml run --rm hadolint
docker build --file docker/Dockerfile --tag ecscope .
docker run --rm ecscope
scripts/release/build_packages.sh build/packages
scripts/release/check_packages.sh build/packages
```

`build_packages.sh` takes the last commit, so the change has to be in one.

## Sending it

- Each change has its own branch, with a name like `fix/stale-entity-ids`, and enters `main` with a pull request.
- The code, the documents, the commits and the pull requests are in English.
- The titles of the commits and of the pull request follow [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/), as in `fix(ecs): keep the other components when one is added`.
- A change in what the program does comes with a test that fails without it.
- What the users of the library notice goes in "Unreleased", in [CHANGELOG.md](CHANGELOG.md).
- The job `required` of CI has to pass. It fails if any of the others does.

## Dependencies

Each month Dependabot opens one pull request with the new versions of the actions, another one for the images and another one for the Python tools. The rest are updated by hand: the libraries that CMake downloads, with their files in `cmake/dependencies` and `third_party/licenses`, and the versions of uv, clang-format and clang-tidy, which are in the workflows and in `scripts/check_format.sh`.

The list of components that goes with each version is made from the files of `third_party/licenses`. In them, `License` is an [SPDX expression](https://spdx.github.io/spdx-spec/v2.3/SPDX-license-expressions/), such as `MIT` or `Zlib AND MIT`, and `Use` says "it is not installed" when neither the installed library nor its programs contain the dependency.

## Publishing a version

1. A pull request writes the version in `CMakeLists.txt` and changes the title "Unreleased" of `CHANGELOG.md` to the version and its date, as in `## 0.1.0 - 2027-01-15`.
2. With that in `main`, launch the workflow "Release" by hand, in the Actions tab, with the tag that the version is going to have, `v0.1.0`. It is a rehearsal: it builds the packages, uses them in an empty folder and leaves them in the page of the run. Do not skip it, because a tag cannot be moved or deleted.
3. Put the tag on the commit of that rehearsal, with `git tag v0.1.0 <commit>`, and push it with `git push origin v0.1.0`. The same workflow first checks that the commit is in `main`: the one that stays in the branch of a pull request has the same files, but the merge leaves another one in `main`. Then it repeats all of it, signs the packages and publishes them with the text of the changelog.

## Security

A vulnerability does not go in an issue. [SECURITY.md](SECURITY.md) says how to report it in private.
