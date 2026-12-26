#!/usr/bin/env bash
# display.sh <command...>: checks that the media server's display presents on the card, uncapped, then runs the command on
# it. See README.md. Exit: the command's own, or 75 when the display still does not present uncapped after every try, or 76
# when the check cannot run at all.
cd "$BQ_DIR" || exit 76
HERE="$(cd "$(dirname "$0")" && pwd)"

# The queue's rehearsal (spec.json says so) only shows that the scripts work, and its numbers are thrown away: a hidden
# Xvfb and no check.
if grep -q '"rehearsal": *true' "$BQ_DIR/../spec.json" 2>/dev/null; then
	echo "DISPLAY_CHOICE xvfb (rehearsal)"
	exec xvfb-run -a -s "-screen 0 1920x1080x24" "$@"
fi
# Never another machine's desktop: the user allows timing jobs on the media server's only.
if [ "${BQ_HOST:-}" != media ]; then
	echo "display.sh: timing runs on the media server only, not on '${BQ_HOST:-?}': give the job \"machine\": \"media\"" >&2
	exit 76
fi
auth="$(ls -t /run/user/"$(id -u)"/.mutter-Xwaylandauth.* 2>/dev/null | head -1)"
if [ -z "$auth" ]; then
	echo "display.sh: nobody is logged in to the media server's desktop" >&2
	exit 76
fi
desk() { env DISPLAY=:0 XAUTHORITY="$auth" XMODIFIERS= GTK_IM_MODULE= QT_IM_MODULE= "$@"; }

tries=${DISPLAY_TRIES:-3}
rc=1
for try in $(seq 1 "$tries"); do
	log="$BQ_OUT/display_check_$try.log"
	desk timeout 90 node "$HERE/lib/media/probe.mjs" --limit "${DISPLAY_LIMIT_MS:-8}" >"$log" 2>&1
	rc=$?
	echo "DISPLAY_CHECK try $try: $(grep '"frame_ms"' "$log" | tail -1) (exit $rc)"
	[ $rc = 0 ] && break
	[ "$try" = "$tries" ] || sleep $((try * ${DISPLAY_WAIT:-20}))
done
if [ $rc != 0 ]; then
	tail -n 15 "$log" >&2
	# 1 is the probe's "capped or not on the card"; anything else means it could not run.
	if [ $rc = 1 ]; then
		echo "display.sh: the desktop did not present uncapped on the card in $tries tries" >&2
		exit 75
	fi
	echo "display.sh: the display check could not run" >&2
	exit 76
fi
echo "DISPLAY_CHOICE desktop"

snap() { md5sum "$HOME"/.config/ibus/bus/* "$HOME"/.config/dconf/user 2>/dev/null; }
snap >"$BQ_OUT/desktop.before"
desk "$@"
rc=$?
snap >"$BQ_OUT/desktop.after"
diff "$BQ_OUT/desktop.before" "$BQ_OUT/desktop.after" >/dev/null || echo "DESKTOP_FILES_CHANGED (IBus bus or dconf)"
exit $rc
