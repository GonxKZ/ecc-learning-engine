#!/usr/bin/env bash
# What the review says, tried on the code that it looked at. Most of this is expected to fail.
set -uo pipefail

say() { printf '\n======== %s\n' "$1"; }
build() { cmake --build --preset debug "$@" >build.log 2>&1 || { tail -40 build.log; echo "IT DOES NOT COMPILE"; }; }
screen="tests/support/with_display.sh"

say "Build it"
cmake --preset debug -DECSCOPE_ENABLE_GRAPHICS=ON >configure.log 2>&1 || { cat configure.log; exit 1; }
build
ctest --preset debug -R graphics 2>&1 | tail -4

say "2. The code of the guide for the mouse, with the installed package"
cmake --install build/debug --prefix "$PWD/installed" >/dev/null
find installed -name 'glfw3.h' | grep . || echo "The package has no glfw3.h"
for libraries in "ECScope::graphics" "ECScope::graphics;ECScope::glfw"; do
  echo "--- linked to $libraries"
  cmake -S tmp/mouse -B build/mouse -G Ninja --fresh "-DCMAKE_PREFIX_PATH=$PWD/installed" "-DLIBRARIES=$libraries" >/dev/null
  cmake --build build/mouse 2>&1 | grep -E 'error|Linking' && "$screen" x11 build/mouse/mouse
done

say "3. A program with a glad of its own, for OpenGL 3.3"
uvx --from glad2==2.0.8 glad --api gl:core=3.3 --extensions "" --out-path own c >/dev/null 2>&1
cmake -S tmp/own_glad -B build/own_glad -G Ninja "-DCMAKE_PREFIX_PATH=$PWD/installed" "-DGLAD=$PWD/own" >/dev/null
cmake --build build/own_glad >link.log 2>&1
echo "multiple definition: $(grep -c 'multiple definition' link.log)"
"$screen" x11 build/own_glad/own_glad

say "3. The global names of the installed libraries that are not of the project"
for library in installed/lib/libecscope_*.a; do
  names="$(nm --extern-only --defined-only --format=posix "$library" | grep -E ' [ABCDGRST] ' | grep -iv ecscope)"
  echo "$library: $(grep -c . <<<"$names")"
  grep -oE '^(GLAD_GL_VERSION_|glad_gl|glad)' <<<"$names" | sort | uniq -c
  grep -vE '^(GLAD_GL_VERSION_|glad_gl|glad)' <<<"$names" | head
done

say "3. A project that has a target with the name of one of the libraries"
for name in glad stb glfw; do
  echo "--- $name"
  cmake -S tmp/parent -B "build/parent_$name" -G Ninja "-DNAME=$name" "-DENGINE=$PWD" -DECSCOPE_ENABLE_GRAPHICS=ON \
    "-DFETCHCONTENT_SOURCE_DIR_GLFW=$PWD/build/debug/_deps/glfw-src" "-DFETCHCONTENT_SOURCE_DIR_STB=$PWD/build/debug/_deps/stb-src" 2>&1 |
    grep -E 'Error|cannot|already|Generating done'
done

say "4. The fifteen changes that no test notices"
(cd tmp && PYTHONPATH=. python3 - <<'PYTHON'
import os
import mutate, review_changes
os.chdir("..")
import sys
mutate.CHANGES = review_changes.REVIEW + review_changes.OTHER_WINDOW
sys.argv = ["mutate.py", "0", "1"]
mutate.main()
PYTHON
)
git status --short src include

say "5. A program that crashes when it destroys its things"
sed -i 's|^int main() {$|struct Crash {\n    ~Crash() { std::cout.flush(); __builtin_trap(); }\n};\nint main() {\n    const Crash crash;|' tests/graphics/window_probe.cpp
build --target ecscope_window_probe
"$screen" x11 build/debug/bin/ecscope_window_probe >/dev/null 2>&1; echo "It ends with $?"
ctest --preset debug -R 'graphics.(window_on_x11|window_on_wayland|no_screen_is_an_error|an_older_opengl_is_an_error)$' 2>&1 | grep -E 'Test +#|passed'
git checkout --quiet tests/graphics/window_probe.cpp

say "11. A search for X11 with the module off"
sed -i '1i find_package(X11 REQUIRED)' tests/graphics/CMakeLists.txt
ctest --preset debug -R build.options 2>&1 | grep -E 'Test +#|passed'
git checkout --quiet tests/graphics/CMakeLists.txt

say "The new tests, on the code that the review looked at"
git apply tmp/new_tests.patch
build
timeout 300 ctest --preset debug -R graphics --timeout 60 2>&1 | grep -vE ' Passed ' | cut -c1-220 | tail -170
