# modules/dialogue

The dialogue system: `.talk` and `.cast` files, `DialogueResource`, `DialogueRunner`, and the script editor support. Read
`docs/agents/Dialogue-Agent-Guide.md` first.

## Layout

- `dialogue_tree.{h,cpp}`: the tree (`DialogueTalk::Stmt`, `Tree`), the parser, the writer, the checker and `highlight_line()`.
  Everything about the file format is here, with no Godot scene or runner types in it.
- `dialogue_resource.{h,cpp}`: `DialogueResource` (a `Tree` plus its text), the edit API, `ResourceFormatLoaderDialogue` and the saver.
- `dialogue_runner.{h,cpp}`: `DialogueRunner` (a frame stack over the tree) and `DialogueScope`, the base instance of every `Expression`.
- `editor/`: the highlighter and the problems display, built only in an editor build.
- `examples/`: the six corpus files and the cast files they use. The tests read them from here.
- `tests/test_dialogue.h`: every `[Dialogue]` test. `modules/SCsub` collects it.

## Rules

1. **The writer and the parser must stay each other's inverse.** `parse -> write -> parse` gives an equal tree (comments, notes, blank lines,
   ids, layout). A new statement kind or modifier needs a parser case, a writer case, `Tree::equals`, `stmt_to_dictionary`,
   `stmt_apply_dictionary`, a checker case and a test in the round trip group.
2. **The edit API and the text are one thing.** A graph editor must be able to build any file with the edit methods. If you add syntax,
   add the way to make it without text in the same commit.
3. **A runner never throws a file's mistakes.** Errors go to `error_raised` (or `ERR_PRINT` with no listener) and the conversation goes on
   where it can. Loading never fails on a syntax error: `get_problems()` says.
4. **Save state is plain data** (numbers, strings, arrays, dictionaries). No Objects, no `Ref`s.
5. A new class needs its XML in `doc_classes/` with a description for every entry; `config.py` lists the classes.
6. Tests: `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Dialogue]*"`. Prove a new test can fail.
