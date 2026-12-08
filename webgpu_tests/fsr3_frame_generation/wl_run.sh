#!/bin/bash
# usage: wl_run.sh <command...>
# Runs a command inside a private headless GNOME Shell (Wayland), so a Vulkan swap chain has something to present to:
# Xvfb has no DRI3 and cannot present one (webgpu_notes/TASKS.md trap 2.70-g). The session has its own runtime directory,
# socket and dbus, so the user's desktop is never touched. The command sees WAYLAND_DISPLAY=wayland-fg; give Godot
# `--display-driver wayland`. The compositor offers FIFO only and has no real display behind it.
SIZE="${WL_SIZE:-1920x1080}"
RT="$(mktemp -d /tmp/fg-wl-XXXXXX)"
chmod 700 "$RT"
export XDG_RUNTIME_DIR="$RT"
export WAYLAND_DISPLAY=wayland-fg
# The nested shell starts its own ibus-daemon. With the desktop's DISPLAY and ~/.config it overwrites the desktop's IBus
# bus file (~/.config/ibus/bus/*-unix-0) and runs an XIM server on :0; when the test ends that daemon dies and typing
# stops in the user's terminals and browser. Keep it off the real X display, and give the shell (only) private config
# and cache dirs so the test command keeps its normal shader cache and settings.
unset DISPLAY XAUTHORITY
mkdir -p "$RT/config" "$RT/cache"
export WL_RUN_COMMAND="$*"
dbus-run-session -- bash -c '
	XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/config" XDG_CACHE_HOME="$XDG_RUNTIME_DIR/cache" gnome-shell --headless --wayland --no-x11 --virtual-monitor '"$SIZE"' --wayland-display wayland-fg > "$XDG_RUNTIME_DIR/shell.log" 2>&1 &
	SHELL_PID=$!
	for i in $(seq 1 100); do [ -S "$XDG_RUNTIME_DIR/wayland-fg" ] && break; sleep 0.1; done
	sleep 1
	bash -c "$WL_RUN_COMMAND"
	RC=$?
	kill $SHELL_PID 2>/dev/null
	wait $SHELL_PID 2>/dev/null
	exit $RC
'
RC=$?
fusermount -u "$RT/doc" 2>/dev/null; rm -rf "$RT" 2>/dev/null
exit $RC
