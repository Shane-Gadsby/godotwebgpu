#!/usr/bin/env bash
# Runs inside xvfb-run, one part of run.sh: the editor in the background, the Node client ($PART.mjs) against it, then the editor is told to quit.
# A part named *_headless_ runs the editor with --headless (no window, the dummy renderer): what draws nothing must say so.
if [[ "$PART" == *_headless_* ]]; then
	"$EDITOR" --editor --headless --path "$WORK/project" > "$WORK/editor.log" 2>&1 &
else
	"$EDITOR" --editor --path "$WORK/project" --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 > "$WORK/editor.log" 2>&1 &
fi
EP=$!
for i in $(seq 1 90); do [[ -f "$CDP_TEST_DIR/ready.json" ]] && break; kill -0 $EP 2>/dev/null || break; sleep 1; done
if [[ ! -f "$CDP_TEST_DIR/ready.json" ]]; then
	echo "[CDP-TEST] FAIL the editor never got ready"; tail -20 "$WORK/editor.log"; kill $EP 2>/dev/null; exit 98
fi
node "$HERE/$PART.mjs" "$CDP_TEST_DIR"
CODE=$?
for i in $(seq 1 20); do kill -0 $EP 2>/dev/null || break; sleep 1; done
kill $EP 2>/dev/null
exit $CODE
