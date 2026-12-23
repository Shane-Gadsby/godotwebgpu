# Task 717, the rest: PNT-4, PNT-7, PNT-16

Follows `717.md` (PNT-8 only).

## PNT-7 done: a quiet layer renders once

A blend or isolation layer (and the other layers drawn through a viewport of their own that are not a projected plane) rendered its viewport every
frame. `CanvasPainter::_set_viewport_update()` now sets it to `VIEWPORT_UPDATE_ONCE` when the builder marked the layer static (`ViewportSpec::is_static`,
set when its content added no `dynamic_marks`: no shader reading TIME or the pointer, no Lottie, canvas or video) and no other layer is below it, and
re-arms it for a new size, a new node, or any change below it (`_invalidate_ancestors_and_viewports()`, `_reconcile()` when its children change).
`Stats::viewport_renders_armed` counts the arming.

- Not done on purpose: a layer with another layer below it keeps rendering every frame (the engine's order of nested viewports could leave an inner
  picture a frame late); filter-chain stage viewports and wrap/outer/clip viewports.
- Numbers: `tests/gpu_paint` new `layers` fixture (five blend layers and an isolated group), draw calls of every viewport in a frame 18 -> 10; the picture is
  identical with `GODOT_HTML_UI_QUIET_LAYERS=0` and with the build before. Doctest: a change beside a layer arms 0, inside it 1+, `set_quiet_layers(false)` arms 0.
- Switch: `GODOT_HTML_UI_QUIET_LAYERS=0`. Agent guide: sentence added to the painter rule.
- Risk to watch: any content that changes without going through `_invalidate_ancestors_and_viewports()` (a canvas drawn by script, a video) must set a
  dynamic mark in the builder. Those marks are the existing ones the projected-plane path already relied on.

## Timing (bq job 498, media server, GTX 1080, 5 pairs, clocks steadied)

- `layers` (PNT-7): draw calls of every viewport in a frame 18 -> 10 (-44.4%, BETTER); `layers_gpu_ms` 0.181 -> 0.181 ms (-0.1%, 95% -0.6 to +0.4, NO DIFFERENCE THAT MATTERS, the deciding row). The measured GPU time is the main viewport's, so the
  saved layer renders are not in it: the saving is the draws and passes the layers' own viewports no longer run. A timing of the whole frame would need `viewport_get_measured_render_time_gpu` of each layer viewport; not done.
- `list_icons` draws 120 -> 120 (SAME), gpu_ms 0.052 -> 0.052 (UNCLEAR, no change expected); `shadows_gpu_ms` SAME; `backdrop_gpu_ms` +0.5% (NO DIFFERENCE THAT MATTERS).
- The CPU-side findings (PNT-14, 19, 22, 23, DL-21 to 26, DOM-20) have no frame-time row: their numbers are the counters in `720.md`.

## PNT-4, left

A rounded `overflow: hidden` clip is an offscreen clip-only group. Putting it in the fragment shader needs a coverage multiply for everything inside the
clip: boxes, text (MSDF and LCD glyph paths), images, nested groups and transforms (the clip's shape in the item's own space, per item), and the
tests for each. About a week of work, not a day; not started. Design: pass the rounded rectangle (rect, four radii, transform) as an instance
uniform of the run item inside the clip, multiply the final alpha by the signed distance coverage in the canvas shaders, and keep the group as the
fallback for a clip with a polygon, a mask or a 3D context.

## PNT-16, left

Folding a colour-only `filter` (`brightness`, `contrast`, `saturate`, `hue-rotate`, `invert`, `sepia`, `grayscale`, `opacity`) into the colours of the ops
drawn inside it, so the group is not needed. The builder cannot do it for an incrementally rebuilt child chunk: `ChunkEnv` (task 712) carries
`inherited_alpha` into a rebuilt chunk but nothing for a matrix, so a child chunk rebuilt alone would paint without the fold. The painter cannot do
it either without the fold in the keys of the buckets and the text op hashes. The exact subset `brightness(k <= 1)` on a plain layer as a modulate
is possible, but it needs `ChunkEnv` and the layer params to carry it: left until `ChunkEnv` has a general inherited-colour field.
