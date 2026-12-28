# Third-party notices

ECScope is published under the MIT license, whose text is in [LICENSE](LICENSE). The code of others that it uses keeps its own license.

Each dependency has a file in `third_party/licenses` with its version, its commit, what it is used for and the text of its license. Whoever adds a dependency adds its file, and whoever updates it corrects the version and the commit. The test `build.licenses` compares them with what CMake downloads.
