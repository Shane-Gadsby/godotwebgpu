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
- `dialogue_check.{h,cpp}`: `--dialogue-check` (the command line checker; also built in editor builds only).
- `editor/`: the highlighter and problems gutter (`dialogue_editor`), the Dialogue main screen (`dialogue_editor_dock`: text, graph, problems, play, find), the graph
  (`dialogue_graph_view`: every `op_*` is one edit, and the text and the tree are checked equal after it) and the preview (`dialogue_preview`). Editor build only.
- `examples/`: the six corpus files and the cast files they use. The tests read them from here.
- `tests/test_dialogue.h`, `tests/test_dialogue_graph.h` (`[EditorTools]`): every `[Dialogue]` test. `modules/SCsub` collects them.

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
7. Tests: `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Dialogue]*"`. Prove a new test can fail.
