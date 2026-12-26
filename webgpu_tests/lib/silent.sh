# Source me from a run script that starts Godot or a browser: its sound goes to a silent sink, not the speakers.
#
#     source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/<path to>/webgpu_tests/lib/silent.sh"
#
# Everything a test run plays (the web audio parity and ray tests, native audio drivers, a browser tab) is routed to
# `claude_silent`, a PipeWire null sink: nobody hears it, but it can be recorded from claude_silent.monitor. The
# user's default output is never changed, so the same app still plays aloud outside these scripts.
#
# How: when /mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh exists (override with SILENT_AUDIO), the
# script re-runs itself under it, which creates the sink if needed and exports PULSE_SINK; otherwise the same two
# steps are done here. A PULSE_SINK the caller chose is kept. WEBGPU_TESTS_AUDIBLE=1 skips all of it (listen to a
# run on purpose), and so does a system that is not Linux.
#
# No sound server, or no silent sink to be had (a build queue job, which cuts audio on purpose; a CI runner; a
# machine with nobody logged in): the run is muted instead, so engines fall back to the Dummy driver and nothing can
# reach a real device. A PULSE_SERVER that is already set is never replaced. A test that records from
# claude_silent.monitor needs a queue job submitted with "audio": true.
# Needs bash; sourced before anything else has run, so the re-run costs nothing.

if [[ -z "${WEBGPU_TESTS_AUDIBLE:-}" && "$(uname -s)" == Linux ]]; then
	# A shell without a login session (cron, a service) still finds the user's server.
	if [[ -z "${PULSE_SERVER:-}" && -z "${XDG_RUNTIME_DIR:-}" && -S "/run/user/$(id -u)/pulse/native" ]]; then
		export PULSE_SERVER="unix:/run/user/$(id -u)/pulse/native"
	fi
	_silent_ok=
	if command -v pactl >/dev/null 2>&1 && pactl info >/dev/null 2>&1; then
		_silent_audio="${SILENT_AUDIO:-/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh}"
		if [[ -z "${PULSE_SINK:-}" && -x "$_silent_audio" && "${BASH_SOURCE[1]:-}" == "$0" ]]; then
			# Sourced by the script being run (not by another script): re-run it under the wrapper, which sets PULSE_SINK.
			exec "$_silent_audio" bash "$0" "$@"
		fi
		if [[ "${PULSE_SINK:-claude_silent}" != claude_silent ]]; then
			_silent_ok=1
		else
			_silent_sinks="$(pactl list short sinks 2>/dev/null || true)"
			if [[ "$_silent_sinks" != *claude_silent* ]]; then
				pactl load-module module-null-sink sink_name=claude_silent sink_properties=device.description=Claude-silent-capture >/dev/null 2>&1 || true
				_silent_sinks="$(pactl list short sinks 2>/dev/null || true)"
			fi
			# A sink that is not there would send the sound to the default output, so it has to be seen.
			if [[ "$_silent_sinks" == *claude_silent* ]]; then
				export PULSE_SINK=claude_silent
				_silent_ok=1
			fi
			unset _silent_sinks
		fi
		unset _silent_audio
	fi
	if [[ -z "$_silent_ok" ]]; then
		# Close every way to a device: PulseAudio, PipeWire, SDL, and ALSA (an empty config has no "default" device).
		export PULSE_SERVER=unix:/nonexistent PIPEWIRE_REMOTE=none SDL_AUDIODRIVER=dummy ALSA_CONFIG_PATH=/dev/null
		echo "silent.sh: no silent sink to be had, so this run has no audio output (Dummy driver)." >&2
	fi
	unset _silent_ok
fi
