#!/bin/sh
# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
#
# One Ord opens the files of all commands. Without a window system, in a private folder.
ord=$1
folder=$(mktemp -d /tmp/ord-test-XXXXXX)
first=
trap '[ -z "$first" ] || kill "$first" 2>/dev/null; rm -rf "$folder"' EXIT
export HOME="$folder" XDG_RUNTIME_DIR="$folder" XDG_CONFIG_HOME="$folder/c" XDG_STATE_HOME="$folder/s"
export WAYLAND_DISPLAY=test QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
export DBUS_SESSION_BUS_ADDRESS=unix:path=/nowhere
unset DISPLAY
fail() { echo "$1"; exit 1; }
wait_for() { for _ in $(seq 100); do "$@" && return; sleep 0.05; done; fail "waited too long: $*"; }

"$ord" </dev/null >/dev/null 2>&1 &
first=$!
wait_for test -S "$folder/ord-test"
echo text | "$ord" - "$folder/new.txt:3" || fail "the running Ord did not take the files"
"$ord" -w "$folder/new.txt" &
waiting=$!
sleep 0.5
kill -0 $waiting || fail "-w did not wait"
kill "$first"
wait $waiting && fail "-w did not report that Ord ended"
first=
"$ord" --bogus 2>/dev/null
[ $? = 2 ] || fail "a wrong option has another exit code"
"$ord" --help | grep -q -e --wait || fail "no help"
