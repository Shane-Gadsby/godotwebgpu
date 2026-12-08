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
# steps are done here. Skipped without pactl (macOS, CI runners without a sound server), when PULSE_SINK is already
# set (the caller chose one), or with WEBGPU_TESTS_AUDIBLE=1 (listen to a run on purpose).
# Needs bash; sourced before anything else has run, so the re-run costs nothing.

if [[ -z "${PULSE_SINK:-}" && -z "${WEBGPU_TESTS_AUDIBLE:-}" ]] && command -v pactl >/dev/null 2>&1; then
	_silent_audio="${SILENT_AUDIO:-/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh}"
	if [[ -x "$_silent_audio" && "${BASH_SOURCE[1]:-}" == "$0" ]]; then
		# Sourced by the script being run (not by another script): re-run it under the wrapper, which sets PULSE_SINK.
		exec "$_silent_audio" bash "$0" "$@"
	fi
	_silent_sinks="$(pactl list short sinks 2>/dev/null || true)"
	if [[ "$_silent_sinks" != *claude_silent* ]]; then
		pactl load-module module-null-sink sink_name=claude_silent sink_properties=device.description=Claude-silent-capture >/dev/null 2>&1 || true
		_silent_sinks="$(pactl list short sinks 2>/dev/null || true)"
	fi
	if [[ "$_silent_sinks" == *claude_silent* ]]; then
		export PULSE_SINK=claude_silent
	fi
	unset _silent_audio _silent_sinks
fi
