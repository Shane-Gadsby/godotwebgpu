# Task 712, the last two items: DL-11 second half (the scans of a subtree are kept) and DL-17 (a collect does not walk a clip twice)

Counters first, in `modules/html_ui/tests/test_html_ui_subtree_scans.h` (`[HtmlUI][Paint][Scans]`, 5 tests). The old way is behind `PaintCache::test_no_scan_cache` and
`PaintCache::test_old_collect`, so one process shows the before and the after; every step equals a build with no paint cache.

## DL-11, second half: what was wrong and what is done

`scan_opacity()` (does a fade need a group), `ink_rect()` (how far a filter, mask or viewport reaches) and `subtree_has_backdrop()` (a rounded clip) walked the boxes below an
element again each time its chunk was built, every frame of its own opacity animation among them. Each is now two parts: the box's own (worked out each time) and the
boxes below it, kept in `DisplayChunk::scan` (`SubtreeScan` in `display_list.h`: the rectangles of the opacity scan, the union of the ink, the backdrop answer).

- `scan_kept(id)` hands the entry out for a box that has a chunk. Never for a box with a `perspective` (it moves what its children are drawn at), and the entry is made again
  when the box's `visibility` changed (the text below inherits it and has no mark of its own).
- Not kept: a scan with a `filter` below it (`plan_img_shadows()` reads the layers around the box), and an ink scan with a transform, perspective, `backface-visibility` or a
  plane of a 3D context below it (the matrix reads boxes the walk does not look at). Those are walked every time, as before.
- Dropped by `drop_scans_above()` in `try_incremental_build()`: every box of the layout damage (`subtree_boxes` also drops the boxes below it, `self_boxes` the box and above), and
  the boxes above each node with a paint change. The node's own box keeps its entry (a fade or a colour change of the box says nothing about what is below it), unless a
  pseudo-element of it sits below it (`own_dirty_ok`, it paints from the box's own style). A full build makes new chunks. A change below a box drops what it kept.
- The opacity scan keeps its answer in the order the old walk gave it: the 400 box cap and the 64 rectangle cap are counted over the whole subtree, as before.
- The ink rectangle is the box's own merged with the union of the boxes below it: it can differ from the old one in the last bit of a float where a box's size and position do not add
  up exactly (the old walk merged one rectangle at a time into the box's). The 276 pictures of the pixel tier are byte for byte the same.

Counts (`run_animation`, 12 frames of a fade, a second fade with a filter and a recoloured rounded clip, one page, same ops):

| | walks | boxes looked at | answers kept | ops rebuilt | chunks rebuilt |
|---|---|---|---|---|---|
| old way (`test_no_scan_cache`) | 48 | 2,340 | 0 | 108 | 36 |
| now | 0 | 0 | 48 | 108 | 36 |

The walks are of the view that keeps a paint cache (the check view with none is not counted). A change of a cell below the faded panel makes the panel walk once, and then not
again (`what is kept is dropped when a box below it changes`).

## DL-17: what is done

`_collect_rec()` went into every clip's region for every owner above it, and again for the clip itself. A box nested in d clips was visited d + 1 times. Inside a clip an owner
above takes only a fixed or an absolutely positioned box (every other positioned box or stacking context is claimed by the clip, `clip_claims()`). So:

- a page whose styles have no absolute or fixed box (`StyleResult::may_have_abspos`, set in `note_style()` like `may_have_backdrop`) does not look into any clip for one;
- on a page that has some, the first walk through a clip's region learns whether it saw a fixed or absolute box (`clip_region_memo`, per build); a later walk of the same build
  (the clip's own, or another owner's) does not go into a region that held none.

`_collect_rec()` now returns whether it saw one, and `_collect_into()` is the descent into a child. The first walk is the old one: a page with one clip level and a box with an
absolute box inside it make the same visits as before.

Counts (`[Scans]` clips page: three nested clips, 40 boxes in the innermost; boxes visited by the walks that find positioned boxes, full build of the page, in two views):

| page | old | now |
|---|---|---|
| no absolute box | 529 | 142 |
| an absolute box outside the clips | 531 | 282 |
| an absolute box in the innermost clip (can escape) | 537 | 537 |

The display lists of the old and the new way are equal in all three (`check_equiv`).

## Tests

`[HtmlUI][Paint][Scans]`: the animation counts above (old way walks every frame, now none, same ops); the drop on a change below, the keep on a change of its own opacity, and
`visibility`, `perspective`, a rotated child, cells replaced, a backdrop added in a clip, each equal to a fresh build; a seeded random run of 260 edits of nested fades, clips,
filters, backdrops, transforms, perspective, blend and isolation, each step equal to a build with no cache and with `test_check_scans` working out every kept answer again
(0 differ); the same run with `test_no_scan_drop` (nothing is dropped) shows 144 kept answers that differ and 248 steps that differ from a fresh build, so the check can fail; and the clips page.
The bench case `[HtmlUI][Bench712]` does nothing unless `HTML_UI_BENCH_712` is `old` or `new`.

Run once after the last edit: `[HtmlUI]` as a whole (2,761 cases pass, `LoadWork`: `sizeof(HtmlView)` 12,072, empty view 17,666 bytes, HUD 138,703: no change, nothing is added to the view);
layout parity 673/673; `gpu_paint/run.sh` with `BASELINE=` the editor binary from before (0 pixels over 3 in every fixture); `live_pixels` (30 PASS lines, both Vulkan Forward+ and
GL compatibility); `filter_group_run`, `img_shadow_run`, `text_shadow_run`, `shader_css` (18 fixtures, 0 failed); the pixel tier's 276 Godot pictures byte for byte equal before and after.
The media server job is below.

## Timing

Medians in microseconds of one frame, `[HtmlUI][Bench712]`, old way against new in one binary (`HTML_UI_BENCH_712=old|new`), a page of 1,200 boxes:

| frame | old | now |
|---|---|---|
| a fade running (opacity of a panel of 1,200 boxes) | about 360 | about 220 (-38%) |
| a filter running | about 515 | about 242 (-53%) |
| a rounded clip recoloured | about 60 | about 64 (+5%, see below) |
| first load of the page | about 6,100 | about 6,100 (equal) |

Those are three runs each on CHI, the final build (the spread of a row was under 5 microseconds). The media server (bq job 833, GTX 1080, 5 pairs) on the build before the last two
edits gave fade 783 -> 525 (-31.7%), filter 1003 -> 574 (-43.3%), load 11510 -> 11385 (unclear), the primary `frame_us` 471.6 -> 362.6 (-23.3%, 95% -27.5% to -18.9%), and clip
132 -> 155 (+16%, worse). Three later submissions of the final build to the media server (jobs 870, 880, 887) all failed with "only 0 usable pairs: too much other work on the machine",
so the final build has no media number: rerun `bq submit` of the bench job when the machine is quiet.

The clip row (a background colour on a rounded clip with 1,200 children) was the one that got worse: the rebuild of that chunk walked the clip's region once more for the new
escape flag and wrote a shared static counter in the hot loop. Counting in a member, one local per walk, and `_FORCE_INLINE_` on `_collect_into()` brought it from +20% to
+5% (60 -> 64 microseconds on CHI). The rest is the extra flag, `clip_region_known()` and the memo; it was not taken further. Not measured on the media server for the final build.

## Docs

Nothing an author can see: no setting, no class XML, no guide entry (the agent guide's performance notes do not describe these scans). `modules/html_ui/DESIGN.md` has a paragraph
in the paint cache part. Known cliffs: nothing to remove or reword.

## Functions changed (for whoever merges second)

`display_list_builder.cpp`: `subtree_has_backdrop()` (now with `backdrop_walk()`), `ink_rect()` (now with `ink_of_box()` and `ink_walk()`), `scan_opacity()` (now with `OpacityState`,
`opacity_visit()` and `opacity_below()`; the per-box body is the old one), new `scan_kept()`, `drop_scans_above()`, `drop_scan_of()`, `clip_region_known()`, `clip_region_learned()`,
`_collect_into()`; `collect()` and `_collect_rec()` (returns a bool, goes through `_collect_into()`); `try_incremental_build()` (three places: the subtree damage walk, `self_boxes`, the DOM
paint-dirty loop). `display_list.h`: `ScanUnit`, `SubtreeScan`, `DisplayChunk::scan` (its destructor and copy). `display_list_builder.h`: statics in `PaintCache`. `computed_style.h` and
`style_engine.cpp`: `may_have_abspos` (one line each at `may_have_backdrop`'s places).

## Left

- A scan with a filter, a transform, a perspective or a 3D plane below it is still walked every time (see above): the entry would need the layers or the matrices it reads.
- DL-17's skip needs a first walk of the build, so an incremental build that rebuilds one clip chunk walks its nested clips as before; the gain is on full builds, and on pages with no
  absolute or fixed box on every build that collects at all.
- The first walk through a clip's region on a page with absolute boxes is the old walk plus a flag: nothing is saved for a single level of clips.
