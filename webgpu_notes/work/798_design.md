# Task 798: HTML UI mods that ship and load their own scripts (design)

Status: design for the lead and the user. Nothing of the sandbox is built. Part 2 (the loader, the manifest, the policy API, FULL and NONE) is built while the choice in section 9 waits. Numbers are estimates from reading the code, not measurements.

Starting point: task 665 (`webgpu_notes/pending/665.md` on w665) found that a mod's `.gd` or `.gdb` already loads from `user://` with full engine access, that a page itself runs no script, and that stripping names escaped 13 ways. 777 and 778 (merged) closed the two sandbox holes that came first. The user's answer to 665: "Yes mods should be able to ship and load scripts (sandboxed and unsandboxed, as the dev specifies)".

## 1. What a mod is

A mod is a folder under the mods folder (project setting `html_ui/mods/folder`, default `user://mods`), one folder per mod, with a manifest `mod.json` at its root:

```json
{
  "id": "dark-shop",
  "name": "Dark shop",
  "version": "1.2.0",
  "api": 1,
  "pages": { "shop": { "html": "pages/shop.html", "script": "pages/shop.gd" } },
  "sheets": ["theme.css"],
  "components": { "card": { "html": "components/card.html", "script": "components/card.gd" } },
  "scripts": "sandboxed"
}
```

- `id`: lower case letters, digits, `-` and `_`. Unique. Also the name of the tag prefix and of the policy lookup.
- `api`: the version of the mod format it was written for. A newer number than the engine knows is refused with a message.
- `pages`: named pages. Each has an `html` file and optionally a `script` that becomes the page's model (so `on:click="buy(3)"` resolves to it).
- `sheets`: style sheets the loader adds to a view that shows the mod.
- `components`: named components. Registered as the tag `<id>-<name>` (here `dark-shop-card`), so a mod can never shadow a game tag or another mod's tag. The `script` is the component's script, as for any component.
- `scripts`: what the mod asks for: `"none"` (default; the mod has no code), `"sandboxed"` (it is written to run confined) or `"full"` (it needs engine access). **A request only.** The effective mode is the developer's policy (section 2); a mod can never raise it. If the request is above the policy, the mod's scripts are refused (the pages, sheets and script-less components still load) and the console says so.
- Anything else in the folder: images, fonts, sounds, video, `.css`, `.html` read as plain files under the existing sandbox rules (`allowed_roots` = the mod's folder, `sandbox_file_types`).

What a mod cannot contain: a `.tscn` or `.tres` (a resource can carry a script that runs on load, which is why 612 and 778 refuse them), a `.talk` dialogue file (dialogue expressions run with no call filter today: 665's note on 777), `.import` or `.remap` files. Under FULL the game loads such files itself if it wants to; the loader does not.

Packaging: **folders first.** A `.pck` or `.zip` mounted with `ProjectSettings.load_resource_pack(path, false)` is a second step: a mounted pack lands in the game's `res://` namespace, so it needs a check that every file lies under `res://mods/<id>/`, which cannot be done before it is mounted. Proposed: v1 is folders (a player or an installer unzips into `user://mods`); packs come later, if the user wants single-file mods.

Load order: alphabetical by id, then by a `"after": ["other-id"]` list if needed later. Not in v1.

## 2. The developer's policy

Three values, set by the developer in code or in a project setting. The mod never sets one.

| Policy | What a mod's scripts get |
|---|---|
| `NONE` (default) | Nothing. Scripts are not loaded at all, not even parsed (a GDScript runs its `static var` initialisers when it compiles). Pages, sheets, script-less components and assets still work. |
| `SANDBOXED` | Scripts run confined (section 4). The mod gets only what the game hands it. |
| `FULL` | Scripts run as the game's own code. Full engine access. Choose it for mods you wrote or reviewed. |

The API, a new class `HtmlMods` (static methods, like `HtmlView.register_component`):

```gdscript
HtmlMods.set_default_script_policy(HtmlMods.SCRIPTS_NONE)                      # also project setting html_ui/mods/default_script_policy
HtmlMods.set_source_policy("user://mods/workshop", HtmlMods.SCRIPTS_SANDBOXED)  # everything under a folder (a "mod source")
HtmlMods.set_source_policy("res://official_mods", HtmlMods.SCRIPTS_FULL)
HtmlMods.set_mod_policy("dark-shop", HtmlMods.SCRIPTS_FULL)                     # one mod by id; wins over its source
var mods: Array[HtmlMod] = HtmlMods.scan()                                      # reads manifests only; no script is loaded
var mod: HtmlMod = HtmlMods.load_mod("user://mods/dark-shop")
mod.load_page(view, "shop")      # sandboxes the view to the mod's folder, registers the mod's components, adds its sheets, sets the model
```

Order of precedence: policy for the mod id, else the policy of the longest matching source folder, else the default. `HtmlMod` has `get_id()`, `get_name()`, `get_version()`, `get_folder()`, `get_requested_policy()`, `get_policy()` (the effective one), `get_errors()`, `get_component_tag(name)`, `load_page(view, name)`, `unload()`.

Why per source and per mod: a game ships its own mods FULL, allows a workshop folder SANDBOXED, and pins one popular reviewed mod FULL by id. A policy on the mod id could later also be pinned to a hash of the mod's files ("I reviewed this exact version"); not in v1.

Pages of a mod are **always** sandboxed views (`sandbox = true`, `allowed_roots = [mod folder]`), whatever the script policy: a page's expressions are not scripts. A sandboxed page may call methods its own scripts define, so a FULL or SANDBOXED mod script is reachable from its page by the existing rule.

Safe defaults and the web: nothing changes unless the developer asks. On a web export `FULL` is clamped to `NONE` unless the project setting `html_ui/mods/allow_full_on_web` is on, because a full script there can reach `JavaScriptBridge.eval`, which is arbitrary JavaScript in the game's own web origin (cookies, local storage, the page). Until the sandbox exists, `SANDBOXED` also behaves as `NONE`, with a console message saying so: it must never fall back to `FULL`.

## 3. How a page or component loads a mod script

A page cannot name a script and stays unable to: `sandbox_file_types` lists no `gd` or `gdb`, and component registration is a game call, not a page action. The mod loader (game code) does the loading from the manifest, after the policy check:

1. **Component scripts.** The loader calls the existing registry with the prefixed tag, the mod's html path and the script path. The registry gains an owner (`ComponentDefinition.owner_mod`), and a view that was set up by `load_page` only expands tags of its own mod (and the game's tags), so mod A cannot use mod B's components or scripts. Existing mechanics (exports set from attributes, `_ready(host)`, handler lookup) work unchanged, since the script is an ordinary component script.
2. **Page script.** The `script` of a page is instantiated (base class `HtmlComponent` or `RefCounted`) and given to the view as `model`. Handlers on the page resolve to its methods.
3. **Policy gates.** `NONE`: neither is loaded; the component registers with its template only. `FULL`: loaded with `ResourceLoader.load`, runs as the game. `SANDBOXED`: loaded through the sandboxed compile path (section 4).
4. Errors are isolated per mod: a script that fails to parse, or errors, shows in the view's console with the mod id; the component then has no behaviour, as today. After repeated runtime errors the loader may disable that mod's scripts (to decide in part 2).

## 4. Confinement for SANDBOXED, without hiding names

The sandbox must be a closed world (everything is refused unless allowed), not a deny list. 665's 13 routes: (1) `OS.get_name()`, (2) `Engine.get_singleton("OS").call("get_name")`, (3) the same `.call("execute", ...)` with no `OS` identifier, (4) `ClassDB.instantiate`, (5) `Callable(OS, "get_name").call()`, (6) `load` / `preload`, (7) `get_script()`, (8) `Engine.get_main_loop().root`, (9) `FileAccess`, (10) names built from strings (`"O" + "S"`), (11) `instance_from_id`, (12) `ProjectSettings`, (13) `Expression.new()` with dynamic calls. Also `Object.call`, `callv`, `set`, `get`, `ResourceLoader`, `JavaScriptBridge`.

### Option A. A capability mode in the GDScript VM (recommended)

A script compiled as sandboxed (a flag on the `GDScript`, set by the loader before `reload()`; inner classes and lambdas inherit it) gets two layers, both built on the 777 filter:

1. **Compile time: the world has only what was handed in.** In `GDScriptCompiler` and the analyzer, an identifier that is not a local, a member, an inner class, a constant, a builtin value type (`Vector2`, `String`, `Array`...) or an entry on the allow list is a compile error. The allow list holds the pure utility functions (maths, `str`, `typeof`, `range`...; the list 777 already decided), `HtmlElement`, `HtmlEvent`, `HtmlComponent` and the enums of those, and nothing else. So `OS`, `Engine`, `ClassDB`, `FileAccess`, `ProjectSettings`, `ResourceLoader`, `JavaScriptBridge`, every autoload and every other class do not exist. `load`, `preload`, `get_node`/`$`/`%`, `extends "path"`, `@tool`, `@onready` with a node path, and constructing `Callable` or `Signal` from an object and a name are errors. A sandboxed script may extend only `HtmlComponent` or `RefCounted`. The mod gets its capabilities as values: `_ready(host)` and `HtmlComponent.get_mod().get_api()`, an object **the game** wrote whose script-defined methods are the mod's API (the `sandbox_allowed_calls` idea, by object). The developer chooses what is in the API; that is the one place to review.
2. **Run time: every dynamic path goes through one filter.** A sandboxed script compiles to the generic call and member opcodes only (no validated, typed or direct variants), so the checks live in a handful of places: `OPCODE_CALL` (and `CALL_ASYNC`, `CALL_RETURN`, `CALL_SELF_BASE`), `GET_NAMED`, `SET_NAMED`, `GET_KEYED`, `SET_KEYED`, `GET_MEMBER`/`SET_MEMBER` on objects, `CALL_UTILITY`, `CALL_BUILTIN_TYPE` for `Callable`, `Signal` and `Object` receivers, and `CREATE_LAMBDA`. The filter is `HtmlView::sandbox_allows_call()` / `sandbox_allows_function()` extended: the receiver must be an `HtmlElement`/`HtmlEvent` (methods on an allow list per class), a plain value, the script's own instance, a script object the game owns (script-defined methods only), or an object from the API. Everything else is refused, including `call`, `callv`, `set`, `get`, `get_script`, `get_tree`, `connect`. A `Callable` is checked when called (its object and method pass the same filter), so route 5 dies even if one slipped through construction.

How each of the 13 is closed:

| # | Escape | Closed by |
|---|---|---|
| 1 | `OS.get_name()` | compile error: `OS` is not in the world |
| 2 | `Engine.get_singleton("OS").call(...)` | `Engine` is not in the world; and `get_singleton`/`call` fail the run time filter |
| 3 | `.call("execute", ...)` without `OS` | the receiver of `call` must pass the filter, and `call` itself is not on any list |
| 4 | `ClassDB.instantiate` | `ClassDB` not in the world; no native class constructor outside the allow list |
| 5 | `Callable(OS, "get_name").call()` | `Callable(obj, name)` refused at compile time; a Callable that exists is filtered at call |
| 6 | `load` / `preload` | compile error |
| 7 | `get_script()` | not on an allow list (an `Object` method of the receiver) |
| 8 | `Engine.get_main_loop().root` | `Engine` not in the world; `Node` methods are not on the list |
| 9 | `FileAccess` | not in the world |
| 10 | `"O" + "S"` | names are not resolved from strings except in `call`/`get`/`set`, which are filtered by the resolved method and receiver |
| 11 | `instance_from_id` | refused utility function (777) and not in the world |
| 12 | `ProjectSettings` | not in the world |
| 13 | `Expression.new()` | class not in the world |

Cost. 3 to 5 weeks, including the allow lists (every allowed method of `HtmlElement` is a capability: `get_model`, `get_component`, `get_frame_view` return game objects and each needs a verdict) and an escape suite: the 13 routes, one mutant test per opcode (turn a check off, a test must fail), and a fuzz pass over the parser and compiler on random sources. Per-frame cost: one flag test per call opcode when the script is not sandboxed (not measurable), and one hash lookup per object call when it is (tens of nanoseconds, the shape of today's `binding_call_filter`). It touches `gdscript_vm.cpp`, `gdscript_compiler.cpp`, `gdscript_analyzer.cpp`, which upstream edits: merge cost at every sync, kept small by putting the filter in one function in a new file and leaving a one-line hook at each opcode.

What a modder can still do: everything in GDScript and `.gdb` except reach outside: typed code, classes, lambdas, `@export`, signals declared on their own objects, `await` on a signal of an allowed object, arrays, dictionaries, all builtin types and their methods. The editor, the language server and the `.gdb` tooling work unchanged, since the same language is compiled. What they lose: the engine's classes and singletons, files, the scene tree, other scripts, threads.

Web export: the VM is the same code, so it is the same behaviour. Threads: the filter and the allow lists are read-only after set-up. The instruction budget (below) is thread local, like the VM's existing `call_depth`. A sandboxed script cannot create a `Thread` (not in the world).

Residual risk, said plainly: a missed path is an engine-wide hole for sandboxed scripts only (not for the game's own). Allowed builtin methods can still cost memory or time (`"x".repeat(10000000)`, `Array.resize(1 << 30)`); the budget bounds time, and the dangerous ones are put on the deny side of the builtin list (a short list: `repeat`, `resize` over a limit, `PackedByteArray.resize`).

### Option B. Expressions and a declarative rules table only

No scripts, no functions, no loops: a mod page keeps what it has today (`Expression` through the call filter) plus a small `event -> action` table (set a model value, toggle a class, show a slot, call a game-listed method). 1 to 2 weeks, safest, no VM work. It cannot define a function or a loop, and the user said scripts. **Part of the plan anyway**, as the way a mod with no scripts at all gets behaviour, and it is what `NONE` mods use. Per escape: the 13 routes do not exist (no script). Web and threads: nothing to do.

### Option C. A separate interpreter over the GDScript syntax tree

Reuse the tokenizer and parser (so `.gd` and `.gdb` parse for free), skip the analyzer, compiler and VM, and walk the tree in a small interpreter whose world is locals, members, builtin types and the host API object. Closed by construction: an identifier is a local, a member, a builtin or an error, and there is no `call` by name unless provided. Budgets fit in naturally. 4 to 6 weeks for a useful subset, plus fuzzing. Costs: it is a subset (no `await`, typed classes, `@export`), it is 10 to 50 times slower than the VM (fine for handlers, not for per-frame loops), and it has no `ScriptInstance`: the component system (exports set from attributes, `has_method`, `get`/`set` for the sandbox check) would need its own adapter, which is a second small project on top. Memory-safety bugs in a new interpreter are the residual risk, rather than capability leaks. Per escape: all 13 closed because none of those names exist. Web and threads: pure C++, no issue.

### Recommendation

**Option A for `SANDBOXED`, with option B as the baseline for mods with no scripts (and for `NONE`).** Reasons: mod authors keep real GDScript and `.gdb` with the editor and tooling; component scripts (which the HTML UI already runs as GDScript with exports) work unchanged; and the filter is the 777 filter extended, not a new idea. The weakness is the failure mode (a missed opcode), so the build starts with a three-day spike (compile-time closed world plus the five call opcodes, run the 13 routes) before anyone commits to the month, and the escape suite and the mutant-per-opcode test are part of "done". If the spike shows the VM has more soft spots than expected, fall back to option C for the same API; nothing in the policy, the loader or the manifest changes.

## 5. Instruction budget, errors and infinite loops

- A sandboxed script is never run without a budget. `HtmlMods` sets a thread-local counter at each entry from the host (a handler, `_ready`, `_attribute_changed`, a binding call), default 1,000,000 VM steps (a project setting, `html_ui/mods/instruction_budget`), checked at backward jumps, `ITERATE`, calls and `await` resumes only (not every opcode, so the cost is near nothing). Over budget, the call fails with an error that names the mod, and every later check in that entry fails fast, so nested frames unwind.
- The VM has no exception: a failed step returns `null` and the caller goes on. The host guard, not the VM, is the boundary: after the entry returns, the host reads a flag and reports "mod X stopped: over budget" to the page's console.
- Under `FULL` there is no budget (the mod is trusted); the console and the existing 2,048 call depth limit remain.
- A mod that errors N times in a row (default 10) has its scripts switched off for the session, with a console line. Pages and sheets stay.
- Timeouts by wall clock are not used (the main thread cannot be interrupted); steps are deterministic and testable.

## 6. Are mods wanted on the web?

Yes, but different. `user://` on the web is the browser's storage, so a mod arrives by the game downloading it (an `HTTPRequest` into `user://mods/<id>/`) or the player picking files in a file input; the loader works on whatever is in the folder, and fetching is the game's job. The safe rule is the clamp in section 2: only `NONE` (and `SANDBOXED` once built) by default, `FULL` only if the developer opts in with the project setting, because a full script has the browser's JavaScript.

## 7. Threads

Scripts and the view run on the main thread, as today. The registry and policy tables are read on that thread. The loader may read manifests on a worker later; part 2 reads on the main thread.

## 8. Plan

Part 2 (now, while the choice waits): `HtmlMods` and `HtmlMod`, the manifest reader, policy API and project settings, per-mod component prefix and scope, `FULL` and `NONE` paths, web clamp, tests with a mod folder in a test, class XML, the agent guide. `SANDBOXED` is accepted by the API and treated as `NONE` with a message until built.

If the user chooses option A: (1) three-day spike on the compile-time world and the five call opcodes; (2) the allow lists and the filter in one file; (3) the budget; (4) the escape suite, mutant tests and a fuzz run; (5) the guide, wiki and manual pages. If C: the interpreter spike first (parse a `.gdb` through the parser alone and run ten lines, one day).

## 9. The choice for the user

1. Which confinement for sandboxed mod scripts: **A** a safe mode inside GDScript itself (recommended), **C** a separate small interpreter, or **B** no confined scripts, only declarative rules.
2. Mods on the web: allowed from `NONE` and `SANDBOXED` only unless the developer opts in (recommended), or no mods on the web.
3. Packaging: folders only for now (recommended), or `.pck` mounts as well.
