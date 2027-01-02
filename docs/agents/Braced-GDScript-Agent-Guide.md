# Braced GDScript (`.gdb`): agent guide

For an AI coding agent that reads, writes, converts, or formats `.gdb` files. A `.gdb` file is GDScript with `{ }` blocks.

- **Scope:** the syntax of `.gdb`, how it maps to `.gd`, the command line tools, editor support, export, and what does not
  work. The GDScript language itself (types, signals, `await`, annotations) is official Godot's and is not repeated.
- **Last checked against:** commit `283b19100ab` (editor build `661bade8a`, braced syntax version 1), 2026-12-22.
  `docs/agents/tests/check_engine_guides.sh` runs the examples below.
- **Human docs:** the manual's [Braced GDScript](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript.html),
  [Language](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript_language.html),
  [Formatting](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/gdscript_formatting.html),
  [Converting](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript_converting.html),
  [Editors](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript_editors.html),
  [Mixing and exporting](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript_mixing_and_exporting.html), and
  [FAQ](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript_faq.html); background: wiki
  [Braced GDScript](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Braced-GDScript); developer reference
  `docs/braced_gdscript/` (start with `internals.md`).
- **Tests in the repo:** `tests/braced_gdscript/run.sh` (`--quick` for two minutes), `modules/gdscript/tests/scripts/braces/`,
  the web smoketest `webgpu_tests/braced_gdscript/fixture_project`.

## Rules

1. **A script is braced because its file name ends in `.gdb`.** Nothing inside the file marks it. The file is the class:
   `extends` and `class_name` go at the top, with no braces around the file.
2. **Whitespace does not matter in a `.gdb` file. Line breaks do.** A newline still ends a statement. `;` separates statements
   on one line. Inside `( )`, `[ ]`, and dictionary `{ }` lines break freely; elsewhere end the line with `\`.
3. **The `{` that opens a block goes on the header line:** `if x {`, `func f() -> void {`, `for i in n {`, `match v {`,
   `class A extends B {`, `} else {`. A `{` on the next line (Allman style) is an error, because a `{` at the start of a
   line is a dictionary.
4. **`{` is a block after something that can end an expression or a type** (an identifier, a literal, `)`, `]`, `}`, `self`,
   `true`, `false`, `null`, `void`, `_`) and after `=>`. It is a dictionary at the start of a line and after `=`, `:=`,
   `(`, `[`, `,`, `:`, `return`, or any operator. It is an enum body after `enum` or `enum Name`.
5. **A multi-line condition needs parentheses** (`if (a &&\n b) {`) or a trailing `\`.
6. **After `=>` a `{` is always the lambda body.** To return a dictionary write `(x) => ({ "a": x })`.
7. **Arrow lambdas have an expression or a block body, no name, no return type, and an assignment is not an expression:**
   `(p) => total += p` is a parse error; write `(p) => { total += p }`.
8. **Everything else is GDScript.** Annotations stay on the line before their statement. `.gd` and `.gdb` files `extends`,
   `preload` and `load` each other, and a `class_name` in either is global.
9. **Do not write `?.`, `??`, `++`, `--`, `===`, `let`, `function`, `this`, `switch`, C-style `for`, template strings,
   or braces around the whole file.** None exist.
10. **Never edit a `.gd` file into a `.gdb` file by hand when the converter will do it.** `--gdscript-convert` is checked
    to give the same syntax tree. Format with `--gdscript-format`, never by hand-reindenting.

## How it maps to GDScript

| `.gdb` | `.gd` |
|---|---|
| `if x { ... } else if y { ... } else { ... }` (`elif` also works; `else` may start the next line) | `if x:` / `elif y:` / `else:` with an indented body |
| `func f(a: int) -> int { return a }` | `func f(a: int) -> int:` then `return a` indented |
| `{}` as an empty body | `pass` |
| `if c { a(); b() }` (one line) | two indented lines |
| `match v { 0 { ... }  1, 2 { ... }  _ {} }` | `match v:` with indented branches |
| `var health: int = 100 { get { ... } set(value) { ... } }` | the same property with `:` blocks |
| `var s: float { get = _g, set = _s }` | `var s: float: get = _g, set = _s` |
| `c ? a : b` (nested chains group to the right) | `a if c else b` (both work in `.gdb`) |
| `x => x * 2`, `(x) => x * 2`, `() => 42` | `func(x): return x * 2` |
| `(x) => { ... }` | `func(x): ...` with a body |
| `// note`, `/* note */` | `# note` |
| `/// doc`, `/** doc */` | `## doc` |
| `&&`, `\|\|`, `!` | `and`, `or`, `not` (both work in either file type) |
| `#region Name` ... `#endregion` | the same |

The bytecode is identical, so there is no performance difference. Errors, warnings, breakpoints, and runtime errors report
the line numbers of the `.gdb` source, in the editor and in exports.

## A complete example

One script that runs headless and checks each construct. `check()` lines are what the checker verifies.

```gdb res://run/braced_syntax.gdb
extends SceneTree

signal scored(points: int)

enum State { IDLE, RUN, JUMP }

const LIMITS := { "hp": 10, "mp": 5 }

var failures := 0
var total := 0

/// The player's health, clamped between 0 and 100.
var health: int = 100 {
    get { return health }
    set(value) {
        health = clampi(value, 0, 100)
    }
}

var _speed := 1.0
var speed: float { get = _get_speed, set = _set_speed }

class Base extends RefCounted {
    var name := "base"

    func greet() -> String {
        return "hello from %s" % name
    }
}

class Child extends Base {
    func _init() {
        name = "child"
    }

    func greet() -> String {
        return super() + "!"
    }
}

func _get_speed() -> float { return _speed }
func _set_speed(value: float) -> void { _speed = maxf(value, 0.0) }

func check(ok: bool, what: String) -> void {
    print(("ok   " if ok else "FAIL ") + what)
    if not ok { failures += 1 }
}

/**
 * Names a number.
 * Returns "negative", "zero", "small" or "large".
 */
func describe(x: int) -> String {
    if x < 0 {
        return "negative"
    } elif x == 0 {
        return "zero"
    } else if x < 10 {
        return "small"
    }
    else {
        return "large"
    }
}

func classify(value: Variant) -> String {
    match value {
        0 { return "zero" }
        1, 2 { return "one or two" }
        [var first, ..] { return "array starting with %s" % first }
        { "kind": "dict" } { return "dictionary pattern" }
        var n when n is int and n > 100 { return "big" }
        _ { return "other" }
    }
    return ""
}

func is_empty_dict(d: Dictionary) -> bool {
    if d == {} { return true }
    return false
}

func ready_to_fire(ammo: int, cooldown: float) -> bool {
    if (ammo > 0 &&
            cooldown <= 0.0) {
        return true
    }
    return false
}

func sum_all(...values: Array) -> int {
    var total := 0
    for v in values { total += v }
    return total
}

func _initialize() -> void {
    // Blocks and else chains
    check(describe(-1) == "negative" and describe(0) == "zero" and describe(5) == "small" and describe(50) == "large", "if / elif / else if / else on the next line")
    // match with a dictionary pattern: the first { is a dictionary, the second opens the branch
    check(classify({ "kind": "dict" }) == "dictionary pattern" and classify([7, 8]) == "array starting with 7" and classify(500) == "big", "match branches take blocks")
    // Dictionaries and enums are still dictionaries and enums
    check(LIMITS["hp"] == 10 and State.RUN == 1 and is_empty_dict({}), "dictionary and enum braces")
    // Ternary, both spellings
    var a := 3
    check((a == 3 ? "three" : "other") == "three" and ("three" if a == 3 else "other") == "three", "c ? a : b and a if c else b")
    check((a > 10 ? "big" : a > 2 ? "medium" : "small") == "medium", "?: groups to the right")
    // Lambdas: func block, arrow expression, arrow block, arrow returning a dictionary
    var double = func(x) { return x * 2 }
    var arrow = (x) => x * 2
    var short = x => x + 1
    var block = (x) => {
        var y = x + 1
        return y * 10
    }
    var entry = (x) => ({ "value": x })
    check(double.call(4) == 8 and arrow.call(4) == 8 and short.call(1) == 2 and block.call(1) == 20 and entry.call(3)["value"] == 3, "lambdas")
    check([1, 2, 3, 4].filter(x => x % 2 == 0) == [2, 4], "an arrow lambda as an argument")
    // Properties, classes, variadic, one-line blocks, && || !
    health = 500
    speed = -3.0
    check(health == 100 and speed == 0.0, "property accessors in a block")
    check(Child.new().greet() == "hello from child!", "inner classes and super()")
    check(sum_all(1, 2, 3) == 6, "variadic functions")
    check(ready_to_fire(1, 0.0) and not ready_to_fire(0, 0.0) && !ready_to_fire(1, 5.0), "&& || ! beside and or not")
    var score := 0
    if score == 0 { score += 2; score += 1 } else { score = -1 }
    check(score == 3, "one-line blocks with ;")
    scored.connect((p) => { total += p })
    scored.emit(4)
    check(total == 4, "signals with arrow handlers") /* a block comment */
    quit(1 if failures else 0)
}
```

Run it yourself with `godot --headless --path <project> -s res://thing.gdb`: `-s` accepts a `.gdb` script.

## Tools (editor builds only)

All of these are command line options of the editor binary, not of export templates.

| Command | What it does |
|---|---|
| `godot --headless --gdscript-braces-version` | Prints the braced syntax version: `1` now, `0` for a build without braced GDScript. Plugins that read `.gdb` themselves compare it. |
| `--gdscript-format [--check] [--diff] [--preset rider\|godot\|js] <files or folders>` | Formats `.gd` and `.gdb` in place, recursing and skipping folders that start with `.`. `--check` writes nothing and exits 1 if a file would change. |
| `--gdscript-format --stdin --stdin-path <file> [--range a:b]` | Formats standard input to standard output; the path picks `.gd` or `.gdb` rules and the `.editorconfig`. Without `--stdin-path` the input is treated as `.gd`. |
| `--gdscript-convert to-gdb\|to-gd [--replace] [--keep-lines] [--preset ...] <files or folders>` | Converts. Without `--replace` the twin is written next to the original; with it the original goes and its `.uid` file follows. It does **not** update `preload`, scenes, or autoloads: for a whole project use the editor's FileSystem dock action **Convert to Braced GDScript (.gdb)** / **Convert to GDScript (.gd)**, which renames through the dock so references follow. |
| `--gdscript-format-server` | A long-running JSON format and convert service for editor plugins. |
| `--check-only -s <file>` | Parses the script and reports errors (standard Godot). |

The formatter never rebuilds code from a tree; it refuses code that does not parse and leaves the file unchanged on an
`Internal formatter error` (set `GDSCRIPT_FORMAT_DEBUG=1` to see why). The converter checks its output against the input's
syntax tree and refuses with `the converted code would not mean the same thing`.

```gdscript res://run/braced_cli.gd
extends SceneTree

var failures := 0
var exe := OS.get_executable_path()
var dir := OS.get_user_data_dir().path_join("braced_cli")


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func engine(args: Array) -> Dictionary:
	var output := []
	var code := OS.execute(exe, ["--headless", "--no-header"] + args, output, true)
	return { "code": code, "text": "\n".join(output) }


func write(name: String, text: String) -> String:
	var path := dir.path_join(name)
	var f := FileAccess.open(path, FileAccess.WRITE)
	f.store_string(text)
	f.close()
	return path


func _initialize() -> void:
	DirAccess.make_dir_recursive_absolute(dir)
	write("project.godot", "config_version=5\n")
	check(engine(["--gdscript-braces-version"]).text.strip_edges() == "1", "--gdscript-braces-version prints 1")

	# A brace on the line after its header is an error, and the message says where to move it.
	var allman := write("allman.gdb", "extends Node\nfunc f()\n{\n\treturn 1\n}\n")
	var result := engine(["--path", dir, "--check-only", "-s", allman])
	check(result.code != 0 and result.text.contains("same line"), "Allman braces are rejected")

	# Converting to .gd writes the indented twin next to the file, with the braced spellings turned back.
	var braced := write("a.gdb", "extends Node\nvar f = (x) => x * 2\nfunc g(a: int) -> String {\n    return a > 3 ? \"big\" : \"small\"  // note\n}\n")
	result = engine(["--gdscript-convert", "to-gd", braced])
	check(result.code == 0 and FileAccess.file_exists(dir.path_join("a.gd")), "--gdscript-convert to-gd writes a.gd next to a.gdb")
	var twin := FileAccess.get_file_as_string(dir.path_join("a.gd"))
	check(twin.contains("func(x): return x * 2") and twin.contains("\"big\" if a > 3 else \"small\"") and twin.contains("# note"), "braced spellings become GDScript")

	# --check reports a file that the formatter would change; formatting in place fixes it.
	check(engine(["--gdscript-format", "--check", braced]).code == 1, "--gdscript-format --check exits 1 for an unformatted file")
	check(engine(["--gdscript-format", braced]).code == 0, "--gdscript-format rewrites it")
	check(engine(["--gdscript-format", "--check", braced]).code == 0, "--gdscript-format --check exits 0 afterwards")
	quit(1 if failures else 0)
```

### Format style

`.editorconfig` (read from the script's folder upwards, to the first `root = true`) sets the style; keys override the preset.
The default preset is `rider` for `.gd` and `.gdb` alike: **tabs**, wrap at 120, operators, comments, `elif`, and trailing commas
as written, so a braced file is tab-indented unless you say otherwise. `js` is 4 spaces, `&&` `||` `!`, `//` comments,
`else if`, `{ "a": 1 }` and wraps at 100. `godot` is tabs, `and` `or` `not`, `elif`, `{"a": 1}`, two blank lines around members.

```ini
root = true

[*.{gd,gdb}]
indent_style = space
indent_size = 4

[*.gdb]
gdscript_preset = js
gdscript_operator_style = symbols
gdscript_comment_style = slashes
gdscript_elif_style = else_if
max_line_length = 100
```

Other keys: `gdscript_spaces_in_braces`, `gdscript_paren_continuation`, `gdscript_bracket_continuation`,
`gdscript_blank_lines_around_members`, `gdscript_max_blank_lines`, `gdscript_trailing_commas` (`keep`, `literals`, `all`),
`gdscript_align_assignments`, `gdscript_align_comments`, `gdscript_align_dictionary_values`, `gdscript_align_match_branches`.
Put comments on their own lines in `.editorconfig`: a trailing comment becomes part of the value.

## Editor support

| Editor | Support |
|---|---|
| Godot editor (this fork) | Highlighting, completion, go to definition, docs, warnings, breakpoints, debugger. Enter after `{` indents, `}` aligns, **Toggle Comment** uses `//`. **Edit > Reformat Code** (Ctrl+Alt+L) formats the selection or file; **Auto Indent** re-indents from braces and works on code that does not parse yet. The Create Script dialog takes a `.gdb` path; project setting `editor/script/braced_gdscript_by_default` (advanced, default off) makes `.gdb` the default. Connecting a signal writes a braced callback. |
| JetBrains Rider (2026.2+) | Plugin `godot-gdb-rider` (repo `Shane-Gadsby/godot-gdb-rider`): `.gdb` as a dialect of Rider's GdScript, completion offline, formatting through the engine, banner on a syntax version mismatch. |
| VS Code (1.85+) | Extension `godot-gdb` (language id `gdscript-braced`): highlighting, format document/selection/on save through the engine, syntax errors; completion through Godot's language server. Setting `gdscriptBraced.godotPath`. |
| Neovim, Helix, Zed | Tree-sitter grammar `godot-gdb-tree-sitter` for highlighting and folds; formatting via `--gdscript-format --stdin`. |
| Any LSP client | Godot's language server (port 6005) serves `.gdb` documents with language id `gdscript-braced` or `gdb`, including `textDocument/formatting`. |

Tools that parse `.gd` themselves (gdtoolkit's `gdlint` and `gdformat`, the official godot-tools grammar, doc generators that
read source) do not know `.gdb`. Tools that go through the engine (language server, `--doctool`, POT generation) work.
`.gdb` is also the extension of unrelated formats; on GitHub use `*.gdb linguist-language=GDScript` in `.gitattributes`.

## Export and build

- **Export presets do not change.** With **GDScript Export Mode** Text the preset ships `.gdb`; with Binary tokens or Compressed
  binary tokens (the default) it ships `.gdbc`, the same format as `.gdc` with the braces already translated. The exported
  project still names `res://...gdb` and it is remapped.
- **Export templates must come from a build with braced GDScript** (`gdscript_braces=yes`, the default) and from the same tree
  as the editor. A template without it fails at run time on every `.gdb` script, with no warning at export. An editor built
  with `gdscript_braces=no` cannot open `.gdb` at all. `./build-linux.sh` passes one value to the editor and every template.
- **Web exports** are the same: `.gdbc` in the `.pck`; rebuild web templates with the editor.
- **Stock Godot cannot load `.gdb`.** To share a project, convert it back (**Convert to GDScript (.gd)** on `res://`;
  lossless). Exported games carry their own engine and are not affected.

## What does not work, and traps

- `{` on the line after its header: error `A "{" that opens a block must be on the same line as the statement it belongs to`.
  Other block-brace errors: `Missing "}" to close the "{" opened on line N.`, `Closing "}" doesn't have an opening
  counterpart.`, `Missing "*/" to close the comment opened on line N.`
- A multi-line `if` condition without parentheses ends the statement at the line break.
- `(x) => { "a": x }` returns nothing: the `{` is a block. Use `(x) => ({ "a": x })`.
- `?` as a ternary is an error in a `.gd` file. A conversion `to-gd` rewrites braced spellings; copying `.gdb` text into `.gd` does not.
- A `.gd` and a `.gdb` with the same base name can sit in one folder; they are separate scripts. In exports their binary
  forms are `.gdc` and `.gdbc`, so they do not collide.
- The command-line converter leaves references in scenes, resources, autoloads, and other scripts alone.
- Code in this repo's `modules/gdscript`: any `get_extension() == "gd"` must be `GDScriptLanguage::is_gdscript_path()`, or `.gdb`
  silently misses that path; a change to the block-or-dictionary rule or a braced spelling bumps
  `GDScriptFormatter::BRACES_GRAMMAR_VERSION` and the Rider and tree-sitter grammars that mirror it; upstream-file changes are
  tagged `// GDB`. Read `modules/gdscript/CLAUDE.md` first.

<!-- check:api -->
`GDScript` `reload` `can_instantiate` `source_code`
`SceneTree` `quit`
`OS` `execute` `get_executable_path` `get_user_data_dir`
`FileAccess` `open` `get_file_as_string` `file_exists`

<!-- check:settings -->
`editor/script/braced_gdscript_by_default` = `false`
