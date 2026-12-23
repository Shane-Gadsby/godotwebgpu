# Spawn bench: a view made while the game runs

What a game like Tuckr does with a flying ghost: make a small `HtmlView` in code (a document, a model, a size), add it to the scene, free it
a moment later. This project makes one a frame with at most eight alive and prints one `BENCH {...}` line: the spawn (`HtmlView.new()` to
`add_child()`), the main thread CPU of a frame, and what the spawn is made of (`new`, `load`, `model`, `size`, `notify`, `add`).

`MODE` picks what is measured (task 625):

| MODE | what it does |
| --- | --- |
| `html` (default) | a new view every time, freed with `queue_free()`: what a game does today |
| `html_reuse` | the eight views are taken back and their page is loaded again: what recycling only the object would save |
| `html_pool` | `HtmlView.from_pool()` and `release_to_pool()`: the feature (task 625). Kept pages with everything reset that makes a view equal a new one |
| `html_keep` | the views keep their page, styles and layout and are given a new model: the most a pool that keeps the page could save. Not a feature: nothing else is reset, so the animation and old values leak |

`NOSPAWN=1` makes the eight views once and spawns nothing after, for the frame cost without spawning.

```bash
xvfb-run -a -s "-screen 0 1280x800x24" env MODE=html bin/godot.linuxbsd.editor.x86_64 --path modules/html_ui/tests/spawn_bench --audio-driver Dummy
modules/html_ui/tests/spawn_bench/bq_job.sh bin/godot.linuxbsd.editor.x86_64 <out folder> 625   # a job: one variant for each MODE
bq submit --machine media <out folder>/job.json --project godotwebgpu --task 625
```

The same cost in the unit tests (no renderer; `HTMLUI_BENCH=1` prints `BENCH {...}`):
`bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*NewViewBench*"`.
