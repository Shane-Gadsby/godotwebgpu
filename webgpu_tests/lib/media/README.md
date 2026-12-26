# Timing harness for the media server

What a `bq` timing job on the `media` machine (a GTX 1080 with its own display) needs so that its frame times are real:
a display that presents frames on the card without a cap. Keep the harness here, never only in a scratch folder.

| File | What it does |
|---|---|
| `prepare.sh <dir> [node_modules]` | Makes `<dir>/harness` for a job: `display.sh`, `probe.mjs`, `lib/launch.mjs`, the Firefox prefs, `gl_perf/` and Playwright. |
| `display.sh <command...>` | Checks that the display presents uncapped, then runs the command on it. |
| `probe.mjs` | The display check: a headed Chrome with a full-window WebGL 2 canvas, mean animation frame interval. |

## Using it in a job

    webgpu_tests/lib/media/prepare.sh $SCRATCH/job /path/to/scene_smoketest/node_modules

Take `$SCRATCH/job/harness` into the job as `{"from": "...", "to": "harness"}` and start each variant with
`bash harness/display.sh`:

    "variants": {
      "before": {"cmd": "bash harness/display.sh bash one.sh before"},
      "after": {"cmd": "bash harness/display.sh bash one.sh after"}
    }

`one.sh` can call `node harness/gl_perf/frame.mjs --dir exports/before --scene "..."`. The job needs nothing else for the
display check: the probe uses no file of the job's.

## What display.sh decides

1. In the queue's rehearsal (`spec.json` says `"rehearsal": true`): a hidden Xvfb, no check. Its numbers are thrown away.
2. On any machine but `media`: exit 76. No other machine's desktop is ever used.
3. Else it probes the media server's desktop (`:0`). On the card and under 8 ms a frame (`DISPLAY_LIMIT_MS`) passes. A
   60 Hz cap gives 16.7 ms; the empty probe page takes about 0.2 ms on the GTX 1080.
4. If it does not pass, it waits 20 s, then 40 s, and tries again (`DISPLAY_TRIES`, `DISPLAY_WAIT`).

It prints a `DISPLAY_CHECK` line with each probe's numbers, then `DISPLAY_CHOICE desktop`.

| Exit | Meaning |
|---|---|
| 75 | The desktop did not present uncapped on the card after every try. Submit again later. |
| 76 | The check could not run: nobody logged in, wrong machine, no Playwright or Chrome. Read `display_check_*.log` in the job's `out`. |
| else | The command's own. |

## The desktop

The user allows timing jobs on the media server's main display (27 December 2026). The rules: no display setting is
changed, no window of the user's is closed or moved, and it is left as it was found. `display.sh` only opens its own
windows there, which close with the job, and prints `DESKTOP_FILES_CHANGED` if IBus or dconf files differ afterwards.
The desktop's idle blanking is off (`idle-delay` 0), so nothing is inhibited.

## Why there is no private session

Earlier copies of the harness tried a private headless GNOME Shell first. It never passed: all 237 recorded rounds chose
the desktop. On GNOME Shell 46 with Xwayland 23.2.6 its X server starts and then no client gets an answer (`xrandr`
waits for ever). The likely reason, not proven, is that mutter waits for X11 services it asks `systemd1` for, which a
private bus cannot start. `A connection to the bus can't be made` in those logs was the session being torn down, not the
fault. Failures reported as "neither display presents uncapped" came from the old check, which needed particular
exports in the job; the probe needs none.
