# Train 29: crash in scroll anchoring after a full restyle

**Symptom.** `modules/html_ui/kits/game_ui/tests/run.sh` died with signal 11 in `test_kit.gd` (`_ring_targets`, a ui-tree page with `add_stylesheet_string` then `settle()`), in `HtmlView::_scroll_keep_arm()`.

**Cause.** A use-after-free older than train 29. `_scroll_keep_arm()` runs between the style pass and the layout. A full restyle (a sheet added, for one) has by then freed the whole `StylePool`, so the `style` pointers in the last layout's boxes dangle. It used to read a freed field and carry on; task 683 moved `overflow-anchor` into a record behind a pointer, so the same stale read now follows a garbage pointer.

It also lost the anchoring: without the fix a scrolled container did not keep its place when an added sheet changed the heights above it.

**Fix.** `HtmlView::_scroll_box_style()`: when `LayoutTree::retained_epoch` is not the pool's epoch, the box's style is asked for by node instead. All of `view/html_view_scroll_keep.cpp`'s reads before a layout go through it.

**Test.** `[HtmlUI][ScrollKeep] a sheet added to a scrolled page restyles in full ...`: fails 8 of 8 assertions without the fix, passes with it (with and without `MALLOC_PERTURB_=165`).

**Debugging notes (possible TASKS §3 traps).** `MALLOC_PERTURB_=165` makes stale reads of freed memory show up in any test run. A stripped editor's backtrace can be resolved by relinking the same objects without `-s` (`scons -n verbose=yes` prints the link line, a few seconds).

Nothing for the docs site or wiki.
