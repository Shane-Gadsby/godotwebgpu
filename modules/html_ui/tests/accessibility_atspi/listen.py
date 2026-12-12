#!/usr/bin/env python3
"""The assistive technology's side of tests/accessibility_atspi: listens on the AT-SPI bus for announcements, focus and text events and
samples the Text interface of every text object of the app once a second. Writes one line each to the log file.

    listen.py <log> <seconds>
"""

import sys
import time

import gi

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, GLib  # noqa: E402

out = open(sys.argv[1], "w")
T0 = time.time()


def log(s):
    out.write(f"{time.time() - T0:.2f} {s}\n")
    out.flush()


def on_event(e):
    try:
        data = e.any_data.unpack() if hasattr(e.any_data, "unpack") else e.any_data
        name = e.source.get_name() if e.source else ""
        log(f"EVENT {e.type} d1={e.detail1} d2={e.detail2} any={data!r} src={name}")
    except Exception as x:  # noqa: BLE001
        log(f"EVENT {e.type} ({x})")


listener = Atspi.EventListener.new(on_event)
for kind in [
    "object:announcement",
    "object:text-caret-moved",
    "object:text-selection-changed",
    "object:text-changed:insert",
    "object:text-changed:delete",
    "object:state-changed:focused",
]:
    listener.register(kind)


def find_text_objects(acc, found):
    try:
        n = acc.get_child_count()
    except Exception:  # noqa: BLE001
        return found
    for i in range(n):
        c = acc.get_child_at_index(i)
        if c is None:
            continue
        try:
            ifaces = c.get_interfaces()
        except Exception:  # noqa: BLE001
            ifaces = []
        if "Text" in ifaces and c.get_role_name() in ("entry", "text", "password text") and c.get_name():
            found.append(c)
        find_text_objects(c, found)
    return found


def sample():
    desktop = Atspi.get_desktop(0)
    for i in range(desktop.get_child_count()):
        app = desktop.get_child_at_index(i)
        if app is None or "godot" not in (app.get_name() or ""):
            continue
        for c in find_text_objects(app, []):
            t = c.get_text_iface()
            try:
                n = t.get_character_count()
                text = Atspi.Text.get_text(t, 0, n)
                caret = Atspi.Text.get_caret_offset(t)
                sels = []
                for k in range(Atspi.Text.get_n_selections(t)):
                    r = Atspi.Text.get_selection(t, k)
                    sels.append((r.start_offset, r.end_offset))
                line = Atspi.Text.get_string_at_offset(t, caret, Atspi.TextGranularity.LINE)
                log(
                    f"SAMPLE name={c.get_name()!r} text={text!r} caret={caret} sel={sels} line={(line.content if line else None)!r}"
                )
            except Exception as x:  # noqa: BLE001
                log(f"SAMPLE name={c.get_name()!r} error={x}")
    return True


GLib.timeout_add(1000, sample)
log("listening")
GLib.timeout_add_seconds(int(sys.argv[2]), lambda: sys.exit(0))
GLib.MainLoop().run()
