# Task 712, the rest: the moved-box patch for an element with content and on a culled page (DL-7), DL-11, PNT-21 (DL-17 left)

Bundled with task 724. Counters first in `modules/html_ui/tests/test_html_ui_moved_patch.h` (`[HtmlUI][Paint][Chunks][Moved]`, 4 tests). Each has its old way
behind `PaintCache::test_old_moved_patch` (the old patch rule, and the old always-walk of DL-11) or `CanvasPainter::test_set_resend_layers()` (PNT-21), so one
process shows the before and the after. Every step equals a build with no paint cache (`check_equiv`), and the painter's digest is checked at each step.

## What was done

| Item | What it was | Now | Count |
|---|---|---|---|
| DL-7 | the moved-box patch (task 591: set the layer transform in place) took only a leaf box, and none on a page that culls | `moved_chunk_patchable()` lets through an element with children, text and chunks below it, and `allow_moved_patch` no longer needs `!want_cull`. What is below must be what a build for the new matrix gives: `what_moves_reads_nothing()` asks `can_reuse_chunk_from()` (the 712 test of a chunk against an environment) with the chunk's own environment moved into the layer as `push_layer()` does it (a translation shifts the visible rectangle, anything else ends it). Refused: `sub_reads_linear_exact`, `sub_vis_unsafe`, a chunk below it that is to be built again (`dirty_ancestors`), other layer, filter, mask, viewport or material ops. A patched chunk with chunks below sets `env_moved_serial` | a panel of 40 cells slid 8 times: 1 chunk and 3 ops rebuilt a step, now 0 and 0 (patched 1); the same with a third of the cells holding a chunk: 1 and 3, now 0 and 0; on a page of 900 rows that culls: 1 chunk and 15 ops, now 0 and 0 |
| DL-11 | `subtree_has_backdrop()` walked the subtree of every rounded clip painted, on every page | `StyleResult::may_have_backdrop` (as `may_have_blend`): a page with no `backdrop-filter` does not walk | 6 edits of rounded clips: 6 walks, now 0 (`PaintCache::backdrop_walks`) |
| PNT-21 | `_apply_layer()` sent the transform, the group mode and the modulate on every apply, `_patch_chunk_layer()` hashed a chunk's ops twice and counted its layers in a third loop | the node keeps what its item holds (`layer_xform`, `layer_mode`, `layer_alpha`) and sends what differs; one walk gives the hash with and without the layer parameters and the layer count (`_hash_chunk_own_ops(c, false, &with, &layers)`) | a fade step 3 render calls, now 1; a slide step 3, now 1 (`stats.layer_item_calls`) |

Functions touched, for the merge with 714 and 738 (DisplayItem layout and allocations in the same builder): `display_list_builder.cpp`:
`moved_chunk_patchable()` (rewritten), new `what_moves_reads_nothing()` and `can_reuse_chunk_from()` (`can_reuse_chunk()` now calls it), the line
`allow_moved_patch = ...` and the `first_child` test in the candidate collection, the moved-patch apply loop (two lines: the `dirty_ancestors` refusal and `env_moved_serial`),
`subtree_has_backdrop()` (an early return and a counter). `display_list_builder.h`: `test_old_moved_patch`, `backdrop_walks` in `PaintCache`. `canvas_painter.cpp`:
`_apply_layer()`, `_patch_chunk_layer()`, `_hash_chunk_own_ops()` (two optional out parameters). `canvas_painter.h`: four fields in `Node`, `layer_item_calls` in `Stats`.
No `DisplayItem` or chunk layout change. Whoever merges second follows.

## Left

- **DL-17** (`_collect_rec` walks the boxes below each enclosing clip again): not done. A clip inside a clip is walked once for each clip above it; the cost is the
  nesting depth (3 to 5 on a real page) times the boxes, and needs a pre-pass that gives each positioned box to its owner. Not measured as a cliff; a task of its own.
- **DL-11 second half** (cache the answers of `scan_opacity` and `ink_rect` in the chunk): not done. The answer depends on the element's own style as well as the
  boxes below it, so the cache needs an invalidation I could not prove safe in this batch.
- DL-7 does not patch an element whose transform, with children, reads time or the pointer, has shaders, styleboxes, backdrop, fixed or escaped children, or opacity
  other than 1 (the leaf list is unchanged), and a rotation that changes the class of the matrix is a record, as before (`rotate` 5 degrees in the test: 43 chunks).

## Timing

Bench job 608 (media server, GTX 1080; before = webgpu-4.8 at 5d25a3293fa, after = this branch; p50 microseconds of a frame; primary `list_edit_us`, chosen before the run), lines as printed:

```
* list_edit_us: before 2673 -> after 1613  -40.6% (95%: -43.9% to -37.1%)  BETTER
  list_append_us: before 9933 -> after 3988  -60.0% (95%: -62.0% to -57.9%)  BETTER
  slide_us: before 903 -> after 890  -1.0% (95%: -8.2% to +6.7%)  UNCLEAR
  slide_culled_us: before 850 -> after 842  +1.4% (95%: -13.5% to +18.9%)  UNCLEAR
  scroll_culled_us: before 1005 -> after 1037  +2.3% (95%: -8.4% to +14.4%)  UNCLEAR
  fade_us: before 763 -> after 783  +2.5% (95%: -3.8% to +9.2%)  UNCLEAR
```

`list_edit` and `list_append` are task 724's (a field of one row of 2,000; a row added each frame, `notify_list_changed("rows")` after and `notify_changed("rows")` before,
since that is what a page does with each build). The append is still 4 ms: the key of each of the 2,000 rows is evaluated on every reconcile (DATA-2 step 2). The slide,
culled slide and fade rows are UNCLEAR: those pages are cheap (a frame is about 0.8 ms of which the panel's rebuild was a few tens of microseconds), the counts above
(chunks and ops rebuilt, render calls) are the evidence there, not the clock. Bench project: `/tmp/claude-1000/s/261321234883/scratchpad/w724/bench/proj`.

## Tests

`[HtmlUI][Paint][Chunks][Moved]` 4 pass (each can fail: the old rule is its control). `[HtmlUI]` as a whole: 2,610 test cases pass, once after the last edit (`[HtmlUI][Paint]`
and the check_equiv fuzz included). Pictures: `gpu_paint/run.sh` with `BASELINE=` the build of webgpu-4.8 before (0 pixels over 3 in every fixture, MUTATE not rerun: the script is unchanged),
`live_pixels` (14 seeds on Vulkan Forward+ and on GL compatibility, 0 pixels off), `filter_group_run`, `img_shadow_run`, `text_shadow_run`, `shader_css` (18 fixtures, 0 failed), all pass;
`agent_guide/run.sh` passes; layout parity 673/673. None of those pages slide a panel with children, so DL-7's picture check is the one in the tests: the display list
and the painter's digest equal a build with no paint cache at every step (two pages, a slide, a rotation, a cell change in the same frame, out of the view and back, a scroll
with a move).
