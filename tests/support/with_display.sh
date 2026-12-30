#!/usr/bin/env bash
# Runs a program with a screen of its own, which nobody sees and which goes away
# with the program. The tests that draw are launched with it: they give the same
# result in every computer, and do not open anything on the desktop.
#
#   tests/support/with_display.sh x11|wayland|none <program> [<argument>...]
#
#   x11      an X server, Xvfb
#   wayland  a Wayland compositor, Weston
#   none     no screen, to see what a program does without one
#
# If Xvfb or Weston is not installed there is no screen either, and the tests
# are skipped. With ECSCOPE_REQUIRE_DISPLAY=1, as in CI, nothing is run and this
# fails.
set -euo pipefail

if [[ $# -lt 2 || ! "$1" =~ ^(x11|wayland|none)$ ]]; then
  echo "usage: tests/support/with_display.sh x11|wayland|none <program> [<argument>...]" >&2
  exit 2
fi
kind="$1"
shift

folder="$(mktemp -d)"
server=
finish() {
  if [[ -n "$server" ]]; then
    kill "$server" 2>/dev/null || true
    wait "$server" 2>/dev/null || true
  fi
  rm -rf "$folder"
}
trap finish EXIT

fail() {
  echo "with_display.sh: $1" >&2
  if [[ -f "$folder/log" ]]; then cat "$folder/log" >&2; fi
  exit 1
}

# The desktop of whoever runs this is forgotten. XDG_RUNTIME_DIR too, because
# Wayland looks there for a compositor even if nobody gives its name.
unset DISPLAY WAYLAND_DISPLAY XDG_SESSION_TYPE
export XDG_RUNTIME_DIR="$folder"

# Mesa draws with the processor, whatever graphics card there is.
export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe __GLX_VENDOR_LIBRARY_NAME=mesa

case "$kind" in
  x11) command=Xvfb ;;
  wayland) command=weston ;;
  none) command= ;;
esac
if [[ -n "$command" ]] && ! command -v "$command" >/dev/null; then
  if [[ "${ECSCOPE_REQUIRE_DISPLAY:-}" == 1 ]]; then fail "$command is not installed"; fi
  echo "with_display.sh: $command is not installed, so there is no screen" >&2
  kind=none
fi

if [[ "$kind" == x11 ]]; then
  # Xvfb looks for a free number and writes it when it is ready.
  mkfifo "$folder/number"
  Xvfb -displayfd 3 -screen 0 1280x1024x24 -nolisten tcp 3>"$folder/number" >"$folder/log" 2>&1 &
  server=$!
  read -r -t 60 number <"$folder/number" || fail "Xvfb has not started"
  export DISPLAY=":$number" XDG_SESSION_TYPE=x11
elif [[ "$kind" == wayland ]]; then
  weston --backend=headless --shell=kiosk-shell.so --socket=wayland-test --idle-time=0 --no-config \
    >"$folder/log" 2>&1 &
  server=$!
  for ((tenths = 0; tenths < 600; tenths++)); do
    if [[ -S "$folder/wayland-test" ]] || ! kill -0 "$server" 2>/dev/null; then break; fi
    sleep 0.1
  done
  [[ -S "$folder/wayland-test" ]] || fail "Weston has not started"
  export WAYLAND_DISPLAY=wayland-test XDG_SESSION_TYPE=wayland
fi

"$@"
