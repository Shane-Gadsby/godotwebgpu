# HtmlView profiling kit (task 203)

The tools the task 203 investigation used to find where HtmlView spends its time, kept here because the scratch folder
they were written in does not survive a reboot. They profile a native editor build running
`modules/html_ui/tests/bench_vs_control`, one screen and one side (Control or HtmlView) at a time.

| file | what it does |
| --- | --- |
| `prof.c` | An `LD_PRELOAD` sampler and live-allocation tracker. The program drives it with `OS.set_environment("PROF_MARK", ...)`: `cpu:<label>` starts sampling the calling thread every `PROF_US` microseconds (default 100), `cpu:off` stops, `mem:on` starts tracking allocations, `mem:dump:<label>` writes what is still alive. Output goes to `$PROF_OUT.cpu.<label>` and `$PROF_OUT.mem.<label>` at exit. |
| `bench_prof_marks.patch` | Adds those marks to the benchmark's `project/bench.gd` (load, frames, clicks) so each phase lands in its own file. Apply it to a scratch copy of the project, never to the repo's. |
| `an.py` | Turns a `.cpu.<label>` file into a table of functions, in ms per frame: `an.py <samples> <frames> [--under F] [--callers F] [--callees F]`. |
| `mem2.py` | Groups a `.mem.<label>` dump by the phase that allocated it (live bytes). |

## Steps

```bash
K=webgpu_notes/work/html_ui_profiling; W=<scratch folder>
gcc -O2 -shared -fPIC -o $W/prof.so $K/prof.c -ldl -lpthread
cp bin/godot.linuxbsd.editor.x86_64 $W/godot_sym          # a build with its symbol table (not stripped)
nm -C --defined-only $W/godot_sym | sort > $W/syms.txt    # an.py and mem2.py read syms.txt next to themselves
cp $K/an.py $K/mem2.py $W/
cp -r modules/html_ui/tests/bench_vs_control/project $W/proj && (cd $W/proj && patch -p0 < ../../$K/bench_prof_marks.patch)
# (or patch bench.gd by hand; the patch is a plain diff against the repo's bench.gd)
xvfb-run -a -s "-screen 0 1280x720x24" env -u WAYLAND_DISPLAY PROF_OUT=$W/out/inv LD_PRELOAD=$W/prof.so \
    $W/godot_sym --path $W/proj --rendering-method forward_plus --rendering-driver vulkan --audio-driver Dummy \
    -- --only=inventory --impls=html --frames=300 --warmup=40 --rounds=1 --clicks=20
python3 $W/an.py $W/out/inv.cpu.frames_inventory_html 300 --rows 40
```

Run it on an idle PC inside the bench lock, as every timing run (procedure `gpu-preflight`). The `nm` line and the patch
command are as recorded from the investigation's notes; check the patch applies to the current `bench.gd` (it was made at
29cf7f9d06e) and fix it by hand if the harness moved.
