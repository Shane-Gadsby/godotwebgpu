# Streaming hitch rig

The measurements behind `webgpu_notes/TASKS.md` section 2.74: a track of generated 250 m sections flown at 250 m/s, with
each section loaded in the background as the camera nears it, and the main thread's time per frame logged.

```bash
# 1. Sections (a few minutes; textures are DXT and kept between runs, scenes are rewritten). From this folder:
godot --headless --path . -s gen.gd -- sections=24 size=4096 dir=sections4k noshadow
godot --headless --path . -s gen.gd -- sections=24 size=4096 dir=sections4k_hv noshadow props=400   # the heavy set
#    (the heavy set reuses the textures: symlink the .res files of the first set into it before running)

# 2. A flight: mode=sync (load() on the main thread), threaded (load_threaded_request), streamer (SectionStreamer);
#    quality=0..3 is RenderingServer.streaming_set_quality(); attach=<ms> sets SectionStreamer.attach_budget_ms
./bench.sh /tmp/stock_1    mode=threaded quality=0 secs=22 nsec=24 dir=sections4k_hv
./bench.sh /tmp/balanced_1 mode=streamer quality=2 secs=22 nsec=24 dir=sections4k_hv

# 3. Compare (name the runs <prefix>_1.err ... <prefix>_5.err; METRIC=cpu is the default, METRIC=work is wall minus present)
REPS=1 python3 summarise.py /tmp/stock="stock" /tmp/balanced="SectionStreamer + Balanced"   # prefixes of the _<n>.err files
python3 chart.py graph.png "stock=/tmp/stock_1.err" "balanced=/tmp/balanced_1.err"

# SectionStreamer's own behaviour (signals, order, owners, unload while loading), headless; it loads res://sections,
# so generate a small set there first (any sizes):
godot --headless --path . -s gen.gd -- sections=6 size=512 dir=sections noshadow
godot --headless --path . -s test_streamer.gd
```

Read the notes' traps 2.74-a and 2.74-b before trusting a wall-clock number: Xvfb's present blocks, and a shared machine
moves percentiles by 2x. The window is 160x90 with the 3D view in a 1920x1080 SubViewport (`SUBVP=1`) for the same
reason. `fly.gd` prints `RenderingServer.streaming_get_stats()` at the end, which should not be all zeros for a run
meant to exercise pacing. The generated sections are not committed.
