# Record harness

`run.sh` drives the HTML UI debugger tab's Record button in a real editor (windowed, under Xvfb) against a running game: it presses
Record, clicks and types in the game with real X input (`xdotool`), presses Record again, and checks that the script it wrote to
`res://tests/recordings/` is open in the script editor and replays green with `HtmlUITester` (and fails on a page that has changed).
Each check prints `[RECORD-TEST] PASS|FAIL <name>`; the exit code is 1 if any failed. It runs on a scratch copy of `record_harness/project`.

    modules/html_ui/tests/record_harness/run.sh [editor binary]

`SHOTS=<dir>` saves screenshots of the editor at the stages the driver names; `KEEP=1` keeps the scratch copy and the log. The unit tests
for the recorder itself are `--test-case="*[HtmlUI][Recorder]*"` (`test_html_ui_recorder.h`).
