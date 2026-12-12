#!/usr/bin/env bash
# The part of run.sh that runs inside the private session bus (it kills what it started on the way out).
pids=()
cleanup() { for p in "${pids[@]}"; do kill "$p" 2> /dev/null || true; done; }
trap cleanup EXIT
/usr/libexec/at-spi-bus-launcher --launch-immediately > "$out/atspi-launcher.log" 2>&1 &
pids+=($!)
sleep 1
if [ "$orca" = 1 ]; then
	# Our own speech-dispatcher, so the user's is not touched; its audio goes to $PULSE_SINK.
	mkdir -p "$out/speechd-conf" "$out/speechd-log" "$out/prefs"
	cp -r /etc/speech-dispatcher/* "$out/speechd-conf/"
	speech-dispatcher -d -c unix_socket -S "$out/speechd.sock" -C "$out/speechd-conf" -L "$out/speechd-log" -l 4 -t 0 -P "$out/speechd.pid" > "$out/speechd.out" 2>&1
	export SPEECHD_ADDRESS="unix_socket:path=$out/speechd.sock"
	export GSETTINGS_BACKEND=memory
	orca --user-prefs "$out/prefs" --debug-file "$out/orca.log" > "$out/orca.out" 2>&1 &
	pids+=($!)
	sleep 6
fi
python3 "$here/listen.py" "$out/atspi.log" 44 > "$out/listen.out" 2>&1 &
pids+=($!)
sleep 1
"$binary" --path "$here/project" --accessibility always --display-driver x11 --rendering-driver opengl3 --audio-driver Dummy > "$out/godot.log" 2>&1 &
godot_pid=$!
pids+=("$godot_pid")
( timeout 20 xdotool search --sync --onlyvisible --name "a11y probe" windowfocus > "$out/xdotool.log" 2>&1 ) &
wait "$godot_pid" || true
sleep 3
if [ -f "$out/speechd.pid" ]; then kill "$(cat "$out/speechd.pid")" 2> /dev/null || true; fi
