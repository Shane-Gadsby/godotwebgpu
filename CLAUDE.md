# CLAUDE.md

Guidance for Claude Code in this repository. This file holds only what every session needs. The rest is in the files under
"Read before you touch": a `CLAUDE.md` in a subfolder loads by itself when you open a file there with the Read tool, and otherwise
you read it yourself.

## Project

[Estragon](https://github.com/Shane-Gadsby/godotwebgpu): a fork of Godot Engine with a WebGPU rendering driver
(`drivers/webgpu/`) as a browser export target. It targets **Forward+ (Clustered)** through Emscripten and the `emdawnwebgpu` port.
The fork also adds Box3D physics (the default 3D engine), braced GDScript (`.gdb`), HTML and CSS UI, a MetaHuman importer, and more.

- **A software adapter runs Forward Mobile, not Forward+** (swiftshader, for example a `CI=1` run): `RendererCompositorRD::initialize()`
  falls back silently under 48 sampled textures per stage. It has caused wrong conclusions: `webgpu_notes/TASKS.md` §1, §3 trap 1.
- Work goes on `webgpu-4.8`. `origin` is `Shane-Gadsby/godotwebgpu`, `upstream` is `godotengine/godot`; `main` is for releases.
  **Never push this repository.**
- Upstream merges are ordinary ones since the history was repaired. Before a sync run `misc/scripts/upstream_sync_report.py` and
  follow `webgpu_notes/TASKS.md` §3 trap 114. **Never delete** the `backup/pre-lineage-repair/*` and
  `backup/pre-claude-author-strip*` branches on `origin`.

## Keep the docs current (standing rule)

A change a user could notice (feature, setting, default, API, export option, build flag, command line argument, removal) is not
done until the docs that describe it say so. Update them as part of the same piece of work, and put this in every worker brief:

- **Class XML** (`doc/classes`, `modules/*/doc_classes`): in the same commit; every new entry gets a description.
- **The documentation site** (`../godotwebgpu-docs`) is the official manual: how to use everything, in Godot's own style. Update the
  page the change belongs to, plus the migration and differences pages when it differs from official Godot. Commit there locally
  (its `origin` is upstream's), then run `./godot-webgpu-site.sh all` once the class XML is committed: it rebuilds and publishes.
- **The wiki** (`../godotwebgpu.wiki`) is the background: what a technology is, why it was added, what it gives you, and what was
  measured. Instructions and reference belong in the
  manual, never here. A new measurement of something the wiki covers updates its `Measurements` page.
- **The HTML UI agent guide** (`modules/html_ui/docs/HTML-UI-Agent-Guide.md`): any `modules/html_ui` change, in the same commit.

## Read before you touch

| Before you change | Read |
|---|---|
| `drivers/webgpu/`, the shader pipeline, a shader that fails to convert | `drivers/webgpu/CLAUDE.md` |
| `servers/rendering/`, any renderer shader | `servers/rendering/CLAUDE.md` |
| `platform/web/`, web audio, engine JS | `platform/web/CLAUDE.md` |
| game code that uses a fork-only feature (web export, 2D lighting, water, Box3D, `.gdb`, MetaHuman, engine additions) | `docs/agents/README.md`, then the guide it names |
| `modules/html_ui/`, or any UI made with `HtmlView` | `modules/html_ui/CLAUDE.md`, and first `modules/html_ui/docs/HTML-UI-Agent-Guide.md` |
| `modules/gdscript/`, `.gdb` files | `modules/gdscript/CLAUDE.md` |
| `modules/box3d_physics/` | `modules/box3d_physics/CLAUDE.md` |
| `modules/metahuman/` | `modules/metahuman/CLAUDE.md` |
| editor lists that take drops, the update check | `editor/CLAUDE.md` |
| build scripts, templates, Emscripten, the shader bake, DLSS, FSR 3 | `webgpu_notes/guide/building.md` |
| a test tier, CI, a pull request to `main` | `webgpu_tests/CATALOGUE.md` |

## Build

```bash
source misc/scripts/ccache_env.sh       # before any scons run by hand, and again after emsdk_env.sh. Never set CCACHE_DIR

# Native editor, with CI's flags (werror, extra warnings, tests) in every tree, so the shared ccache hits. Never compiles drivers/webgpu:
scons platform=linuxbsd target=editor webgpu=yes dev_mode=yes -j$(($(nproc)-1))

# Web template (Emscripten 6.0.12), the only build that compiles the WebGPU driver:
source ~/emsdk/emsdk_env.sh && source misc/scripts/ccache_env.sh
scons platform=web target=template_release dlink_enabled=yes webgpu=yes opengl3=no threads=no -j$(($(nproc)-1))

./drivers/webgpu/wgsl_cli/build.sh      # bin/wgsl_convert_cli, after a change to a SPIR-V pass or SPIRV-Cross
./build-linux.sh --help                 # the full local build: editor and every template
```

- **Never start `scons` while another runs in the same tree**, not even a no-op (`pgrep -ax scons` first): they share
  `.sconsign5.dblite`.
- **One flag set in every tree**: the line above. Another flag set (`dev_build`, a separate `werror` build) is a full compile that
  shares nothing. Workers start builds with `bq run --cpus 4 --cwd <tree> -- ...`, so the queue keeps builds from running out of
  memory together. Run `./webgpu_tests/local_ci.sh --dev-mode` before taking a local green as CI's answer.
- A worker's tree comes from the pool: `misc/scripts/worktree_pool.sh take <task>`, and `give` after the merge. Never remove a slot.
  A "before" build comes from `worktree_pool.sh baseline path`. Details: `webgpu_notes/guide/building.md`.
- Editor and templates must come from the same shader toolchain, or an export loads no baked shaders.

## Testing

**Standing rule: test only what must be tested, run the full suites once at the end.** While work is being built (and
above all in a large build-out with several workers), each change runs only the tests it adds and the existing tests and
fixtures its change can affect, and proves once that each new test can fail. No full suite, full parity run, full matrix,
or extra `werror`/`dev_mode` build per change or per merge; benchmarks likewise run only the rows a change can move. After
everything is merged: one `werror` build, the full suites and the full benchmarks, then rerun only what failed. Put this
in every worker brief from the start.

- Find the tier for your change in `webgpu_tests/CATALOGUE.md`: `grep -n -i "<feature or folder>" webgpu_tests/CATALOGUE.md`.
- Once before a pull request to `main`: `webgpu_tests/release_preflight.sh` (the CI builds this machine can make, with their tests; `webgpu_notes/guide/building.md`).
- Engine unit tests: `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[HtmlUI]*"`. Tag editor-tool
  tests `[EditorTools]`, never `[Editor]`.
- Anything that opens a window runs on a hidden display: `xvfb-run -a -s "-screen 0 1920x1080x24" <command>`. A `--headless` editor
  has a 2x2 viewport and cannot be driven through its UI.
- Every Playwright launch sets `headless` explicitly. Headless Chrome has no real WebGPU adapter.
- Timing goes through the build queue, never by hand: `pb proc media-bench`. Counts, memory, and profiles need no queue.
- Judge renderer changes by parity with native Vulkan (`run_forward_plus.mjs --parity`), not by "the picture changed".
- `webgpu_tests/shader_corpus/expected_failures.json` is the list of accepted conversion failures. CI fails only on others.
- A new folder under `tests/` also goes into the tests unit in `scu_builders.py`.

## Linting

`pre-commit run --all-files`, or `--from-ref origin/main --to-ref HEAD` before a pull request. It rewrites files: read the diff before
adding them. clang-tidy is separate: `pre-commit run --hook-stage manual clang-tidy` (needs `compile_commands.json`).

## Rules that cross folders

- A change to `rendering_device_driver.h`, `rendering_context_driver.h`, or `rendering_shader_container.h` means checking every
  override in `drivers/webgpu/`. Code shared by drivers asks `driver->api_trait_get(RDD::API_TRAIT_*)`, never `#ifdef WEBGPU_ENABLED`,
  and a new trait needs a default in `rendering_device_driver.cpp`.
- On the web a synchronous `buffer_get_data()` or `texture_get_data()` returns an **empty array until the readback has arrived**. Treat
  empty as "no data yet".
- Physics changes are compared with Jolt and GodotPhysics3D, not judged on one engine.
- A performance problem found in passing becomes a board task with numbers and a way to reproduce it.

## Where things are

- `webgpu_notes/TASKS.md`: **the** status document: §1 state and build traps, §2 open work, §3 traps that cost time, §4 archive. It is
  1.4 MB: search it, never read it whole. Workers do not edit it: write `webgpu_notes/pending/<task>.md` and the lead folds it in at
  merge. Anything that cost an hour and would again becomes a §3 trap.
- `webgpu_site/ARCHITECTURE_AND_DESIGN.md`, `TECHNICAL_REFERENCE.md`, `PERFORMANCE_AND_OPTIMIZATION.md`, `CORRECTNESS_AND_COMPATIBILITY.md`: in-depth docs on the areas their names suggest.
- `webgpu_site/RAY_TRACING_DESIGN.md`: ray and path tracing on WebGPU Forward+: software BVH traversal by necessity (WebGPU has no hardware RT), the hybrid tiers (RT AO and shadows first, desktop-class opt-in, off on mobile), and the full path tracer saved for later (§7). Measured by `webgpu_tests/raytracing_probe/` (desktop 1.9–2.3 Grays/s incoherent, Razr 60 19 Mrays/s); status in `webgpu_notes/TASKS.md` §2.34.
- `webgpu_site/SPATIAL_AUDIO_DESIGN.md`: HRTF, dynamic occlusion, and path-traced reverb for 3D sound: physics rays measured cheap enough on the web (Box3D ~1.2 µs a ray in a wasm export), a C++ tracer between physics steps on high-priority pool threads, both halves (AudioServer and the web Sample driver) kept in parity; status in `webgpu_notes/TASKS.md` §2.69.
- `drivers/webgpu/README.md`: driver-local notes.
- **Project Boards**, https://project-boards.shanegadsby.com/#/godotwebgpu: the live task board and every question for the user (the user's own server on 192.168.1.3, shared with other projects). CLI `/media/media-server-storage/servers/project-boards/bin/pb`; `pb inbox` for answers; `pb settings` for `maxSubagents` (never exceed it). Session instructions: https://project-boards.shanegadsby.com/onboard/godotwebgpu. See `webgpu_notes/work/README.md` "The board".
- **The wiki**, https://github.com/Shane-Gadsby/godotwebgpu/wiki: what the fork's technologies are, why they were added, their
  benefits, and measured performance. Local clone `/mnt/109313D2109313D2/godot-editors/godotwebgpu.wiki`, a separate git repo
  (branch `master`) pushed on its own; the user allows pushing it, unlike this repo. `docs/braced_gdscript/` stays the developer
  reference. `README.md` links into it.
- **The documentation site**, `/mnt/109313D2109313D2/godot-editors/godotwebgpu-docs` (branch `webgpu-4.8`, a local clone of
  godotengine/godot-docs), served at https://shane-gadsby.github.io/estragon-docs/: the Godot 4.8 manual and class reference changed for
  this fork, in Godot's style and American English. **Keep it current**: a user-visible change (feature, setting, default, export
  option, build flag, command line argument) updates the manual page it belongs to, and
  `tutorials/migrating/moving_from_official_godot.rst` or `about/differences_from_official_godot.rst` when it differs from
  official Godot. `./godot-webgpu-site.sh classes|build|deploy` there regenerates the class pages from
  committed XML, builds, and publishes to GitHub Pages (`Shane-Gadsby/estragon-docs`, generated, never edited by hand) with a mirror
  on the home server. `./godot-webgpu-site.sh sync` merges upstream's new documentation. New class XML needs a description for every entry.
- `webgpu_tests/screenshot_comparison/LIVE_REPRO_METHODOLOGY.md`: how to test a specific reported bug against a real Godot project (not this repo's own fixtures): scratch-copy setup, native-Vulkan screen-recording capture, WebGPU screenshot/console capture via Playwright, export-freshness verification, and reading numeric data back out of the engine for non-visual comparisons. Use this before improvising a one-off repro script.

## Godot Coding Conventions

- C++ style: `snake_case` everywhere; classes `PascalCase`; member variables `_prefixed` or plain `snake_case`.
- Memory: `memnew(T)` / `memdelete(ptr)`, not `new`/`delete`. `Vector<T>` / `HashMap<K,V>`, not STL containers, in engine code.
- Error handling: return `ERR_*` constants; use `ERR_FAIL_COND_V(cond, val)` / `ERR_FAIL_NULL_V(ptr, val)` macros rather than manual `if` + return.
- Logging: `print_verbose(...)`, `WARN_PRINT(...)`, `ERR_PRINT(...)`. Never `printf`/`std::cout` in engine code (the native `wgsl_cli` host tool is an exception, since it's a standalone binary outside the engine runtime).
  On the web the severity shows in the player's console: a message about behaviour that is correct by design is `print_verbose`, never
  an error. `platform/web/CLAUDE.md` has the details.
- Opaque driver IDs are integers cast to/from pointers via the `ID` helper: see existing RDD methods in `drivers/webgpu/` for the pattern.
- Includes: `"..."` for project headers, `<...>` for system/third-party; no `.h` extension for standard library headers.
