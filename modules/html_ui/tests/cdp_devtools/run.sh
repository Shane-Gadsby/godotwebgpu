#!/usr/bin/env bash
# Chrome DevTools on the UI main screen (modules/html_ui/editor/cdp, board task 406): raw CDP clients in Node drive the editor's listener while
# windowed editors run under Xvfb. Independent parts run at the same time, each with its own editor, scratch copy of project/ and port:
#   cdp_test.mjs  stage 1: every implemented DOM/Overlay/Browser method, unknown methods, bad JSON, hostile frames, Host and Origin, selection
#                 both ways, a change in the source reaching the client.
#   css_test.mjs  stage 2: the CSS domain: sheets and their events, matched, inline and computed styles with real source ranges, every kind of
#                 edit with the file text compared exactly, undo and redo, hostile input, and edits made in the editor reaching the client.
#   dom_test.mjs  stage 3: the DOM editing commands, undo and redo, the selection afterwards, two clients.
#   overlay_test.mjs  stage 4: grid and flex overlays (drawn by the screen's own layout overlay), highlightNode's config, and the Emulation
#                 domain (the preview's size and its view's preferences, put back when the client clears, leaves or the page changes).
#   a11y_test.mjs  the accessibility tree (board task 434) and the files a page loads: the Accessibility domain, Page.getResourceTree and
#                 getResourceContent, CSS.getPlatformFontsForNode.
#   console_test.mjs  the console (board task 435): handler failures as console messages with the element and a script link, the page's own
#                 warnings, replay for a client that attaches late, clearing per client, the queries of Runtime.evaluate and hostile input.
#   events_test.mjs  events and data (board task 432): DOMDebugger.getEventListeners with script and place, the scripts the Debugger is told of,
#                 an element's bindings and why a click does or does not land (listed in the console), hostile input.
#   animation_test.mjs  animations (board task 431): the Animation domain (events, rate, pause, seek, timing edits as patches of the source),
#                 the @keyframes rules in the CSS domain and their edits, the animated styles of an element.
#   game_test.mjs  a running game (Run Project): its pages in the list, the page as the game's script changes it, style edits in the game and
#                 in the files, page edits, undo, picking, a paused game, a scene loaded again, the game stopped and run again. SHOTS=<dir>.
#   debugger_test.mjs  Sources debugging of a running game (board task 671, the spike): the game's GDScript files as the Debugger domain's scripts, a
#                 breakpoint by url, the stop with its stack and scopes, step over and out, resume, pause, breakpoints off, the console
#                 answering while the game is stopped.
#   debugger_multi_test.mjs  the same with two games run at once (Run Instances): a stop, a step and a resume of each game on its own client, and a
#                 breakpoint taken back from Godot when the DevTools that set it closes.
#   screencast_test.mjs  the picture pane (board task 472): Page.startScreencast and its frames (decoded and read pixel by pixel), the
#                 acknowledgement rule, a page that does not change, Page.captureScreenshot, the pointer and keys the pane sends back, on the
#                 UI screen's preview and on a game's views under a scale, in a CanvasLayer and in a SubViewport, and a hidden or paused one.
#   screencast_headless_test.mjs  the same commands in an editor run with --headless, which draws nothing: refused with a reason, no hang.
#   device_test.mjs  DevTools on a device (board task 655): the debug export template run as a phone's stand-in, connected to the editor's remote
#                 debugger: a game with another token, and one exported without the option, are not listed; the one exported with it is, answers
#                 DevTools, writes a style edit to the project's file through the editor, takes one client at a time. SKIPs with no debug template.
#   link_test.mjs  DevTools on a RELEASE export (board task 655, the release half): the native release template (no remote debugger) run as the
#                 device, connecting out to the editor's device link over a WebSocket: the one exported with html_ui/devtools/enable_in_release is
#                 listed once it proves the token, answers DOM and Runtime, takes a style edit to the project's file, and is one at a time; the one
#                 exported without it opens no socket at all (strace: no AF_INET socket, bind, listen or connect), one with a token the editor never
#                 saw is closed and never listed, and a stand-in editor with the wrong token is refused by the game, which closes at once and stops
#                 connecting after five wrong proofs. Needs a template built with
#                 html_ui_release_devtools=yes (off by default). SKIPs with no such release template or no strace.
#   web_link_test.mjs  the same for the web: the project exported with the web release template (nothreads, dlink), with and without the export option,
#                 served locally and run in headed Chrome on the real GPU; the page opens the browser's own WebSocket to the editor's link and is listed,
#                 answers DOM and Runtime, and the export without the option opens no WebSocket. SKIPs with no web template built with
#                 html_ui_release_devtools=yes or no system Chrome.
#   mcp_test.mjs  a stock chrome-devtools MCP server (`chrome-devtools-mcp --browserUrl`, what a coding agent is configured with) against the listener:
#                 list_pages, take_snapshot, evaluate_script (an error: a page runs no JavaScript), list_console_messages, take_screenshot (board tasks 653,
#                 744; the by-hand checks of the browser endpoint /devtools/browser/<id> always run, the MCP half SKIPs when none is installed).
# Prints "[CDP-TEST] PASS|FAIL <name>" per check and exits with the number that failed.
#
#   run.sh [editor binary]     EDITOR_BIN overrides the editor; PARTS="css_test" runs one part; KEEP=1 keeps the scratch copies;
#                              CDP_TEST_PORT picks the port of the first part.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
command -v node >/dev/null || { echo "SKIP -- node not installed"; exit 2; }
PARTS="${PARTS:-cdp_test css_test dom_test overlay_test console_test a11y_test events_test animation_test performance_test game_test device_test link_test web_link_test debugger_test debugger_multi_test screencast_test screencast_headless_test mcp_test}"
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
# The user's editor settings are never touched: each editor's config, data and cache live in its scratch folder.
mkdir -p "$WORK/master"
cp -r "$HERE/project" "$WORK/master/project"
# The font the pages use is the pixel tests' own: one copy in the repository.
mkdir -p "$WORK/master/project/fonts"
cp "$HERE/../pixel/fonts/Inter_Regular.woff2" "$WORK/master/project/fonts/"
XDG_CONFIG_HOME="$WORK/master/config" XDG_DATA_HOME="$WORK/master/data" XDG_CACHE_HOME="$WORK/master/cache" \
	"$EDITOR" --headless --path "$WORK/master/project" --import >/dev/null 2>&1 || true
BASE_PORT="${CDP_TEST_PORT:-$((20000 + RANDOM % 20000))}"
PIDS=()
N=0
for PART in $PARTS; do
	P="$WORK/$PART"
	mkdir -p "$P/cdp" "$P/home"
	cp -r "$WORK/master/project" "$P/project"
	if [[ "$PART" == debugger_multi_test ]]; then
		# Run Project starts two instances (the Run Instances dialog's own metadata), told apart by their user arguments.
		mkdir -p "$P/project/.godot/editor"
		cat > "$P/project/.godot/editor/project_metadata.cfg" <<'META'
[debug_options]

multiple_instances_enabled=true
run_instance_count=2
run_instances_config=[{"override_args": true, "arguments": "-- --slot=1", "override_features": false, "features": ""}, {"override_args": true, "arguments": "-- --slot=2", "override_features": false, "features": ""}]
META
	fi
	(
		export XDG_CONFIG_HOME="$P/home/config" XDG_DATA_HOME="$P/home/data" XDG_CACHE_HOME="$P/home/cache"
		export CDP_TEST_DIR="$P/cdp" CDP_TEST_PORT=$((BASE_PORT + N * 10)) CDP_TEST_PROJECT="$P/project"
		[[ "$PART" == link_test || "$PART" == web_link_test ]] && export CDP_TEST_LINK_PORT=$((BASE_PORT + N * 10 + 3))
		[[ "$PART" == css_test ]] && export CDP_TEST_PAGE=styled.html
		[[ "$PART" == dom_test ]] && export CDP_TEST_PAGE=dom.html
		[[ "$PART" == overlay_test ]] && export CDP_TEST_PAGE=layout.html
		[[ "$PART" == console_test ]] && export CDP_TEST_PAGE=console.html
		[[ "$PART" == a11y_test ]] && export CDP_TEST_PAGE=a11y.html
		[[ "$PART" == events_test ]] && export CDP_TEST_PAGE=events.html
		[[ "$PART" == animation_test ]] && export CDP_TEST_PAGE=animations.html
		[[ "$PART" == performance_test ]] && export CDP_TEST_PAGE=animations.html
		[[ "$PART" == screencast_test ]] && export CDP_TEST_PAGE=pic.html
		[[ "$PART" == screencast_headless_test ]] && export CDP_TEST_PAGE=pic.html
		export HERE EDITOR PART WORK="$P"
		timeout "${TIMEOUT:-600}" xvfb-run -a -s "-screen 0 1600x1000x24" bash "$HERE/inner.sh" > "$P/test.log" 2>&1
		echo $? > "$P/exit"
	) &
	PIDS+=($!)
	N=$((N + 1))
done
wait "${PIDS[@]}"
CODE=0
for PART in $PARTS; do
	cat "$WORK/$PART/test.log"
	C="$(cat "$WORK/$PART/exit" 2>/dev/null || echo 98)"
	[[ "$C" -ne 0 ]] && echo "[CDP-TEST] part $PART exit code $C"
	CODE=$((CODE + C))
	grep -E "SCRIPT ERROR|Parse Error|ERROR:.*(cdp|devtools)" "$WORK/$PART/editor.log" | head -5
done
[[ -n "${KEEP:-}" ]] && echo "kept: $WORK"
exit $((CODE > 255 ? 255 : CODE))
