# html_ui device checks

One page that lists every hands-on check of the phone touch card and the gamepad card (steps, what to expect), each with Pass and
Fail buttons and a notes field. It is the kit behind task 252's device parts: the page is open on the phone or the PC, the person
taps Pass or Fail, and the results come back to whoever is automating the device.

What it holds:

- A drag board pinned at the top: four cards ("Card 1" to "Card 4") and four slots, drop targets in the page. A Godot `Button`
  slot sits under the page and takes a card dragged out of it ("dropped: Card 1"), so the hand-off from the page to a Control can be
  felt.
- A toggle for `emulate_mouse_from_touch`, and the names of the connected pads at the top (it follows plug and unplug).
- Inside the checks: a pinchable panel, a "Hold me" element (long press lifts it), a plain paragraph (the page allows text
  selection there, which a long press does not do while the option is off), a paragraph with a toggle for `HtmlView.touch_text_selection`
  (long press, handles, the Copy bar), a carousel and a scrolling list that show the measured finger distance, time and scroll speed of every swipe,
  and 1-5 ratings for swipe feel and tap feel.
- Pad drags: focus a card with the D-pad, A picks up, the D-pad or the left stick moves between the slots (held, it repeats), A
  puts down, B cancels.

Results:

- Every Pass, Fail, note and rating is saved to `user://device_checks.json` (the whole state, so reopening shows it again) and
  printed as one console line, `DEVICE_CHECK {json}`, with the check id (`touch.pinch`, `pad.cancel`, ...), `result`, `note`
  and a time. Things that happen on the board print `DEVICE_EVENT {json}` (drops, long presses, swipe measurements, pinch scale).
  On a phone read them over USB with CDP (`Runtime.consoleAPICalled`).
- "Clear results" empties the file and the page.

Run it:

- On the PC: `bin/godot.linuxbsd.editor.x86_64 --path tests/html_ui_device_checks` (nothing to import, the page is read from
  `page.html` at start).
- On the web: export the `Web` preset (`export_presets.cfg` includes `page.html`) with this tree's own web template, serve it with
  the usual headers and open it in a new tab.

Checking the kit itself: `tests/html_ui_device_checks/run.sh` opens it in a window under Xvfb and lets `selfcheck.gd` drive the
pad path with injected `InputEventJoypadButton` and `InputEventJoypadMotion` events (D-pad drag to slot 3, B cancel, one slot per
stick tilt, a held stick repeating at a steady rate), a mouse drag onto the Godot slot, a two-finger pinch and the saving of results.
It prints `SELFCHECK <name> PASS|FAIL` lines and exits with the number of failures. `SHOTS=<file.png>` saves a screenshot.

Files: `checks.gd` (the checks, in card order), `page.html` (the page and its style), `main.gd` (building the page, saving),
`drop_button.gd`, `selfcheck.gd`, `run.sh`.
