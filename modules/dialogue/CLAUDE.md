# modules/dialogue

The dialogue system: `.talk` and `.cast` files, `DialogueResource`, `DialogueRunner`, and the script editor support. Read
`docs/agents/Dialogue-Agent-Guide.md` first.

## Layout

- `dialogue_tree.{h,cpp}`: the tree (`DialogueTalk::Stmt`, `Tree`), the parser, the writer, the checker and `highlight_line()`.
  Everything about the file format is here, with no Godot scene or runner types in it.
- `dialogue_resource.{h,cpp}`: `DialogueResource` (a `Tree` plus its text), the edit API, `ResourceFormatLoaderDialogue` and the saver.
- `dialogue_runner.{h,cpp}`: `DialogueRunner` (a frame stack over the tree), `DialogueScope`, the base instance of every `Expression`, and the pool weighing barks use.
- `dialogue_barks.{h,cpp}`: `DialogueBarks`, the engine singleton barks go through (`trigger`, `bark`, the "why not" trace, the clock and its host node). It owns a private
  `DialogueRunner` and weighs pools with `DialogueRunner::weigh_pool/select_candidate/say_candidate`, the same code a conversation's `call pool` uses.
- `dialogue_actor.{h,cpp}`: `DialogueActor` (a node's speaker id, bubble through `FloatingText` or an `HtmlView3D` made by class name, facing, quiet time).
- `dialogue_staging.{h,cpp}`: `DialogueStaging` (opt-in answers to `cue face_each_other`, `look_at`, `camera`, `shot`, `camera_reset`; framings; automatic facing and camera). It adds no syntax: cues are
  ordinary `cue` lines, already in the parser, the writer and the graph.
- `dialogue_lipsync_track.{h,cpp}`: `DialogueLipSyncTrack` (Rhubarb TSV/JSON/XML parsing, loudness tracks). `dialogue_lipsync.{h,cpp}`: `DialogueLipSync` (follows an actor's or a runner's voice; blend shapes, sprite frame,
  `mouth_class`). `DialogueVoiceBank` finds tracks by line ID (`get_lipsync`).
- `dialogue_check.{h,cpp}`: `--dialogue-check` (the command line checker; also built in editor builds only).
- `dialogue_fuzz.{h,cpp}`: `DialogueFuzzer`, the playthrough fuzzer (task 762). It drives the real runner through a `DialogueObserver`
  (declared in `dialogue_runner.h`), so a new runner statement kind that can be reached needs its hook there (`on_line`, `on_condition`...) or
  the fuzzer will call it unreached.
- `dialogue_diff.{h,cpp}`: `DialogueDiff`, the structural story diff and `--dialogue-diff` (task 767). A new statement kind needs a key in
  `item_key()`, a line in `describe()` and its fields in `field_diff()`.
- `dialogue_import*.{h,cpp}`: `DialogueImporter` and `--dialogue-import`: `dialogue_import.cpp` (report, tokenizer, `Out` builder, API, CLI) and one file per format (`_dialogic`, `_yarn`, `_ink`, `_articy`). Design: `webgpu_notes/pending/766.md`.
- `editor/`: the highlighter and problems gutter (`dialogue_editor`), the Dialogue main screen (`dialogue_editor_dock`: text, graph, problems, play, find), the graph
  (`dialogue_graph_view`: every `op_*` is one edit, and the text and the tree are checked equal after it) and the preview (`dialogue_preview`). Editor build only.
- The Dialogue screen's Review menu (fuzzer coverage and the Changes tab) is in `dialogue_editor_dock`; the graph tints rows from
  `DialogueGraphView::set_coverage()`.
- `examples/`: the six corpus files and the cast files they use. The tests read them from here. `examples/import/` is the importers' corpus (one folder a format), outside the six.
- `tests/test_dialogue.h`, `tests/test_dialogue_graph.h` (`[EditorTools]`), `tests/test_dialogue_localisation.h`, `tests/test_dialogue_review.h` (fuzzer, analytics, diff): every `[Dialogue]` test. `modules/SCsub` collects them.

## Rules

1. **The writer and the parser must stay each other's inverse.** `parse -> write -> parse` gives an equal tree (comments, notes, blank lines,
   ids, layout). A new statement kind or modifier needs a parser case, a writer case, `Tree::equals`, `stmt_to_dictionary`,
   `stmt_apply_dictionary`, a checker case and a test in the round trip group.
2. **The edit API and the text are one thing.** The graph editor builds any file with the edit methods. If you add syntax,
   add the way to make it without text (a row or a field in `dialogue_graph_view`) in the same commit, and a graph test for it.
3. **A runner never throws a file's mistakes.** Errors go to `error_raised` (or `ERR_PRINT` with no listener) and the conversation goes on
   where it can. Loading never fails on a syntax error: `get_problems()` says.
4. **Save state is plain data** (numbers, strings, arrays, dictionaries). No Objects, no `Ref`s.
5. A new class needs its XML in `doc_classes/` with a description for every entry; `config.py` lists the classes.
6. **Bark rules are statement fields** (`cooldown`, `actor_cooldown`, `priority`/`has_priority`, `weight`, `interrupt`, `hold`): all of rule 1's places, and a field in the graph's details dialog.
7. **Voice comes from the actor when there is one.** `DialogueActor::play_voice` owns the positional player; the runner hands a line to the speaker's actor first (`voice_from_actors`) and only plays itself when no actor takes it.
8. Tests: `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Dialogue]*"`. Prove a new test can fail.
