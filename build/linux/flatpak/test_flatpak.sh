#!/bin/bash

# Installs the given Flatpak file, starts the program on a virtual display, loads a flight plan and quits.
# Usage: test_flatpak.sh FILE.flatpak OUTPUT_DIRECTORY
#
# Needs packages flatpak, xvfb, openbox, xdotool, imagemagick, dbus and util-linux

set -euo pipefail

FILE="$(realpath "$1")"
mkdir -p "$2"
OUT="$(realpath "$2")"
APP_ID="org.littlenavmap.littlenavmap"

if [ -z "${LNM_TEST_DISPLAY:-}" ] ; then
  # Start again inside of a virtual display having a session bus
  export LNM_TEST_DISPLAY=1
  exec dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" "$0" "${FILE}" "${OUT}"
fi

# Do not touch settings of an installed program
WORK="$(mktemp -d "${HOME}/lnm-flatpak-test.XXXXXX")"
OPTIONS=(-p "${WORK}/settings" -c "${WORK}/cache" -l "${WORK}/logs" -g en)
LOG="${OUT}/littlenavmap.log"
PROGRAM_PID=""

finish()
{
  import -window root "${OUT}/last.png" || true
  if [ -n "${PROGRAM_PID}" ] ; then flatpak kill "${APP_ID}" 2>/dev/null || true ; fi
  rm -rf "${WORK}"
}
trap finish EXIT

fail() { echo "FAIL: $1" ; tail -n 30 "${LOG}" 2>/dev/null || true ; exit 1 ; }
pass() { echo "PASS: $1" ; }

# Repeat a command each second until it succeeds: wait_for SECONDS COMMAND...
wait_for() { local i ; for ((i = 0; i < $1; i++)) ; do if "${@:2}" ; then return 0 ; fi ; sleep 1 ; done ; return 1 ; }

main_window() { xdotool search --onlyvisible --name '^Little Navmap [0-9]' >/dev/null 2>&1 ; }
has_log() { grep -qF "$1" "${LOG}" ; }
is_stopped() { ! kill -0 "${PROGRAM_PID}" 2>/dev/null ; }

flatpak --user remote-add --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
# Files cannot be installed over the same version. This keeps the settings of the installed program.
if flatpak --user info "${APP_ID}" >/dev/null 2>&1 ; then flatpak --user uninstall -y --noninteractive "${APP_ID}" ; fi
flatpak --user install -y --noninteractive "${FILE}" || fail "Install"
pass "Installed"

openbox &
flatpak run "${APP_ID}" "${OPTIONS[@]}" -d "EDDF LIRF" > "${LOG}" 2>&1 &
PROGRAM_PID=$!

wait_for 90 main_window || fail "No main window"
pass "Main window is open"

wait_for 30 has_log "Found 2 waypoints" || fail "Flight plan not loaded"
pass "Flight plan is loaded"

# Xpconnect runs in X-Plane outside of the sandbox and has to see shared memory of the program
ipcs -m | grep -qE '^0x[0-9a-f]+ .* 8192 ' || fail "Shared memory is not visible outside of the sandbox"
pass "Shared memory is visible outside of the sandbox"

# Press a key in all open message windows. Fails if there are none.
answer_messages()
{
  local id found=1
  for id in $(xdotool search --onlyvisible --name '^Little Navmap$' 2>/dev/null) ; do
    xdotool windowfocus "${id}" 2>/dev/null && xdotool key "$1" && found=0
  done
  return ${found}
}

# Messages for new users are shown one after another. Wait until no new one appears for some seconds.
quiet=0
for ((i = 0; i < 60 && quiet < 6; i++)) ; do
  if answer_messages Escape ; then quiet=0 ; else quiet=$((quiet + 1)) ; fi
  sleep 1
done
import -window root "${OUT}/plan.png"

# Ask the running instance to quit and confirm
timeout 20 flatpak run "${APP_ID}" "${OPTIONS[@]}" --quit >/dev/null 2>&1 || fail "Second instance returned an error"
wait_for 10 answer_messages alt+y || fail "No question about quitting"
wait_for 20 is_stopped || fail "Program does not quit"
wait "${PROGRAM_PID}" || fail "Program returned an error on exit"
PROGRAM_PID=""
pass "Program quit normally"
