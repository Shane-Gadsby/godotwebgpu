# Godot WebGPU: Tasks

> The single task/status doc for this fork. It replaces 36 separate notes files
> (`HANDOFF.md`, `plan-of-attack.md`, `webrtc_web.md`, `webgpu_tests/TASKS.md`, the per-investigation
> write-ups, `review_v3/`, `stubs/`) which were consolidated here on **2026-10-14** and deleted; §5
> lists each one, what it was for, and how to read it out of git history if ever needed.
>
> **Read §1 before building, §2 before picking work up, §3 before debugging anything.**
> §4 is the archive: one entry per completed phase, kept only for cross-reference.
>
> Conventions: statuses are `OPEN` / `BLOCKED (reason)` / `DONE`. Effort estimates in §2 are for a
> **Claude Opus 5 session at medium effort**, where "session" means one focused run including builds
> and verification; items that cannot be done from this machine say so and name what they need.

---

## 1. Current state

**Branch `webgpu-4.8`**: `webgpu-4.7.2` merged with upstream `godotengine/godot`, last synced at
`4d0d43b77d` (2026-11-14, §4.113; the 4.8 beta base before it was
`7be59b463a4798834d72d6d0a2942ddd01d920ee`, §4.98). `webgpu-4.7.2` is the last
4.7-line green state. Git lineage is **repaired** (§4.16): `merge-base` against upstream is correct,
syncs are ordinary merges. `backup/pre-lineage-repair/*` and `backup/pre-claude-author-strip*` on
`origin` **must not be deleted**.

**Forward+ is at parity with native Vulkan feature by feature** as of §4.29 (2026-10-17), measured by
`run_forward_plus.mjs --parity` rather than the delta-only matrix. The earlier claim here, "no known-broken
shipped feature", was wrong: the delta matrix could not see SDFGI, volumetric fog shadows, omni cube shadows,
`DEPTH_TEXTURE` or mipmap bias diverging from native (§3 trap 28). What remains is spec-limited and listed in
§2.31; everything else in §2 is hardening, measurement, coverage or a rare non-visual error.

**Web audio is at parity with native for everything Sample playback can do** as of §4.30 (2026-10-18):
the web default (`audio/general/default_playback_type.web` = Sample) re-implements `AudioServer`'s mixer on a Web
Audio graph, and is now checked against ports of the native code sample for sample (`webgpu_tests/web_audio`) and
end to end (the smoketest's `audio_parity` scene). Bus effects and streaming are what Sample playback cannot do; they
are warned about at export and at runtime, and the ways to close them are §2.32 (deferred by decision). The editor's
lists all take drag-and-drop the same way since §4.31.

**The SPIR-V → WGSL converter is SPIRV-Cross** as of §4.36 (2026-10-25): SPIRV-Cross's WGSL backend
(`thirdparty/spirv-cross-wgsl`, four local patches, never upstreamed) after the same `run_pipeline()` passes, in the
runtime, the build-time precompile, the export-time bake and every test tier. Tint is deleted (`thirdparty/tint`,
`tint_wrapper.*`); the host tool is `bin/wgsl_convert_cli` (`drivers/webgpu/wgsl_cli/`). Forward+ parity stayed 71/71
(every arm the matrix had then), and desktop Chrome, Firefox and Chrome for Android are as fast or faster. The tag `pre-SPIR-V-Cross` marks the tree
before. Rebuild editor, `wgsl_convert_cli` and templates together after pulling it: an older editor looks for
`tint_convert_cli` (§3 trap 61). Browser-side Tint (Chrome/Dawn compiling our WGSL) is untouched.

**2026-10-26 (evening): the Forward+ matrix has 87 arms and is 87/87 against native Vulkan**, unbaked and baked, on
the merged tree (lead, 20:24). It had 71 on 2026-10-25, 82 after §4.39 (82/82 with the raycast module in the templates,
§4.38; 81/82 before, `occlusion_culling` KNOWN), then gained `dof_nan` (§4.41), `white_balance` (§4.42), `glow_nan`,
`ssr_nan` and `auto_exposure_nan` (§4.44). The bake gate's ceiling is 150 translated stages (§2.39). What landed that
day, all merged into `webgpu-4.8` and nothing pushed: **camera white balance** on `CameraAttributes` (2000–10000 K, tint
-150..150, all three renderers and the web, §4.42); **NaN containment** in bokeh DOF, glow, SSR and auto exposure
(`finite_inc.glsl`), and the MetaHuman strand NaN that showed it (§4.41, §4.44); **bake isolation**, the shader baker's
WebGPU capability answers confined to the baker's own callbacks, so the editor's frames during a web export no longer
log FSR 2 uniform mismatches and FSR 2 bakes for the target (§4.43); **MetaHuman skin pores** scaled to each mesh's UV
density (§2.33, follow-ups §2.46); and **the editor's update check** against this fork's GitHub releases (§4.45,
follow-ups §2.47). §3 traps 70–73 are what it cost. **Occlusion
culling works on the web** (§4.38): the raycast module (Embree) is in every web template by default
(`build-linux.sh --no-web-raycast` leaves it out), and the Web export option `rendering/occlusion_culling` turns it off
per export. **The performance numbers to quote come from the load-ramp benchmark** (`webgpu_tests/benchmark/run_ramp.sh`,
`webgpu_tests/README.md` §11; first results at the end of §2.30 and in `results_ramp/2026-10-26/ramp_summary.md`):
`README.md`'s performance table is generated from it, and §2.17's fps matrix is superseded. **User documentation lives in
the GitHub wiki** (§4.40), and the README was rewritten around it.

**2026-10-26 (night): `main` is green on GitHub with all of the above.** `webgpu-4.8` was merged into `main` as #20,
#21 and #22 (pushed at the user's request, for this CI fix only); 🔗 GHA on the #22 merge passed every job, the three
sanitiser editors included, and drafted release `main-41def1729690f515f19130b4a4dc099b80c80416`. #20 failed static checks on
files the work board had committed, and #21 failed the GCC sanitiser editor's link because SCU never compiled the
update-check test (§4.46, §3 traps 74 and 75).

### Verified tiers

| tier | result | when / where |
|---|---|---|
| Forward+ `--parity` and `--parity --baked`, real GPU, Chrome, full 87-arm matrix on the merged tree (tasks 24–30) | **87 / 87** both; bake gate green under the 150 ceiling (§2.39) | 2026-10-26 20:24, lead |
| `webgpu_tests/dof_nan/run.sh` (one NaN pixel through every bokeh DOF mode, glow, SSR, auto exposure; Forward+ and Mobile, native) | **0 failures** (24 DOF cases + glow, SSR, exposure; 7 failures before §4.44, 18/24 DOF before §4.41) | 2026-10-26, lead, §4.41, §4.44 |
| `webgpu_tests/bake_isolation/run.sh` (interactive Web export from a windowed editor with FSR 2 + TAA, Xvfb + Vulkan) | **PASS**: 8 editor frames during the bake, 0 mismatch errors, 8/8 FSR 2 passes baked for WebGPU (FAIL on the old editor) | 2026-10-26, lead, §4.43 |
| `webgpu_tests/metahuman/run.sh` with `nan_check.gd` | verify and nan **0 failures** after a fresh import (`run.sh` reimports when the editor is newer, §3 trap 71); `--shots` 0 failures with the pore fix | 2026-10-26, lead, §2.33, §4.41 |
| `tests/editor/project_manager/test_engine_update_label.cpp` (`--test --test-case="*EngineUpdateLabel*"`) | **3 / 3** cases; merged editor compiles | 2026-10-26, lead, §4.45 |
| 🔗 GHA on `main` (static checks, every platform's editors and templates, the 8 web templates, Linux sanitiser editors, editor plugins, draft release) | **all green** on the #22 merge, run 40321431357 | 2026-10-26, GitHub, §4.46 |
| converter smoke (`webgpu_notes/work/smoke.sh`) after each of tasks 24–28 | 276/276 interfaces, 552/552 scan facts, 0 invalid; only change override id 18 in `tonemap_mobile` (§4.42, regenerated on purpose) | 2026-10-26, lead |
| Forward+ `--parity` and `--parity --baked`, real GPU, Chrome, nothreads templates **with** the raycast module | **82 / 82**; `occlusion_culling` 29 → 8 objects, parity 0.002; scene smoketest 23 / 23 Chrome and Firefox | 2026-10-26, work/22, §4.38 |
| Forward+ `--parity`, unbaked and `--baked`, full run on the 82-arm matrix, templates without the raycast module | **81 / 82** both, `occlusion_culling` KNOWN (no culler on the web then); bake gate green at the raised ceiling (translated ~117 ≤ 130, §2.39) | 2026-10-26, lead, §4.39 |
| load-ramp benchmark (`run_ramp.sh`, 6 legs × 5 ramps × 2 runs, RTX 4080 SUPER, Chrome 156) | 60 / 60 ramp-runs converged; WebGPU Forward+ / WebGL: draws 1.23x, nodes 1.61x, fill 0.67x, lit 6.42x, particles 1.50x | 2026-10-26, `results_ramp/2026-10-26/`, §2.30 |
| Forward+ `--parity --baked`, real GPU, Chrome, after SPIRV-Cross patch 0019 | **71 / 71** (fsr2 0.142, volumetric_fog 0.001, taa 0.006); RESULT FAIL only on the pre-existing bake gate (translated 97 > 80, §2.39) | 2026-10-25, merged swap tree, §4.36 |
| Forward+ `--parity`, unbaked (every stage converted at runtime by SPIRV-Cross) | **71 / 71** | 2026-10-25, `62a570d31f` pair, §4.36 |
| Firefox desktop (Linux, wgpu on Vulkan): Forward+ `--parity`, smoketest, naga | **69 / 71** with SPIRV-Cross *and* Tint (SDFGI 0.277, Firefox-only, §2.40); smoketest **23 / 23**; naga 276/276 engine variants, 2564/2566 project stages | 2026-10-25, §4.36 |
| Chrome for Android (Razr 60): GPU ms/frame, Tint vs SPIRV-Cross+0019; fp_check Look set | fp 16.9 / 16.8, heavy 73.8 / 71.3, postfx 23.3 / 23.2, platformer 29.6 / 28.7, stress 28.8 / 28.1; 34 frames identical to Tint's | 2026-10-25, §4.36 |
| user's `cameraSim` (Ava MetaHuman), 5 views, SPIRV-Cross baked vs native Vulkan | MAD **0.00–0.03**, same as Tint-baked and as run-to-run noise; `baked 1570 / translated 0`; user: "Matches" | 2026-10-25, §4.36 |
| swap removal branch (work/9): editor + all 8 web variants `dev_mode=yes`; offline tiers | builds clean, 276 compiled / 0 failures; interface 276/276 and scan facts 552/552 against the stored references; shader_corpus 14/14, preprocessing 291/0/1, driver unit 379/0, fuzzers smoke PASS; `local_ci.sh --dev-mode --no-safari` 28 / 1 / 5 (web audio e2e nothreads, environmental: the 2026-10-23 export fails the same way) | 2026-10-25, §4.36 |
| `raytracing_probe --software` (swiftshader, 320×180, 18 k and 190 k triangles) | **12 / 12 checks**: GPU BVH traversal = CPU brute force on 66/66 sampled primary rays per scene (max \|Δt\| 1.4e-5), hit / occlusion / bounce fractions as the fixed camera predicts, depth 21 within the 48-entry stack. Throughput numbers from this adapter mean nothing | 2026-10-23, §2.34 |
| `local_ci.sh --dev-mode --no-safari --bake`, real GPU, on `e0b5115389` (PrimitiveMesh change included) | **partial, stopped by request**: werror editor + both nothreads templates built, shader corpus, every unit tier (379 / 291 / overrides / precompile / self-tests / audio 40) PASS, all re-exports PASS, **scene smoketest Chrome 22 / 22 PASS**; stopped during the Firefox smoketest: Forward+ matrix, parity, perf guard, WebRTC, lifecycle, screenshots, baked fixture **not run** | 2026-10-23, §1 "Experiments in flight" |
| `raytracing_probe` on the Razr 60 (`run_probe_phone.mjs`, Mali-G615, 1280×720, 93 k triangles, 10 dispatches) | **6 / 6 checks**, 32/32 rays = brute force; **primary 45 Mrays/s, shadow 40, incoherent bounce 19**; 1 spp primary+shadow+bounce 64.6 ms: RT is desktop-only | 2026-10-23, §2.34 |
| `raytracing_probe` on the real GPU (RTX 4080 SUPER, 1920×1080, 93 k and 945 k triangles, 20 dispatches) | **12 / 12 checks**, 66/66 rays = brute force per scene; **primary 5.3 / 3.7 Grays/s, shadow 5.4 / 3.8, incoherent bounce 2.3 / 1.9**; 1 spp primary+shadow+bounce 1.17 / 1.55 ms; timestamps = wall clock − 50–100 µs; GPU idle (4 %) during the run | 2026-10-23, §2.34 |
| web audio sample driver vs native, offline (`webgpu_tests/web_audio/run_tests.mjs`) | **40 / 40**: loop modes sample-identical to `AudioStreamPlaybackWAV`, ramps/fades, bus rules, positions, 3D high shelf within 1 dB | 2026-10-18, §4.30 |
| web audio end to end, native vs nothreads (no COOP/COEP) and threads (`run_e2e.mjs`) | `[AUDIO-CHECK] PASS` on both, every boolean equal to native, each limitation warning exactly once on web and none natively | 2026-10-18, §4.30 |
| scene smoketest with `audio_parity` (real GPU) | **22 / 22 Chrome**; `audio_parity` also passes on Firefox | 2026-10-18 |
| 3D platformer audio glue (`tests/web_audio_profiling.mjs`) | **0.002 ms/frame** (0.029 before §4.30, 0.148 before §2.30) | 2026-10-18 |
| editor drag-and-drop onto every list (`tests/editor_drop/run.sh`, Xvfb) | **32 / 32** real drags; editor `-Werror` clean as a `dev_mode=yes` build | 2026-10-18, §4.31 |
| native editor + web template build | 0 errors, 0 warnings, incl. `warnings=extra werror=yes` | 2026-10-05, 4.8 port (§4.15) |
| `wgsl_precompile.py` | 274 compiled, 0 glsl / 0 tint failures; **deterministic** (two runs, different `PYTHONHASHSEED`, byte-identical 1,806,893 B header) | 2026-10-14, `597d27e09` (§2.16 gap 5) |
| `shader_corpus` | 14 / 0 | 4.8 |
| `driver_unit_tests` | 379 / 0 | 2026-10-17, §4.29 |
| `preprocessing_tests` | 291 / 0 / 1 skip | 2026-10-17, §4.29 (tests 24-27, `spirv-val` on each output) |
| full `local_ci.sh --dev-mode --no-safari` with `WEBGPU_REAL_GPU=1`, after §4.29 | **29 passed / 0 failed / 2 skipped (Safari)**: werror editor + both nothreads templates, every unit tier, scene smoketest 21/21 Chrome + Firefox, perf guard, Forward+ matrix **71/71**, **parity vs native Vulkan 71/71**, WebRTC 9 fixtures, lifecycle, screenshots | 2026-10-17, uncommitted §4.29 tree |
| `resource_lifecycle` | 6 / 0 | 2026-10-14, real GPU |
| `screenshot_comparison` | 8 / 0 | 2026-10-14, real GPU (was last recorded at 4.7.2) |
| scene smoketest (Chrome, container) | 20 pass / 0 fail / 0 skip | 4.8, swiftshader → **Forward Mobile** |
| scene smoketest (real GPU) | 21 / 0 on Chrome **and** Firefox | 2026-10-14, after §2.1 |
| scene smoketest (swiftshader) | 21 / 0 | 2026-10-14, after §2.12's deletion and §2.13's warning |
| Forward+ feature matrix | **64 / 64** on real GPU, Chrome; VoxelGI now 7.743 vs Vulkan 7.742 | 2026-10-14, after §2.11's fix (`4d407aacc`); re-run in the final `local_ci.sh --dev-mode` at `23246cb66` |
| full `local_ci.sh --dev-mode` with `WEBGPU_REAL_GPU=1` | all stages green incl. fog, fonts, smoketest Chrome+Firefox, lifecycle, screenshots 8/8; WebRTC 516 assertions (rerun by hand: the stage skipped on a Playwright mismatch, §3 trap 3a) | 2026-10-14, `23246cb66` |
| full `local_ci.sh --dev-mode --bake` with `WEBGPU_REAL_GPU=1` | green through the baked matrix (`baked: 415, translated: 33`); the WebRTC stage SKIPped on trap 3a's Playwright mismatch, so WebRTC (258 assertions, web half), lifecycle and screenshots (8/8) were rerun by hand and passed | 2026-10-14, `af3d57ddd1` (2 MB push-constant ring) |
| Forward+ matrix, unbaked **and** `--baked` | 64 / 64 both; 60 of 64 deltas within 3% of the pre-optimisation run (`ambient_light` bimodal on unbaked, particles noisy) | 2026-10-15, real GPU, after the encoder-split removal, range flushes, staging coalescing and `firstInstance` for Forward+ (§2.17) |
| scene smoketest (real GPU, Chrome) | 21 / 21 on fresh exports (needs `GODOT_EDITOR_BIN`/`GODOT_TEMPLATE_ZIP` set, §3 measurement traps) | 2026-10-15 |
| `perf_guard` (new, §2.16 gap 4) | green on real GPU and on swiftshader; 2 encoders + 2 submits per frame, 64-350 KB `writeBuffer` per frame; `PERF_GUARD_SCALE=0.1` goes red | 2026-10-15 |
| WebRTC parity (real WebGPU path) | **353 / 353** across nothreads, threads, dlink and baked; the fixture had never run on WebGPU before today (§2.29) | 2026-10-15, real GPU |
| user's `cameraSim` project, baked export | 163 fps, `baked 427 / translated 0`, 2.0 s stall, renders correctly (§2.14) | 2026-10-15 |
| user's `cameraSim` project, **export time** (§4.23) | baked export **27–31 s → 7.8 s** cold (924 unique stages through Tint in 1.8 s), **4.2 s** with a warm WGSL cache (the unbaked export is 3.8 s); containers byte-identical to the old path; `index.pck` 14.9 MB + `index.shaders.pck` 35.6 MB, the latter md5-stable across exports; the browser fetches both, `baked 747 / translated 0`, Forward+ | 2026-10-17 |
| user's `sewer-shift` project, baked export | **0 unbaked warnings** (was 28 from a stale editor, §4.27): 2317 stages, 558 duplicates, 913 from the WGSL cache, 846 declined up front by `_wgsl_unsupported_reason()` at `print_verbose`; `index.shaders.pck` produced | 2026-10-17, `fae7d95feb` |
| warning channel (§4.28) | `_godot_js_os_print_warning` present in the linked release nothreads template with its `GodotConfig.on_print_warning … else console.warn` body (survives DCE); eslint + clang-format clean | 2026-10-17, `d937802c50` |
| cache prunes (§4.23) | project copy: `.godot/exported` 2 → 1 dir, `.godot/shader_cache` 1,107 → 80 group dirs (94 → 3 MB); warm export unchanged afterwards | 2026-10-17 |
| heavy Forward+ scene, baked | `baked 759 / translated 0`, stall 18.5 -> 7.7 s, 155 fps uncapped, push-constant writes 3608 -> 106 per frame | 2026-10-15, §2.6 / §2.17 |
| benchmark matrix (7 scenes x native / WebGL / WebGPU Mobile / WebGPU Forward+) | capped: everything at the 165 Hz cap, post-fx fixed 91 -> 165; uncapped (corrected): WebGPU 25-50% of native, Forward+ within 3-10% of Mobile except post-fx (414 vs 583) | 2026-10-15, §2.17 |
| heavy Forward+ scene, uncapped, after all CPU work | ~220 fps (was 176), 1109 draws (was 3549), `setVertexBuffer` 82 (was 3371), push-constant writes 148 (was 3608); pixel-identical (max diff 1/255) | 2026-10-15, `bc9f4d3768`, §2.17 / §2.30 |
| Forward+ matrix, **baked** export | **64 / 64**, `baked: 415, translated: 33`; now a CI tier (`local_ci.sh --bake`, fails on `baked == 0`, `translated > 80` or a cache-mismatch warning: verified red on an unbaked export) | 2026-10-14, `64de4bda4`, §2.29 |
| scene smoketest, **baked** export (real GPU, Chrome) | **21 / 21**; `--baked` asserts the shader cache was used (gl_compatibility projects exempt); export takes ~6.6 min | 2026-10-14, `231e6ca1e`, §2.29 |
| heavy Forward+ scene (3549 draws/frame) | 164 fps, `ringOverflows: 0` (was 1), `rwShadowRefreshes: 40` | 2026-10-14, `af3d57ddd`, §2.6 |
| WebRTC parity | 9 fixtures × 3 export variants × 2 browsers = 54 identical native-vs-web diffs | 4.8 |
| WebRTC congestion | native/web agree at 91-97% on every transfer mode | 4.8, after the F10 fix |
| real-hardware Forward+ (RTX 4080 SUPER) | Chrome 0 errors, Firefox 0 real errors, both report Forward+, output matches native Vulkan | 2026-10-05 (§4.15) |
| editor (`webgpu=yes`) + nothreads + threads + threads/dlink templates, one tree | all four build; changed files `-Werror` clean as `dev_mode=yes` objects in editor, nothreads and threads configs | 2026-10-16, `db437ca832` (§2.5) |
| scene smoketest (real GPU) after the render thread, and again after PR #123996 | **21 / 21 Chrome and Firefox**, then 21 / 21 Chrome on the audio rebuild | 2026-10-16 |
| Forward+ feature matrix | **64 / 64** | 2026-10-16, `db437ca832` tree |
| Separate render thread (`threads=yes`, `thread_model=2`) | platformer, cameraSim, heavy and four benchmark scenes at the 165 Hz cap on Chrome **and Firefox 155**, dlink too; cameraSim pixel-identical to nothreads (FPS counter text aside); `requestQuit()` clean | 2026-10-16, §2.5 |
| before/after matrix, 7 scenes × {before, nothreads, Safe, Separate, dlink+Separate} | main thread −8% (fixes) / −82% (with the render thread) averaged; heavy GPU 3.40 → 1.46 ms, 229 → 292 fps uncapped; table in §2.5 and `README.md` | 2026-10-16 |
| user's `cameraSim` project, Separate mode | 164 fps capped, main thread 0.51 → 0.09 ms/frame, GPU 0.64 → 0.58 ms | 2026-10-16 |
| Safari | **never run** | §2.8: macOS only |
| Android (Chrome 154, Motorola Razr 60 / Mali-G615) | **first run 2026-10-17**: cameraSim Forward+ 1080p 20.5 fps, GPU-bound (48.7 ms GPU/frame: lighting pass 28, bokeh DOF 14.5); `scaling_3d/scale=0.5` → 59.6 fps | §2.9 |

Reference numbers: the user's project cold-loads with a **~1.0 s** stall (was ~9.2 s),
`{baked: 360, translated: 0}`; BC1 compression is equivalent to uncompressed at RMSE 0.0006.
Over a **20 Mbit/s** link with gzip, a baked export of `3d/platformer` reaches its first frame in
**12.9 s** (was 25.7 s before §2.27's SPIR-V drop; the unbaked export takes 17.7 s), pck 65.4 MB / 11.2 MB
gzipped. See §2.27 and §4.15 before optimising anything CPU-side for load time.

### Experiments in flight: 2026-10-23 (read this first next session)

Two things were started and deliberately not finished; each has everything it needs to be picked up without
re-deriving anything. Both commits are local on `webgpu-4.8` (`127ce9a34c`, `d64e8a2602` and this doc); nothing pushed.

| experiment | state | how to run it | what the result decides |
|---|---|---|---|
| **PrimitiveMesh arrays rebuilt on the CPU** (§3 trap 54, `127ce9a34c`) | committed. **Partly verified 2026-10-23** by `WEBGPU_REAL_GPU=1 ./webgpu_tests/local_ci.sh --dev-mode --no-safari --bake`: the dev-mode (`werror`) editor and both web templates built clean, every unit tier passed, every scene re-exported, and the **scene smoketest passed 22/22 on Chrome on the real GPU** (the first real-scene run of the change). **Stopped by request during the Firefox smoketest**; the Forward+ matrix, parity, perf guard, WebRTC, lifecycle, screenshots and the baked fixture did not run. `bin/` now holds dev-mode builds of `e0b5115389`; the smoketest exports match them. | Same command, when wanted: `pgrep -ax scons` (idle), then `WEBGPU_REAL_GPU=1 ./webgpu_tests/local_ci.sh --dev-mode --no-safari --bake` (~1 h; `--no-rebuild` reuses the 2026-10-23 builds and exports, which are from `e0b5115389` + docs-only commits, so they are current). Then re-export `/mnt/109313D2109313D2/godot-game-dev/webgpu-test` from `bin/godot.linuxbsd.editor.x86_64` and load it: the TressFX collider's `mesh has no extent` must be gone. | green → done, record it in §4. A regression could only come from a `surface_get_arrays()` caller that relied on the quantized readback values. Worth a sweep for other synchronous readbacks in driver-agnostic code (trap 54's general lesson). |
| **Ray / path tracing on Forward+** (§2.34) | investigation written; probe `webgpu_tests/raytracing_probe/` written, self-checking, **measured on both devices 2026-10-23**. Desktop (RTX 4080 SUPER, 1080p): **1.9–2.3 Grays/s incoherent, 3.7–5.3 Grays/s coherent**, 1 spp primary + shadow + bounce = 1.2–1.6 ms. The gate for full-resolution RT shadows/AO was 600 Mrays/s. Phone (Razr 60, Mali-G615, 720p): **19 Mrays/s incoherent, 40–45 coherent**, 1 spp = 65 ms. A hundred times less. Traversal matched brute force on every sampled ray on both. | Desktop: `cd webgpu_tests/raytracing_probe && node run_probe.mjs --shot probe.png` on an idle GPU (`nvidia-smi`). Phone on USB: `node run_probe_phone.mjs --shot phone.png --display 4627039422300187648` (serves, `adb reverse`, opens the tab through CDP, reads the result, closes only its tab). Both exit 0/1 on the checks. | **Decided: build Tier A as a desktop-class opt-in** (§2.34 step 2: RT AO writing the SSAO texture, then RT shadows through `sscs_buffer`, behind a project setting, default off, disabled on mobile-class adapters). Nothing left to measure before starting. |

How to talk about them: `webgpu_site/RAY_TRACING_DESIGN.md` is the design (and §7 there is the full path tracer, saved for
later); §2.34 holds the research trail and measurements (why software-only, upstream's RT API and who uses it, the four tiers,
the shared acceleration-structure layer, WebGPU's constraints, the budget arithmetic); `webgpu_tests/raytracing_probe/README.md`
says what each kernel stands for and how to read Mrays/s; §3 trap 54 is the readback lesson behind the first experiment.
The probe's `--software` run is a correctness test with an exit code and could join `local_ci.sh`; it is not wired in yet.

### What is built right now: snapshot 2026-10-16 (end of the render-thread day), HEAD after `2c3544102e`

**Read the 2026-10-18 additions first:** §4.30 (web audio parity, its two test tiers, the warnings), §2.32 (the
deferred audio gaps, with trade-offs), §4.31 (editor drag-and-drop), §4.32 (AccessKit), §3 traps 32-34. Every
commit is local; everything in `bin/` (editor, Linux templates, all eight web templates) is from a full `build-linux.sh`
run of this tree on 2026-10-18 17:08-17:17.

**Read the 2026-10-16 additions next:** §2.5 (the separate web render thread is implemented and measured: design, traps,
before/after table), §2.30 (SSIL hoist pass, read-write storage textures, the upstream shadow-atlas bug, prepare-for-use trait,
Web Audio writes, PR #123996 cherry-picked), §3 traps 21 and 22. `bin/` editor (`webgpu=yes`) is from the `b4de0b0b4b` tree;
all eight web templates (release/debug × nothreads/threads × dlink or not) were relinked after it with the
`SharedArrayBuffer` guard in `library_godot_audio.js` (trap 22: the cherry-picked PR #123996 broke every `threads=no` export
served without COOP/COEP). The last full verification: Forward+ 64/64, scene smoketest 21/21 Chrome + Firefox, unit tests,
`-Werror` objects (§1 tiers) on `db437ca832`; the export option and the guard were verified by export + browser run. Scratch exports/measurement scripts for the
before/after table live in this session's scratchpad only (`exports_matrix.sh`, `measure_matrix.sh`, `thrprof.mjs`).

**Read the 2026-10-15 additions next:** §2.6, §2.14-2.17, §2.19, §2.22, §2.29 changed state today; the driver changed (encoder split removed, `buffer_flush_range`, deferred staging uploads, Forward+ `firstInstance`) and the full `local_ci.sh` was *not* re-run on the final tree: the individual tiers in "Verified tiers" were, each against fresh exports. Working tree clean; **nothing pushed** (every commit below is local on `webgpu-4.8`, per the standing
no-push rule). The last full `WEBGPU_REAL_GPU=1 ./webgpu_tests/local_ci.sh --dev-mode --bake` was green on the
source of `af3d57ddd1` (the commits since are docs, tests, `wgsl_precompile.py` include roots and the `features.js` WebGL probe flag) (see "Verified tiers" caveats: the WebRTC stage needed a manual rerun, §3 trap 3a).

| artifact | state |
|---|---|
| **2026-10-18, full `build-linux.sh` (17:08-17:17)** | editor, Linux templates and all eight web templates (dlink included) rebuilt together from this tree: after §4.30-4.32, so every template matches the editor's baker and the editor's export (no position-worklet file) |
| **after §4.30's follow-up (2026-10-18)** | editor and the four non-dlink web templates rebuilt again for the warnings, the `changed` re-render and the `AudioServer::finish()` leak fix |
| **after §4.30 (2026-10-18)** | `build-linux.sh --skip-native-templates --web-dlink no` rebuilt `godot.linuxbsd.editor.x86_64` and all four non-dlink web templates (debug/release × threads/nothreads) on the §4.30 tree. The editor no longer lists `*.audio.position.worklet.js` in a PWA cache, so pair it with templates from this tree or later; the dlink zips (Oct 17) predate §4.30 |
| **after §4.29 (`f59c88668d`)** | `local_ci.sh --dev-mode` rebuilt `godot.linuxbsd.editor.x86_64`, `godot.web.template_release.wasm32.nothreads.zip` and `…nothreads.dlink.zip` as **`dev_mode=yes`** builds of that tree. Fine for tests, not for benchmarks. The **installed** export templates (`~/.local/share/godot/export_templates/4.8.dev/`) predate §4.29's shader changes: run `./build-linux.sh` before exporting real projects. The rows below describe the earlier state |
| `godot.linuxbsd.editor.x86_64` | rebuilt 2026-10-17 with `webgpu=yes` on the uncommitted §4.23 tree (batched bake, WGSL cache, separate shader pack, cache prunes). Matches the nothreads release template below only |
| `godot.web.template_release.wasm32.nothreads.zip` | rebuilt 2026-10-17 on the same tree and installed over `~/.local/share/godot/export_templates/4.8.dev/web_nothreads_release.zip` (previous zip backed up in the session scratchpad). Loads `index.shaders.pck`, `baked 747 / translated 0`. **The other seven installed web templates predate the shell change**: rerun `build-linux.sh` before exporting other preset combinations |
| `godot.web.template_release.wasm32.nothreads.dlink.zip` | from the CI run before the late rebuilds (19:10). Compile check only: nothing loads it. **Stale** w.r.t. HEAD |
| `godot.linuxbsd.editor.dev.x86_64` | `dev_build=yes` native build from 2026-10-16 (compile check of the §2.5 server changes); not for exports |
| `godot.web.template_release.wasm32.zip` (threads) | rebuilt 2026-10-16 at the same tree; runs the Separate render thread with `thread_model=2` (§2.5). `template_debug` zips are **stale** (Oct 14-16, various trees) |
| `godot.linuxbsd.editor.double.x86_64` | §2.23's `precision=double` check; keep or delete freely |

Scratch state worth knowing about (all outside git): `/tmp/plat_baked`, `/tmp/plat_unbaked` (platformer
exports used for the §2.27 re-measurement), `/tmp/fpref*` (native-Vulkan reference frames). `webgpu_tests/
scene_smoketest/exports/*` and `forward_plus/export{,_heavy}` are regenerated by CI and gitignored.

#### What landed 2026-10-20, in order (on `webgpu-4.8`)

| commit | item | what it did |
|---|---|---|
| `98b210017` | §2.27, §2.18 | Shader variant pruning (`ShaderRD::GroupBakeRequirement`, `shader_baker/variant_pruning`): unreachable groups not baked, unverified ones into the lazily fetched `<name>.shaders_extra.bin` (platformer startup shaders 10.7 → 1.84 MB gzipped). Per-family texture packs (`vram_texture_compression/separate_packs`): the browser fetches only the family it samples |
| `c19a9a73e` | §2.4 | Driver creates shader modules and compute pipelines on first use: the startup stall was the GPU process compiling ~90 unused compute pipelines and ~500 modules while the startup waited on frames (callMain → first frame 6.8 → 2.8 s, swiftshader) |
| — | §2.4 | `startup_phases/gpu_process_trace.mjs`: traces the page and the GPU process with Dawn's categories; `webgpu_site` docs and FAQ updated |
| `fcec15d2d` | §2.4 | Deferred compute pipelines prewarmed in the background (`createComputePipelineAsync()`) from ~120 frames after startup |
| `3ce02f33e` | §4.34 | Editor: per-project default folders for new files |
| `84ab9213d` | §2.4 | Render pipelines compiled in the background created with `createRenderPipelineAsync()` (`PipelineHashMapRD` + two new `RenderingDeviceDriver` virtuals); `gpu_process_trace.mjs --after`. First real-GPU numbers (sewer-shift, RTX 4080): `CrGpuMain` before the first frame 810 → 550 ms, sync render pipelines after it 1.35 → 0.17 s, no pipeline stall looking around |
| `8bf30f3c2` | §4.35, §3 trap 41-42 | CI: editors zipped on the build runner (they shipped without their executable bit), manual per-platform editor workflows; `local_ci.sh` no longer dies at the first SKIP or FAIL |
| `8443c40c5` | §2.4, §3 trap 43 | `webrtc_parity`'s Chrome device loss: the local launch ran headless (swiftshader, no canvas present); bisected to the innocent `c19a9a73e`, fixed with `headless: isCI` (353/353) |
| after `8443c40c5` | — | `braced_gdscript/fixture_project/.godot/` untracked and ignored: `c19a9a73e` committed the editor cache by accident, and every export changed it |

Measured in a container with no GPU (headless Chromium, swiftshader): a scratch template that skips the
<48-textures fallback was used to run Forward+ there. The first real-GPU run came the same evening: a user's game
(sewer-shift, RTX 4080), whose GPU-process trace led to the asynchronous render pipelines (§2.4); `local_ci.sh` with
`WEBGPU_REAL_GPU=1` covers the Forward+ matrix and `--parity`.

#### What landed 2026-10-18, in order (all on `webgpu-4.8`, all local)

| commit | item | what it did |
|---|---|---|
| `be304f5cdc` | §4.30 | Web audio: Sample playback brought to parity with `AudioServer` (surround, loop modes, ramps/fades, bus rules, `set_bus_layout()` use-after-free, 3D high shelf, positions without a worklet, shared buffers, integer handles; stream-path precision, mono mic, capture wrap); `webgpu_tests/web_audio` tier |
| `bcb8905fa7` | §4.30, §2.32 | Self-checking audio suite as the smoketest's `audio_parity` scene; WAV/Ogg/MP3 setters emit `changed` (re-render of stale samples); "cannot be sampled" warning only when Sample is explicit; **upstream** `AudioServer::finish()` leak; warnings for Sample playback's gaps at export and runtime |
| `16d2e2bf98` | §4.31 | Editor: one drag-and-drop behaviour for arrays, dictionaries, property arrays, the Autoload/Localization lists, bus effects and the Animation Library; `tests/editor_drop` real-drag test |
| `aa40d03317` | §4.32 | `install_accesskit.py` skips the download when the pinned version is installed |

#### What landed 2026-10-17, in order (all on `webgpu-4.8`, all local)

| commit | item | what it did |
|---|---|---|
| `c7e60e8d11`, `b07b195649` | §2.9 | Android profiling tools and the first on-device (Mali-G615) results |
| `db0d854a03` | §2.5 / §2.30 | Web audio profiler (`tests/web_audio_profiling.mjs`); §2.5 closed |
| `d862f8f0ed` | §4.23 | Export-time bake batched and parallel, WGSL cache, separate shader pack, cache prunes; `_wgsl_unsupported_reason()` extended: **this is the commit a stale editor predated**, see §4.27 |
| `365d0a3b01` | §4.24 | Loading screen: per-stage text and visibility from the export preset, flex layout |
| `3be3b34f99` | §4.25 | Per-variant generated sources under `gen/<variant>/`: cross-variant invalidation 30 objects → 0 |
| `58c5c6af6a` | §4.26 | ccache on by default; `--no-ccache` keeps the compiler path and sets `CCACHE_DISABLE=1`, so toggling costs no rebuild |
| `fae7d95feb` | §4.27 | Bake messages name the shader and stage; readback note → `print_verbose`; `build-linux.sh` installs the editor through a temp file + `rename()` |
| `719758b96f` | §4.28 | Pointer lock promise rejection handled (no more unhandled `WrongDocumentError`) |
| `d937802c50` | §4.28 | `WebLogger`: engine warnings go to `console.warn`, errors stay on stderr |
| `f59c88668d` | §4.29, §2.31 | Forward+ parity with native Vulkan: driver, three IR passes, shared-renderer shader fixes, the `POINT_COORD` upstream bug, FSR2 patch 0004, `--parity` tier; `local_ci.sh --dev-mode` 29/0/2 |

#### What landed 2026-10-16, in order (all on `webgpu-4.8`, all local)

| commit | item | what it did |
|---|---|---|
| `f44c233f2b` | §2.30 | SPIR-V pass `hoist_constant_local_arrays`: SSIL's GPU pass 0.6 → <0.05 ms; `perf_guard/gpu_time.mjs` |
| `31d796b8dc` | docs | History rewrite note: the unpushed range no longer carries `export_heavy` blobs |
| `a79c6f242f` | §2.30 | Read-write storage textures bound as `read_write` per format: heavy scene GPU 2.63 → ~1.6 ms |
| `3c1bdbeeb9` | docs | cameraSim retest (GPU 0.65 → 0.58, pixel-identical) and the 16-scene per-pass sweep |
| `eb1a92ce84` | §2.30 | Web Audio: skip unchanged `AudioParam` writes (platformer audio 0.148 → 0.029 ms/frame) |
| `ef5eb79b64` | docs | `-O2`/thin LTO measured on CPU time: no gain; native main thread 0.66 vs web wasm ~1.25 ms |
| `a87c84d4a5` | §2.30 | **Upstream Godot bug**: shadow atlas never stored the light version when a reallocation found no slot → every positional shadow redrawn every frame; heavy CPU −37% |
| `efcbbd4a7c` | §2.30 | `API_TRAIT_UNIFORM_SET_PREPARE_FOR_USE` (no-op prepares skipped on WebGPU); 4-entry rebind-cache front |
| `e03ea2e182`, `574594617c` | §2.5 | Function-by-function web vs native comparison; threading investigation, `threading_proto/`, design |
| `55e1e5c450` | §2.5 | **Separate render thread** for `threads=yes` + `thread_model=2`: own pthread, own device, OffscreenCanvas, `Atomics.waitAsync` both ways, `MessageChannel` yield, `RenderingServer::sync_previous_draw()`, worker-WebGPU probe + Safe fallback |
| `16a69c7728` | §2.30 | PR godotengine/godot#123996 (sample audio driver rewrite) cherry-picked; the skip-unchanged cache re-applied on it |
| `db437ca832` | §2.5 | Render-thread shutdown made synchronous (`emscripten_proxy_sync`); `requestQuit()` clean |
| `135a0f542e`, `2c3544102e` | docs | Before/after table (7 scenes × 5 variants) in §2.5 and `README.md` with percentage changes |

#### What landed 2026-10-15, in order

| commit | item | what it did |
|---|---|---|
| `dff4c12811` | §2.28 | `command_end_compute_pass()` now ends the active compute encoder: each compute list is its own pass / sync scope. Forward+ matrix 64/64 after |
| `24419e3238`, `9c9cc1a67d`, `37a7b4359b` | §2.6 | Frame stats under load: Forward Mobile benchmarks, a Forward+ run, then a new heavy Forward+ scene (`benchmark/godot/scene_i_forward_plus_heavy`, `forward_plus/export_heavy.sh`): 3549 draws/frame, `ringOverflows: 1`, `rwShadowRefreshes: 40` |
| `4d407aacc4` | §2.11 | **Real bug**: `command_copy_buffer_to_texture` ignored `texture_offset.z` and depth for 3D textures → VoxelGI lighting was missing the directional light. VoxelGI now 7.743 vs Vulkan 7.742; also `run_forward_plus.mjs --save-dir` |
| `78c5d49b46` | tests | `test_font_visual.mjs` retries until the first frame is presented (Firefox raced READY) |
| `a31e2bcff3` | §2.27 | Re-measured: baking now **wins** at 20 Mbit/gzip (12.9 s vs 17.7 s; pck gz 11.2 MB). `SMOKETEST_BAKE=1` for baked exports. Pruning variants judged unsafe without an opt-in |
| `b78bf7bb2f` | §2.29 | New task: make the baked export a real test tier |
| `23246cb663` | §2.4 | Baked stage loop 391 → ~180 ms by removing per-stage whole-text rescans (`_remap_unsupported_wgsl_storage_formats`, unbounded `strstr` in the read/write-split loops) |

### Build and environment state: read before rebuilding

- **The renderer depends on the adapter.** `RendererCompositorRD::initialize()` falls back to Forward
  Mobile below 48 textures per shader stage, and a software adapter (swiftshader, `CI=1`) reports 16.
  So a container run proves the engine boots and loads scenes; it **never** proves Forward+ renders,
  and nothing renderer-dependent can be validated there. Byte counts and call counts from such a run
  are still good; timings and renderer behaviour are not.
- **A scratch project needs `renderer/rendering_method.web="forward_plus"`**, or the export picks
  `opengl3` and no WebGPU code runs at all.
- **The editor and the web template must be built from the same commit.** Baked shader caches are
  keyed to `GODOT_VERSION_HASH`; rebuild one and the whole baked cache goes unreachable. The engine
  says so outright ("This export ships a baked shader cache, but none of it matches what this build
  asks for" (`shader_rd.cpp:756`)) alongside `{baked: 0, translated: N}` and a ~3.5× slower load,
  which otherwise reads as a performance regression in whatever was just changed. Cost of ignoring it,
  measured: a 150.8 MB pck that buys nothing. Rebuild both, or neither, then re-export. Build the **web one last**.
  Incremental cost on this machine: editor ~30 s, template ~47 s.
- **Since 2026-10-17 the web export ships its baked shaders as `index.shaders.pck`** (preset
  `shader_baker/separate_pack`, default on, §4.23). The shell has to preload it (`config.shaderPack`,
  `engine.js`) and the engine mounts `<main pack>.shaders.pck` itself (`ProjectSettings::_setup`), so a
  template built before that change starts the game without its shaders, not a hash mismatch this time,
  the cache directory is simply absent, so it is silent apart from the slow start. The exporter warns when
  the extracted `index.js` lacks `shaderPack`; the fix is the same: rebuild the templates.
- **`~/emsdk` needs no patch on the pinned 6.0.12** (§4.112). `0001` is retired but kept in `misc/emsdk_patches/`, and
  `apply.sh --apply` does nothing there. After an Emscripten bump run `local_ci.sh`: WebRTC's `threads_dlink` variant is the
  only test that boots threads + GDExtension, and GitHub CI does not run it. scons relinks when the toolchain moves
  (`get_toolchain_js_fingerprint()`), so nothing needs deleting by hand.
- **Interleaving editor and web builds in one tree ships a template that dies in `callMain()`** with
  `TypeError: resolved is not a function` (§2.19: diagnosed, not fixed). Workaround:
  `rm -f bin/obj/modules/register_module_types.gen.<platform>.<target>.*.o bin/obj/modules/libmodules.<...>.a`.
  Check with `grep -ac initialize_betsy_module bin/godot.side.web.*.wasm` (want 0).
- **An export made with `--headless` silently skips the shader baker** (15 MB pck instead of 135 MB).
  Use `xvfb-run --rendering-driver vulkan` (lavapipe is enough, no GPU needed).
- **A stale `.godot` in a demo project kills its export** with `ERROR: Parameter "singleton" is null.
  at: is_cmdline_mode (editor_node.cpp:6622)` + `Aborted`, which reads like an engine crash.
  `rm -rf <project>/.godot`.
- `godot-demo-projects` is cloned at `/mnt/109313D2109313D2/godot-editors/godot-demo-projects`; the
  smoketest expects exactly that path, and 11 scenes skip without it.
- Threaded builds need COOP/COEP cross-origin-isolation headers; the `perf_guard` tools and the scratch
  servers send them now, the scene smoketest server does not (it exports nothreads).
- A `threads=yes` export renders on the main thread (Safe model) unless the project sets
  `rendering/driver/threads/thread_model=2`; then `DisplayServerWeb` runs the render thread (§2.5). Chrome's
  `--disable-frame-rate-limit --disable-gpu-vsync` drive such a page's rAF at ~60 Hz, so uncapped fps is
  not a usable metric in that mode: measure per-thread ms at the cap.
- Never run two `scons` invocations in one tree at once, not even a no-op read or a timing probe. They share
  `.sconsign5.dblite`, so an overlap can lose a run's recorded signatures. The worse half (an object compiled
  against another variant's generated header and then "up to date" forever) is fixed since §4.25: each variant
  writes its own copy of the option-dependent generated sources under `gen/<variant>/` (§3 trap 24, §4.22).
  `pgrep -ax scons` first.
- The user's real test project is `~/Downloads/cameraSim_*/testing`, not `webgpu_tests/test_project`.

### Tools

```bash
# Startup / perf profiling (no engine rebuild; works on any existing export)
node cpu_profile.mjs --dir <export-dir>   # per-function CPU up to first frame; needs a debug_symbols=yes template
cd webgpu_tests/startup_phases
node profile_phases.mjs --dir <export-dir> [--browser firefox] [--warm] [--args --benchmark]
                        [--shader-errors] [--eager-pipelines] [--flush-every-mb N] [--no-console]
node features.mjs                       # WebGPU adapter feature matrix, Chrome vs Firefox
node shot.mjs <export-dir> <out.png> <wait-ms> [chromium|firefox]
node trace_block.mjs --dir <export-dir> # Chrome GPU trace around the longest block

# Scene smoketest
cd webgpu_tests/scene_smoketest
GODOT_EDITOR_BIN=../../bin/godot.linuxbsd.editor.x86_64 \
GODOT_TEMPLATE_ZIP=../../bin/godot.web.template_release.wasm32.nothreads.zip \
  node run_scenes.mjs --export-only
node run_scenes.mjs --browser firefox|chrome [--scenes <name> --export]
node capture_errors.mjs exports/<scene> [--browser firefox] [--wait 25000]  # full Dawn errors

# SPIR-V / WGSL investigation
GODOT_DUMP_SPIRV=/tmp/spv ./bin/godot.linuxbsd.editor.x86_64 --path <proj> --quit-after 120
WGSL_DEBUG_DUMP_PREPROCESSED=/tmp/out.spv ./bin/wgsl_convert_cli <file.spv>   # --spec-info, --raw: see CLAUDE.md
WGSL_DEBUG_DUMP=<substring> drivers/webgpu/wgsl_precompile.py   # dumps raw SPIR-V to /tmp/wgsl_debug_dump/
```

`capture_errors.mjs` and `run_scenes.mjs` share three Chrome modes: `WEBGPU_REAL_GPU=1`, `CI=1`
(bundled Chromium on swiftshader: **this is the CI adapter**, use it to reproduce a CI-only failure
locally instead of pushing), or neither (the system's headed Chrome, which is what most recorded
results were measured on). Playwright cannot drive the user's own Firefox build.

---

## 2. Outstanding work: most to least critical

**Added 2026-10-17 (§4.29):** Forward+ now matches native Vulkan on every matrix feature; the sweep's follow-ups are at the end of §2.31 (omni cube shadow cost not re-measured, `POINT_COORD` bug to report upstream). Judge any renderer change with `run_forward_plus.mjs --parity`.

**Added 2026-10-23:** §2.34 opens the ray / path tracing investigation. WebGPU has no hardware ray tracing and none is scheduled, so it is a software (compute-shader BVH) design; the first step was a measurement, `webgpu_tests/raytracing_probe/`: on the 4080 SUPER a WGSL BVH traversal does 1.9–2.3 Grays/s incoherent and 3.7–5.3 Grays/s coherent at 1080p, 3–4× over the gate for full-resolution RT shadows/AO, so Tier A (RT AO through the SSAO texture, then RT shadows) is the next thing to build. The Razr 60 does 19 Mrays/s incoherent (100× less): RT is a desktop feature, off on mobile.

**Added 2026-10-25:** §2.35 evaluates [Ludicon/spirv-cross-wgsl](https://github.com/Ludicon/spirv-cross-wgsl), a SPIRV-Cross fork with a WGSL backend, as a replacement for Tint. Fed our preprocessed SPIR-V it emits all 276 engine variants with the same bindings and override ids as Tint, 275 pass Chrome's compiler (FSR2's luminance pyramid fails a barrier-uniformity check), and it converts about 10× faster. Not yet checked for rendering parity. The swap was started right after (tag `pre-SPIR-V-Cross` marks the tree before it).

**Added 2026-10-25 (evening):** §2.37 (replay each render pass from one JS call) and §2.21 (the four deferred emdawnwebgpu features) are prioritised by the user, after alternatives to emdawnwebgpu (juj's wasm_webgpu, Rust wgpu, Emscripten's removed `USE_WEBGPU`) were evaluated and none was better: the glue is 8–10% of main-thread CPU, and emdawnwebgpu's `webgpu.h` is the API native Dawn shares.

**Added 2026-10-25 (later):** §2.36, requested by the user: the web export should keep the screen awake (Wake Lock), ask for high performance, and lock to the orientation set in the export panel, with a non-PWA orientation option. Today only the PWA manifest carries an orientation and `keep_screen_on` does nothing on the web.

**Added 2026-10-25 (night):** the Tint → SPIRV-Cross swap is done (§2.35 → §4.36), and so is §2.36 (→ §4.37). The swap left seven small items, none of them a regression it caused: §2.38 (move the converter smoke check out of the work board before it retires), §2.39 (the baked fixture's 97 runtime stages), §2.40 (Firefox-only SDFGI gap), §2.41 (SSS on the phone), §2.42 (FSR2's blank depth fallback), §2.43 (swizzled views), §2.44 (an invalid spec-constant probe). §3 traps 55–65 are what the swap cost.

**Added 2026-10-26:** §2.45 (occlusion culling on the web) opened and closed the same day (→ §4.38). The Forward+ matrix grew to 82 arms (§4.39), the README was rewritten and the wiki published (§4.40), and the load-ramp benchmark (end of §2.30) replaced §2.17's fps matrix as the performance source; its four open questions (fill 0.67x, particles 0.31x native, how to quote lit, Firefox spread) are listed there. §3 traps 66–71 are the day's. Work tasks 24–27 (white balance, MetaHuman skin, the strand NaN / DOF hexagon, FSR 2's uniform mismatch on web exports) went out the same day; 26 closed as §4.41, 24 as §4.42, 27 as §4.43, 25 is recorded in §2.33. Tasks 28 (NaN guards for glow, SSR, auto exposure, §4.44) and 29 (white balance units, §4.42) followed from the user's answers; 30 (§4.45) points the editor's update check at this fork's releases. The full matrix is 87 arms; the bake gate's ceiling went 130 → 150 (§2.39).

**Added 2026-10-26 (evening):** tasks 24–30 are all merged, and the 87-arm matrix is 87/87 at parity unbaked and baked on the merged tree (§1). They left two small open items: §2.46 (MetaHuman skin follow-ups: the cloth shader's normal z, pores on the lips, the WebGPU after-capture that hung, the user's look) and §2.47 (the update check's blind spot and the two user questions it waits on). §3 traps 70–73 are tasks 25–27's.

**Pick up here (written 2026-10-16, end of the render-thread day).** Nothing is broken. In rough value order, all non-human:
1. **§2.5 follow-ups**: `perf_guard`/`cpu_steady` cannot see the render thread (attach the CDP profiler to the worker, as the scratch `thrprof.mjs` did); the uncapped-fps artifact; decide whether Separate should become the default for threaded exports (needs more real projects, a long soak, and Safari/mobile which have never run). **§2.30** is mostly done: what is left is the JS marshalling path and command batching, both small or a redesign.
2. **§2.16** remaining test gaps (regression corpus, error-path, async readback tests).
3. **§2.20 / §2.21** (half-float, emdawnwebgpu features): each needs a verification pass and a real GPU; risky, do one at a time.
4. **§2.10 / §2.14** more coverage: more real projects through the live sweep, the dlink export of `cameraSim`, a native-Vulkan side-by-side.
5. **§2.27** variant pruning needs an opt-in design first.
Blocked/human: §2.7, §2.8 (Mac), §2.9 (devices), §2.18, §2.24, §2.25, §2.26.
**Before measuring anything:** `bin/` holds `dev_mode=yes` builds that do not match HEAD. Rebuild editor and template together with `webgpu=yes` (no `dev_mode` for benchmarks),
check `nvidia-smi` and the adapter (nvidia/lovelace, >= 48 textures/stage), launch Chrome only the way the scripts now do (system Chrome, `--enable-unsafe-webgpu --enable-features=Vulkan --use-vulkan --ignore-gpu-blocklist`), and re-export (§3 "Measurement traps").

**Numbers are stable.** A closed item keeps its number, is marked `CLOSED` here and points into §4,
so references from source comments and from this file stay valid. Re-order by moving rows, not by
renumbering.

**Status reconciled 2026-10-15** (2.6, 2.14-2.17, 2.19, 2.22, 2.29 updated after the real-GPU session; the rest as of 2026-10-14). Every row below was checked against the tree
on that date; anything with no dated note is untouched since it was first written.

**Every item at a glance (2026-10-15, end of the real-GPU / CPU-profiling session, after `bc9f4d3768`).** Rows marked ✔ were touched on 2026-10-15; the rest are as of 2026-10-14.

| § | item | status | what is left |
|---|---|---|---|
| 2.1 | bind-group layout mismatch | CLOSED | — |
| 2.2 | non-dlink export abort | CLOSED | — |
| 2.3 | dlink under throttling | CLOSED | — |
| 2.27 | baked containers are 79% of the download | **DONE 2026-10-20**: automatic variant pruning + lazily loaded shader extras: platformer startup shaders 10.7 → 1.84 MB gzipped | a real-GPU Forward+ run; WGSL compression in containers (optional) |
| 2.4 | startup fixed floor | **ROOT-CAUSED 2026-10-20**: GPU process compiling unused compute pipelines and shader modules while the startup waited on frames; both now created on first use (callMain → first frame 6.8 → 2.8 s, swiftshader), deferred compute pipelines prewarmed, background render pipelines compiled asynchronously (real GPU: sync render pipelines after the first frame 1.35 → 0.17 s, no stall when new surfaces come into view) | synchronous `createShaderModule` (0.3-0.7 s after the first frame) and the compute pipelines frame 1 binds (~0.44 s) |
| 2.5 ✔ | threading decision | **IMPLEMENTED 2026-10-16**, open for tooling: separate render thread for `threads=yes` + `thread_model=2` (Chrome + Firefox, dlink too); main thread −57% (platformer) to −97% (heavy) per frame; `requestQuit()` clean | `perf_guard` tools see only the main thread under Separate; uncapped fps unmeasurable there (Chrome rAF ~60 Hz with a worker-owned canvas); Safari/mobile never run |
| 2.6 ✔ | real-GPU profile | DONE 2026-10-15 (baked heavy: `translated 0`, stall 18.5 -> 7.7 s) | `rwShadowRefreshes` 40 -> 4/frame on 2026-10-16: they were a detection bug, not inherent (§2.30) |
| 2.7 | upstream F10 default | OPEN, human | — |
| 2.8 | Safari | BLOCKED | needs a Mac |
| 2.9 | Android / iOS | Android measured 2026-10-17; iOS BLOCKED | §2.9 findings; iOS needs a device |
| 2.10 | storage-format-by-variant audit | OPEN (tables clean) | coverage |
| 2.11 | VoxelGI 1.6× Vulkan | CLOSED (7.743 vs 7.742) | — |
| 2.12 | dead `_depth_alias` | CLOSED | — |
| 2.13 | stale Phase 7 TODOs | CLOSED | — |
| 2.14 ✔ | base-class interface audit | OPEN (audit done; cameraSim swept clean 2026-10-15) | more real projects, dlink export, native side-by-side |
| 2.28 | compute lists share one encoder | FIXED (end hook) | optional per-bind bookkeeping cleanup (the backstop is still needed within a list) |
| 2.29 ✔ | baked export as a test tier | DONE 2026-10-15 (matrix, smoketest, WebRTC legs; deltas re-baselined) | `ambient_light` bimodal on unbaked, not chased |
| 2.30 ✔ | unbottleneck the CPU (new) | OPEN, mostly done: 2026-10-16: SSIL hoist pass, read-write storage textures, upstream shadow-atlas bug (heavy CPU −37%), prepare-for-use trait, Web Audio writes, PR #123996; heavy GPU 3.40 → 1.46 ms, 229 → 292 fps; engine wasm CPU is flat (per-function comparison, `-O2`/LTO no gain) | the JS marshalling path (~0.5 ms/frame ceiling 0.02-0.05 ms), batching a pass's commands into one JS call (driver redesign) |
| 2.31 | Forward+ gaps WebGPU cannot close (new, 2026-10-17) | OPEN, spec-limited: parity 87/87 otherwise (2026-10-26) | re-measure omni cube shadow cost, report the `POINT_COORD` bug upstream, trace the 4x4 depth placeholder message, a lightmap/VoxelGI array test |
| 2.32 | Sample playback's remaining gaps: bus effects, streaming (new, 2026-10-18) | OPEN, deferred by decision. Warned about at export and at runtime | pick an approach (auto-route to Stream, Web Audio effect equivalents, or both); options and trade-offs in §2.32 |
| 2.33 | MetaHuman importer: DNA rig, clothing, hair (new, 2026-10-20) | DONE 2026-10-20. Rig, clothing, groom strands, baked shell, guide simulation; Ava with dynamic hair 1.52 ms/frame uncapped in WebGPU, 0.43 ms GPU | measure on an M1; wrinkle masks (not exported); skin-pore follow-ups in §2.46 |
| 2.35 | SPIRV-Cross WGSL backend instead of Tint (new, 2026-10-25) | **DONE 2026-10-25 → §4.36**: Tint deleted; parity 71/71, Firefox/Android/desktop as fast or faster, cameraSim matches | follow-ups §2.38–2.44 |
| 2.36 | Web export: performance hint, keep screen awake, orientation from the export panel (new, 2026-10-25) | **DONE 2026-10-25 → §4.37**: Wake Lock, `html/orientation`, fullscreen on the first tap, high-performance everywhere | a feature-tag orientation override still beats `html/orientation` |
| 2.37 | Record each render pass in wasm memory, replay in one JS call (new, 2026-10-25) | OPEN: prioritised by the user | ~7% of main-thread CPU on desktop heavy_i, more on phones; measure on the Razr 60 first |
| 2.38 | Converter smoke check and stored references out of the work board (new, 2026-10-25) | DONE 2026-10-28 → §4.75 (the CI half → §2.54) | `webgpu_tests/converter_smoke/run.sh`, in `local_ci.sh --quick` |
| 2.39 | Baked Forward+ fixture still converts ~97 stages at load (new, 2026-10-25) | OPEN: pre-existing, every converter | the bake gate passes only at a raised ceiling (150, was 80); 8 scene-shader groups and a particles stage are never baked |
| 2.40 | SDFGI differs from native in Firefox only (new, 2026-10-25) | OPEN: 0.277 vs tolerance 0.08, Tint and SPIRV-Cross alike | find the Firefox/wgpu pass |
| 2.41 | Subsurface scattering on the Razr 60 is 11.1 from desktop Vulkan (new, 2026-10-25) | OPEN: pre-existing, both converters | phone-only; bisect like 0019 |
| 2.42 | FSR2 accumulate and scene set 1 binding 24 get the blank depth fallback (new, 2026-10-25) | DONE 2026-10-28 → §4.74 | the fallback is never read |
| 2.43 | Audit swizzled texture views: WebGPU drops the swizzle silently (new, 2026-10-25) | DONE 2026-10-28 → §4.73 | `texture_storage.cpp`'s image-format swizzles, any other `texture_create_shared()` with a swizzle |
| 2.44 | `run_spec_ops.sh`'s `op_FConvert_f32` probe is invalid SPIR-V (new, 2026-10-25) | DONE 2026-10-28 → §4.72 | probe dropped |
| 2.45 | Occlusion culling on the web: the raycast module in web templates (new, 2026-10-26) | **DONE 2026-10-26 → §4.38**. On by default, Web export option `rendering/occlusion_culling` | upstream the nothreads culler fix (§3 trap 69) |
| 2.46 | MetaHuman skin follow-ups after the pore fix (new, 2026-10-26) | OPEN: the pore scale itself is fixed (§2.33) | cloth shader reads RG normals' blue as z (§3 trap 72); lips get pores (no region masks exported); the WebGPU after-capture of the skin hung twice; the user's look `look-skin-pores` |
| 2.47 | Editor update check: blind spot and two pending user questions (new, 2026-10-26) | OPEN. The check itself is done (§4.45) | answers to `update-newer-rule` and `update-repo` on the hand-offs page; a build from a branch committed after a release it lacks is not told |
| 2.48 | Survey: post-processing effects Godot lacks (new, 2026-10-28, user request) | SURVEYED (task 41). Waiting on the `pp-*` answers | gap list against Unreal / Unity HDRP / Blender, excluding the camera batch (work tasks 33–38); ranked with effort and web cost, for the user to pick from |
| 2.49 | Web loading screen: progress bar toggle and colours (new, 2026-10-28, user request) | **DONE 2026-10-28 → §4.56** |
| 2.51 | Web export: a Start button and "preload before run" (new, 2026-10-28, user request) | DONE 2026-10-28 → §4.61, §4.63 | export options; the Start button's look customisable (border color/radius, font family/color, cursor, hover/press darkening) |
| 2.52 | Web: `DisplayServer.window_set_size()` never emits `size_changed` (new, 2026-10-28, camera-sim) | DONE 2026-10-28 → §4.62 | canvas resized synchronously in `godot_js_display_desired_size_set()`, so `process_events()` sees no change and the viewport/surface keep the old size |
| 2.53 | Web: fullscreen driven by the embedding page (new, 2026-10-28, camera-sim) | DONE 2026-10-28 → §4.67 | `postMessage` protocol (`godot:fullscreen` / `ready` / `exit-fullscreen`), export options, allowed origins |
| 2.50 | Build scripts: the no-threads, no-dlink web templates first (new, 2026-10-28, user request) | **DONE 2026-10-28 → §4.60** | build and install `template_debug` + `template_release` with `threads=no dlink_enabled=no` right after the editor, before every other template | export options: an on/off toggle for the bar (default on) and, while on, its border, background and fill colours, in the default shells and `$GODOT_LOADING_SCREEN` |
| 2.15 ✔ | `generate_lods()` returns 0 on web | CLOSED 2026-10-15 (GPU readback returns zeros, §2.13; not LOD code) | — |
| 2.16 ✔ | test-suite gaps | OPEN (gap 4 partly via `perf_guard`; gaps 5, 7 closed) | regression corpus, error-path, async readback, frame-time/compile/texture perf guards, Safari |
| 2.17 ✔ | Forward+ benchmark leg / README numbers | DONE 2026-10-15 (capped + corrected uncapped matrices; F+ vs Mobile profiled; heavy scene 176 -> ~220 fps via shadow-variant batching, `firstInstance`, mesh-first order) | superseded 2026-10-26 by the load-ramp benchmark (end of §2.30), which measures WebGL without the display cap |
| 2.18 | texture compression export option | **DONE 2026-10-20**: per-family texture packs, the browser fetches only the one it samples | Safari/iOS and an Android device run |
| 2.19 ✔ | interleaved-build stale object | OPEN (not reproduced on 4.8, 2026-10-15) | wait for a recurrence; capture `--debug=explain` |
| 2.20 | `SUPPORTS_HALF_FLOAT` experiment | OPEN | — |
| 2.21 | deferred emdawnwebgpu features | OPEN: prioritised by the user 2026-10-25 | — |
| 2.22 ✔ | small perf items | DONE 2026-10-15 (INITIAL_MEMORY: 0.1 ms of grows, not a lever; serve-compressed documented) | side-module size is module-level only |
| 2.23 | Box3D remainders | OPEN (`precision=double` builds) | — |
| 2.24 | upstream the driver | OPEN, human | — |
| 2.25 | side project (Node server) | not started | — |
| 2.26 ✔ | braced GDScript (`.gdb`) | DONE 2026-10-18, 1.0 (tag `gdb-1.0`, §4.33) | hand tests in Rider and the editor |

| what happened | items | commits |
|---|---|---|
| **Closed** | §2.1 bind-group layout mismatch (fixed), §2.2 non-dlink abort (gone), §2.3 dlink under throttling (measured, premise refuted), §2.12 dead `_depth_alias` (deleted), §2.13 stale Phase 7 TODOs (all three answered) | `8cdfb073e`, `b62681b3e`, `67d3b53bf`, `9622f9c12`, `fa954729c` |
| **Landed, still open** | §2.27: multiview SPIR-V no longer baked: pck 150.76 → 62.36 MB (−59%) | `9aabb1e73`, `6c5d83a57`, `b0be6b752` |
| **Opened** | §2.27 (from §2.3's measurement), §2.28 (from §2.14's audit), §2.29 (baked tier) | `325b8d297`, `d5206c11c`, `b78bf7bb2` |
| **Closed later the same day** | §2.11 VoxelGI (a real 3D-upload bug), §2.28 (compute pass end), §2.6 frame-stats half | `4d407aacc`, `dff4c1281`, `37a7b4359` |
| **Advanced, still open** | §2.4 (stage loop 391 → ~180 ms), §2.27 (baking now wins; pruning deferred) | `23246cb66`, `a31e2bcff` |
| **Audited, narrowed on evidence** | §2.6 (half measured), §2.10 (tables clean; reframed as coverage), §2.14 (interface audit done, baseline `9973b23ec7`), §2.23 (`precision=double` builds and runs) | `9973b23ec`, `d5206c11c`, `0f0b1025b` |
| **Landed after the snapshot** | §2.29 baked tier: Forward+ matrix leg and scene-smoketest leg (WebRTC leg still open); §2.6 push-constant ring 512 KB → 2 MB (`ringOverflows` 1 → 0); §2.16 gap 5 WGSL determinism closed, plus a cwd-dependent include bug in `wgsl_precompile.py` | `64de4bda4`, `231e6ca1e`, `af3d57ddd`, `597d27e09` |
| **Description updated with new numbers** | §2.4, §2.16 (a seventh gap), §2.22 | `325b8d297`, `67d3b53bf` |

| **2026-10-15: closed** | §2.6 (baked heavy), §2.15 (readback zeros), §2.17 (benchmarks + post-fx fix), §2.22 (INITIAL_MEMORY), §2.29 (baked tier complete) | `065997c38`, `cfb2063c0`, `740e45e42`, `ea640a65d`, `1f3280103` |
| **2026-10-16: §2.5 implemented, §2.30 mostly done** | §2.5 (separate web render thread, before/after table), §2.30 (SSIL, rw storage textures, shadow-atlas bug, audio, PR #123996), §3 trap 21 | `f44c233f2b` … `2c3544102e` (see §1 "What landed 2026-10-16") |
| **2026-10-15: advanced, still open** | §2.14 (first live project), §2.16 (`perf_guard`), §2.19 (not reproduced), §2.5 (data), new §2.30 | `5224fdb1e`, `620638b19`, `ab67f470e`, `272a28566`, `d1683048b`, `bc9f4d376` |
| **2026-10-15: driver/renderer changes** | per-pass encoder split removed; `buffer_flush_range` (instance + canvas buffers); staging uploads coalesced; Forward+ `firstInstance`; shadow lists batched by shadow variant; opaque list mesh-first on WebGPU | see §2.17 and `drivers/webgpu/README.md` |
| **2026-10-15: new tests/tools** | `perf_guard/run_perf_guard.mjs` (+`api_profile.mjs`, `cpu_steady.mjs`), WebRTC baked variant, `BAKE=1 export_heavy.sh`, `run_matrix.sh`, `BENCH_UNCAPPED`, `scene_j_forward_plus_depth`, startup_phases/tests launch system Chrome with the standard flags | — |

Nothing was pushed; every commit above is local on `webgpu-4.8`.

**Where to pick up (written 2026-10-14, end of day).** Nothing is half-done in the tree. In order of
value for effort:

1. **§2.29: remaining legs:** the WebRTC fixture export in `local_ci.sh --bake`, and re-baselining baked-vs-unbaked deltas.
2. **§2.16 gaps 1-4:** regression corpus (needs a decision on which fixed bugs count), error-path tests, async-readback tests, perf-in-CI guards.
3. **§2.6 remainder:** a *baked* heavy Forward+ export (`translated` check) and `rwShadowRefreshes: 40`/frame.
4. **§2.14's live-project sweep** (~1 session).
5. **§2.28 follow-up** (optional, behaviour-neutral): per-bind texture bookkeeping; the backstop stays.

§2.4 is effectively done (tail attributed, no dominant term) and is no longer on this list.

Not worth doing yet: §2.27's variant pruning (unsafe without an opt-in design: see its section),
WGSL compression in containers (the download is already 11 MB gzipped), §2.5 threading (needs a decision
and a real GPU). Human-only: §2.7, §2.8, §2.9, §2.24.

**Known environment traps hit today** (full text in §3): pixel tests need `WEBGPU_REAL_GPU=1` (trap 1);
`local_ci.sh`'s `ensure_playwright` can install a Playwright whose browsers are not installed and make a
whole tier SKIP (trap 3a); a baked re-export needs the editor rebuilt with the template (trap 3a).

| # | item | status | effort (Opus 5, medium) |
|---|---|---|---|
| 2.1 | ~~Bind-group layout mismatch: rare residual~~ | **`CLOSED` 2026-10-14 → §4.19** | — |
| 2.2 | ~~Confirm the non-dlink export abort is gone on 6.0.9~~ | **`CLOSED` 2026-10-14 → §4.5** | — |
| 2.3 | ~~Profile a dlink export under network throttling~~ | **`CLOSED` 2026-10-14 → §4.15** | — |
| 2.27 | Baked containers: multiview SPIR-V dropped (−59%), then unreachable groups pruned and unverified ones deferred to lazily loaded extras (startup shaders −83% gzipped) | `DONE` 2026-10-20 | real-GPU check only |
| 2.4 | Startup's fixed floor: `Servers:Rendering` + first frame | `ROOT-CAUSED` 2026-10-20. Lazy shader modules and compute pipelines in the driver (−59% callMain → first frame), compute prewarm, asynchronous background render pipelines; what is left is main-thread CPU (a third of it V8 lazy compilation) and synchronous shader modules on the GPU process | shader-module creation spread over frames, if the first-frame hitch matters |
| 2.5 | Decide whether threading is worth having | `IMPLEMENTED 2026-10-16` (open: perf tooling for the render thread, Safari/mobile) | done; tooling ~1 session |
| 2.6 ✔ | real-GPU profile | DONE 2026-10-15 (baked heavy: `translated 0`, stall 18.5 -> 7.7 s) | `rwShadowRefreshes` 40 -> 4/frame on 2026-10-16: they were a detection bug, not inherent (§2.30) |
| 2.7 | Offer F10's default change upstream | `OPEN` | **human** |
| 2.8 | Safari has never been run | `BLOCKED` | **human, needs a Mac** |
| 2.9 | Android / iOS browsers | `OPEN`: Android profiled 2026-10-17 (GPU-bound at 1080p), iOS never run | engine-side follow-ups listed in §2.9 |
| 2.10 | Storage-format class: tables audited clean; binding half open | `OPEN`. Audited 2026-10-14 | coverage, not a session |
| 2.11 | ~~VoxelGI measures 1.6× native Vulkan~~: real 3D-upload bug, fixed | **`CLOSED` 2026-10-14** | — |
| 2.12 | ~~Delete dead `_depth_alias`~~; reverse fallback deliberately not added | **`CLOSED` 2026-10-14 → §4.12** | — |
| 2.13 | ~~Stale Phase 7 TODOs: 7.8, 7.15, 7.17~~ | **`CLOSED` 2026-10-14 → §4.2** | — |
| 2.14 ✔ | base-class interface audit | OPEN (audit done; cameraSim swept clean 2026-10-15) | more real projects, dlink export, native side-by-side |
| 2.28 | Compute lists share one encoder: now `command_end_compute_pass` ends the pass | `FIXED` 2026-10-14, Forward+ matrix 64/64; optional per-bind bookkeeping cleanup not done (backstop still needed) | — |
| 2.29 ✔ | baked export as a test tier | DONE 2026-10-15 (matrix, smoketest, WebRTC legs; deltas re-baselined) | `ambient_light` bimodal on unbaked, not chased |
| 2.15 ✔ | `generate_lods()` returns 0 on web | CLOSED 2026-10-15 (GPU readback returns zeros, §2.13; not LOD code) | — |
| 2.16 ✔ | test-suite gaps | OPEN (gap 4 partly via `perf_guard`; gaps 5, 7 closed) | regression corpus, error-path, async readback, frame-time/compile/texture perf guards, Safari |
| 2.17 ✔ | Forward+ benchmark leg / README numbers | DONE 2026-10-15 (capped + corrected uncapped matrices; F+ vs Mobile profiled; heavy scene 176 -> ~220 fps via shadow-variant batching, `firstInstance`, mesh-first order) | superseded 2026-10-26 by the load-ramp benchmark (end of §2.30), which measures WebGL without the display cap |
| 2.18 | Texture compression as an export option: per-family texture packs | `DONE` 2026-10-20 | device runs (Safari/iOS, Android) |
| 2.19 ✔ | interleaved-build stale object | OPEN (not reproduced on 4.8, 2026-10-15) | wait for a recurrence; capture `--debug=explain` |
| 2.20 | `SUPPORTS_HALF_FLOAT` experiment | `OPEN` | 1-2 sessions, needs real GPU |
| 2.21 | Deferred emdawnwebgpu feature adoption (4 items) | `OPEN`: prioritised by the user 2026-10-25 | ~1 session each |
| 2.22 ✔ | small perf items | DONE 2026-10-15 (INITIAL_MEMORY: 0.1 ms of grows, not a lever; serve-compressed documented) | side-module size is module-level only |
| 2.23 | Box3D remainders: `precision=double` checked; gaps deliberate | `OPEN`. Checked 2026-10-14 | open-ended gaps only |
| 2.24 | Upstream contribution of the driver | `OPEN` | **human** |
| 2.25 | Side project: Node dedicated-server backend | not started | weeks, **human-scoped** |
| 2.26 ✔ | Braced GDScript (`.gdb`) + editor plugins | DONE 2026-10-18: 1.0, merged into `webgpu-4.8` (tag `gdb-1.0`); §4.33 | hand tests in Rider and the editor |
| 2.31 | Forward+ gaps WebGPU cannot close (new, 2026-10-17) | OPEN, spec-limited: parity 87/87 otherwise (2026-10-26) | re-measure omni cube shadow cost, report the `POINT_COORD` bug upstream, trace the 4x4 depth placeholder message, a lightmap/VoxelGI array test |
| 2.32 | Sample playback's remaining gaps: bus effects, streaming (new, 2026-10-18) | OPEN, deferred by decision. Warned about at export and at runtime | pick an approach (auto-route to Stream, Web Audio effect equivalents, or both); options and trade-offs in §2.32 |
| 2.33 | MetaHuman importer: DNA rig, clothing, hair (new, 2026-10-20) | DONE 2026-10-20. Rig, clothing, groom strands, baked shell, guide simulation; Ava with dynamic hair 1.52 ms/frame uncapped in WebGPU, 0.43 ms GPU | measure on an M1; wrinkle masks (not exported); skin-pore follow-ups in §2.46 |
| 2.35 | ~~SPIRV-Cross's WGSL backend instead of Tint~~: swapped, Tint deleted | **`DONE` 2026-10-25 → §4.36** | — |
| 2.36 | ~~Web export: performance hint, keep screen awake, orientation~~ | **`DONE` 2026-10-25 → §4.37** | — |
| 2.37 | Record each render pass in wasm memory, replay in one JS call | `OPEN`: prioritised by the user 2026-10-25 | ~2–4 sessions |
| 2.38 | Converter smoke check and stored references out of the work board | `DONE` → §4.75 | — |
| 2.39 | Baked Forward+ fixture converts ~97 stages at load (bake gate) | `OPEN`: pre-existing | ~1 session, needs the GPU |
| 2.40 | SDFGI differs from native in Firefox only (0.277) | `OPEN` | ~1 session, needs the GPU and Firefox |
| 2.41 | Subsurface scattering on the Razr 60, 11.1 from desktop Vulkan | `OPEN`: pre-existing | ~1 session, needs the phone |
| 2.42 | FSR2 accumulate / scene set 1 binding 24: blank depth fallback | `DONE` → §4.74 | — |
| 2.43 | Audit swizzled texture views (dropped silently on WebGPU) | `DONE` → §4.73 | — |
| 2.44 | `op_FConvert_f32` spec-constant probe is invalid SPIR-V | `DONE` → §4.72 | — |
| 2.45 | ~~Occlusion culling on the web: raycast module in web templates~~ | **`DONE` 2026-10-26 → §4.38** | — |
| 2.46 | MetaHuman skin follow-ups: cloth normal z, lip pores, WebGPU after-capture, user look | `OPEN` | ~0.5 session for the cloth fix; lip masks need source data; capture needs the GPU |
| 2.47 | Editor update check: blind spot, two pending user questions | `OPEN`. Waits on the user | <0.5 session once answered |
| 2.48 | Survey: post-processing effects Godot lacks | `SURVEYED`: `pp-*` answers pending | ~0.5 session for the survey; each effect is its own task afterwards |
| 2.49 | ~~Web loading screen: progress bar toggle + colours~~ | **`DONE` 2026-10-28 → §4.56** | — |
| 2.50 | ~~Build scripts: no-threads non-dlink web templates first~~ | **`DONE` 2026-10-28 → §4.60** | — |
| 2.51 | Web export: Start button + preload before run, customisable button | `DONE` → §4.61, §4.63 | — |
| 2.52 | Web: `window_set_size()` never emits `size_changed` | `DONE` → §4.62 | — |
| 2.53 | Web: fullscreen driven by the embedding page | `DONE` → §4.67 | — |
| 2.54 | First GitHub run after the converter swap | `OPEN`: needs the user's push | ~15 min watching one CI run |
| 2.68 | Editor update installs its matching templates (guard, template download and in-app updater done; macOS/Windows install unrun) | `IN PROGRESS` | a run on each of macOS and Windows |

### 2.1 Bind-group layout mismatch: rare residual `CLOSED 2026-10-14`

**Fixed.** A cache keyed on a pointer it did not own: `WGUniformSet::rebind_cache` is keyed on the
*target* shader's `WGPUBindGroupLayout`, and `shader_free()` releases those layouts, so a recycled
address made the cache return a bind group built for a dead layout. The Forward+ matrix is now
**64/64**. Details and evidence in §4.19.

### 2.2 Confirm the non-dlink export abort is gone on Emscripten 6.0.9 `CLOSED 2026-10-14`

**It is gone.** Verified on 6.0.9, both by loading the configuration and by reading the vendored
port. The result and its evidence are recorded in §4.5; nothing is left to do.

### 2.3 Profile a dlink export under network throttling `CLOSED 2026-10-14`

**Measured, and the premise was wrong.** The non-streaming compile of the side module costs **~50 ms**,
not seconds, so next to nothing is lost by it not streaming. dlink's real cost is bytes (+4% of a
realistic payload) and engine CPU (+12%). The preload mitigation is **refuted**: the connection is
never idle, so overlapping cannot speed up a bandwidth-bound load. The lever that does matter is
transport compression, worth 3.5×. Figures, and the far larger thing they turned up (§2.27), are in
§4.15.

### 2.27 Baked shader containers are 79% of the download `DONE 2026-10-20`: automatic variant pruning and lazily loaded shader extras *(found closing §2.3)*

**Landed 2026-10-20: the pruning, made safe by deferring instead of dropping.** The objection below ("a pruned
variant that gets requested ... is a hard failure") turned out to be wrong for whole *groups*: a group's cache
file that is simply absent is an ordinary cache miss, and `ShaderRD::_load_from_cache()` falls back to compiling
the group from GLSL, as an unbaked export would. (It is only a container *present but stripped* that cannot be
used.) So pruning works at group granularity, and it now does, in three tiers:

1. **Groups the target can never select are not baked.** `ShaderRD::set_group_bake_requirements()` tags each
   lazily enabled group with what it needs (`ShaderRD::GroupBakeRequirement`); the baker evaluates the bits
   against the target's capability answers and the project. Dropped for WebGPU: Forward Mobile's FP16 groups
   (`use_fp16` is exactly `SUPPORTS_HALF_FLOAT`), the GI VRS group, three of the four fog groups (image atomics /
   Vulkan memory model), and every multiview group unless `xr/shaders/enabled`.
2. **Groups the export cannot verify go to the shader extras.** Forward+'s advanced group (motion vectors,
   separate specular, lightmaps, VoxelGI and SDF depth passes: ~70% of each material's bytes) is enabled only
   when a frame needs TAA, FSR 2, a LightmapGI, VoxelGI, SDFGI, subsurface scattering or a compositor effect
   needing motion vectors or separate specular. `_compute_unmet_group_requirements()` checks the project
   settings and scans every scene, resource, shader and script in the project for those features (property and
   API names as bytes, which also works on binary and compressed resources, since property names live in their
   string table). If nothing mentions any of them, the group is baked into `<name>.shaders_extra.bin` instead
   of the startup pack.
3. **The shell fetches the extras at low priority as the engine starts** (`Engine.loadShaderExtras()`), after
   every startup download has finished, and writes them to `/godot_shader_cache_extras.bin`; `ShaderRD` indexes
   that file on its next cache miss (`_open_from_extras()`). The extras are deliberately **not** mounted as a pack:
   `PackedData` has no lock, and the render thread may be opening shader cache files at the time.

Export option `shader_baker/variant_pruning` (`Disabled` / `Automatic`, default Automatic). Without a separate
shader pack (or with an encrypted pack) there is nowhere to put extras, and tier 2 drops the group instead. A
group the game needs before the extras arrive compiles from source (verbose log says so); one needed after they
arrived but missing from them (a wrong scan, e.g. a feature enabled from GDExtension code) warns once at runtime
with the fix. The decision is part of the customisation hash, and `file_cache` re-shipping respects it.

Measured on `3d/platformer` (Forward+, nothing advanced), same editor and template:

| | startup shader pack | gzipped | extras (fetched after start) | gzipped |
|---|---|---|---|---|
| `variant_pruning` Disabled | 68.9 MB | 10.7 MB | — | — |
| Automatic | **14.5 MB** | **1.84 MB** | 51.4 MB | 8.7 MB |

So the gzipped download before the first frame drops by ~8.9 MB (−83% of the shaders); ~3 MB of unreachable
groups are no longer shipped at all. Verified in headless Chromium (swiftshader) with a scratch template that
skips the <48-textures Forward Mobile fallback, and a probe that enables TAA through a spelling the scan cannot
see: TAA turned on after startup → the extras were indexed on the first miss and `translated` stayed at 1 (an
unrelated octmap shader, below); TAA turned on in an autoload's `_ready()`, i.e. needed by the first frame →
the extras still arrived mid-startup (the engine yields between startup steps) and nothing compiled. Before the
fetch was moved from "after the first frame" to "as the engine starts", that last case compiled 482 stages,
because the first frame never finished to start the fetch.

**Not yet done:** a real-GPU Forward+ run (swiftshader cannot run Forward+ properly, see CLAUDE.md), and the
Forward+ matrix with pruning on (its fixture builds materials in GDScript, so the scan keeps the advanced group
for any feature it toggles by name). **Found on the way, and fixed the same day:** `OctmapFilterRasterShaderRD`, `OctmapDownsamplerRasterShaderRD`,
`OctmapRoughnessRasterShaderRD` and `FsrUpscaleShaderRD` were never in the baked cache, so every export compiled them
at startup (`translated: 1`, four cache misses). Two causes, both "the editor's device decides what exists":
`FSR::FSR()` picked variant 0's define text from `SUPPORTS_HALF_FLOAT` at construction, so the Vulkan editor baked a
group the WebGPU runtime never asks for -- it now registers a general-defines refresh callback
(`FSR::_refresh_variant_defines()`), the same mechanism as the clustered SDF variant; and `CopyEffects` creates the
raster octmap shaders only when the device has fewer than six storage images per stage, which an editor never has
and a WebGPU adapter may (swiftshader, some phones), so they never existed to be baked -- its refresh callback
(`CopyEffects::_create_raster_octmap_versions_for_bake()`) now creates bake-only versions when a target override is
active. Platformer, forced Forward+: all four in `index.shaders.pck`, `translated: 0`, **zero** shader cache misses
during startup.

*(First cut landed 2026-10-14: the numbers below are the original measurement; the pck is now
62.36 MB. See "Landed" at the end.)*

A baked export of `godot-demo-projects/3d/platformer` shipped an `index.pck` of **150.8 MB** (38.2 MB
gzipped); the same project exported without the baker is **1.09 MB**. So ~149.7 MB of it is baked
shader containers, and the run then consumes **9.0 MB** of WGSL out of them (`wgslBytes`, with
`baked: 599, translated: 0`). Roughly 16× more is shipped than any one run reads.

It is the single largest term in a real load, and it is big enough to invert the baker's own trade.
Same project, same build, 20 Mbit/s with gzip, to first presented frame:

| export | pck | payload | load | stall | first frame |
|---|---|---|---|---|---|
| **not** baked (`--headless`) | 1.09 MB | 11.9 MB | 6.2 s | 11.1 s | **17.5 s** |
| baked | 150.8 MB | 49.8 MB | 23.5 s | 2.3 s | **25.7 s** |

Baking does exactly what it claims to the CPU (the stall drops 11.1 s → 2.3 s, and
`containerCreateMs` 6615 → 442 ms) and still loses by 8 s, because it buys that with 37 MB of extra
download. Above ~100 Mbit it wins; on a typical link it does not. Note this cuts the other way for a
project whose shader set is small relative to its assets: the user's own project bakes to a 57.1 MB
pck (§4.15) and cold-loads in ~1.0 s, so the ratio, not the absolute size, is what decides.

Two directions, in order of expected value:

1. **Ship fewer variants.** Each container appears to carry WGSL for every variant of its shader
   while a run reaches one or two. The export already knows a lot about what the project can reach
   (SDFGI/VoxelGI/SSIL/volumetric fog on or off, MSAA, renderer), so pruning by project settings is
   the obvious first cut. This is the same class as §4.15's landed fix (stop shipping what will not
   be used) one level further in.
2. **Compress the containers in the pck.** WGSL is text and gzips ~4× (150.8 → 38.2 MB), but that
   only helps a host that is not already compressing the whole pck. Measure against 1 before doing it.

**Where it goes: measured 2026-10-14**, by reading the pck's directory (`GDPC` v4; the layout is in
`core/io/file_access_pack.cpp:290`) and scanning every container:

| | |
|---|---|
| `.godot/shader_cache/` | **149.67 MB** of the 150.7 MB of entries, in 216 containers |
| of which `SceneForwardClusteredShaderRD` | **145.77 MB**: 4 version hashes (one per material using it) × 33 variants, 1.1 MB each, worst 4.5 MB |
| containers still carrying SPIR-V | 74, holding **90.3 MB**; only 5 of those also carry WGSL |
| printable bytes (≈ WGSL text) | 76.3 MB |

So the biggest single component is **SPIR-V for variants whose WGSL was never baked**, and why they
were not baked is now known exactly. A verbose export logs 846 skipped stages:

| reason `_wgsl_unsupported_reason()` gave | count |
|---|---|
| `gl_ViewIndex` (multiview), which WGSL does not have | **836** |
| 16-bit integers | 6 |
| image atomics (`OpImageTexelPointer`) | 4 |

**They are multiview variants, and WebGPU has no multiview at all** (by design: `features.mjs`
`UNCOVERED`, CLAUDE.md). The runtime never requests them, and if it ever did the SPIR-V would be no
use either: Tint aborts on exactly these constructs, which is why
`wgsl_bake_subprocess.cpp:_wgsl_unsupported_reason()` screens them out before forking a child rather
than letting Tint abort inside it. `_set_code_from_spirv()` keeps the bytes anyway, because its
`spirv_needed` rule reads an empty `wgsl_code[i]` as "the runtime must run Tint on these bytes" and
cannot tell that case apart from "nothing could ever convert this". Teaching it the difference drops
~90 MB of the 150 MB for this project, generalises to every project (it is the engine's own clustered
shader, multiplied by material count), and removes a loaded gun: the only path that would ever read
that SPIR-V is a runtime Tint call which aborts the wasm process.

**Landed 2026-10-14: the SPIR-V half.** `bake_wgsl_via_subprocess()` now reports *why* its WGSL came
back empty, and `_set_code_from_spirv()`'s `spirv_needed` rule distinguishes the two cases: a
conversion that was tried and failed still ships its SPIR-V (the runtime can try Tint itself), while
a stage `_wgsl_unsupported_reason()` screened out does not, because nothing downstream can convert it.

| `index.pck`, same project and build | | |
|---|---|---|
| `WEBGPU_BAKE_KEEP_SPIRV=1`: nothing dropped | 157.76 MB | the A/B baseline §2.6 asks for |
| the old rule: drop only where every stage baked | 150.76 MB | −7.0 MB |
| **the new rule**: also drop what nothing can convert | **62.36 MB** | **−95.4 MB (−60.5%)** |

| | before | after |
|---|---|---|
| `.godot/shader_cache` | 149.67 MB | 61.27 MB |
| containers carrying SPIR-V | 74 (90.3 MB) | **0** |
| containers carrying WGSL | 147 | 147 |

The escape hatch still works, which matters because it is the only way back without a rebuild:
`WEBGPU_BAKE_KEEP_SPIRV=1` restores all 157.76 MB.

Verified not to have dropped anything in use, which for an export-time change is the whole question:
a real-GPU Forward+ run of the new export reports `baked: 599, precompiled: 1, translated: 0` with
`wgslBytes` 8996919 and `spirvBytes` 111816: **byte-identical** to the same run before the change,
so the engine consumed exactly the same shader bytes. Comparing the two pcks container by container,
every WGSL blob in the new one existed in the old one and none was altered or added; the only
difference is 88.4 MB of absent SPIR-V. The runtime path for the combination that is now reachable
(no WGSL, no SPIR-V) already reported a clean error rather than calling Tint with a null pointer; its
message now names the multiview case first, since that is what reaching it will usually mean.

**Render-side re-baseline (taken 2026-10-14, and it is clean.** The Forward+ matrix run against a
**baked** export (the first time any tier has ever loaded one) §2.16 gap 7) is **64/64 PASS** on the
real GPU, with the editor and template rebuilt from the same commit so the cache actually matched
(`baked: 423, precompiled: 1, translated: 33`). Comparing its 64 per-feature deltas against the
unbaked run's, three ways over the same 64 features:

| comparison | median | max | over 5% |
|---|---|---|---|
| unbaked before → unbaked after (the driver changes alone) | 0.00% | 2.1% | 0 |
| unbaked after → baked after (baking alone) | 0.00% | 2.0% | 0 |
| unbaked before → baked after (both together) | 0.00% | 2.3% | 0 |

The only features that move at all (`fsr2`, `taa`, `gpu_particles`, `particle_attractor`) are
exactly the temporally accumulating ones the fixture gives extra settle frames and which vary run to
run regardless. Baked WGSL and runtime-translated WGSL render the same thing, and §2.12's deletion
and §2.13's warning changed nothing on a real GPU either (the unbaked run at HEAD is also 64/64).

`translated: 33` is not a baking gap: this fixture builds its materials procedurally in GDScript, so
those shaders do not exist at export time and cannot be baked. Worth remembering when reading
`translated` on any fixture that generates materials at runtime.

**Re-measured 2026-10-14: the trade has flipped.** Same project (`3d/platformer`), real GPU, 20 Mbit/s
(`--throttle cable`) with gzip, cold, current build, to first presented frame:

| export | pck | pck gzipped | load | stall | first frame |
|---|---|---|---|---|---|
| not baked (`--headless`) | 1.09 MB | 0.91 MB | 6.7 s | 10.9 s | 17.7 s |
| **baked** (`SMOKETEST_BAKE=1`, new rule) | 65.4 MB | **11.2 MB** (was 38.2) | 10.8 s | 2.1 s | **12.9 s** |

Baking used to lose by 8 s here (25.7 vs 17.5); it now **wins by 4.8 s**, and the gzipped download is
3.4× smaller. The SPIR-V drop alone moved this; the pruning below is now an optimisation of a winning
configuration, not a rescue of a losing one. (`run_scenes.mjs` gained `SMOKETEST_BAKE=1`, which exports
under `xvfb-run` without `--headless` so the baker runs: the first step of §2.16 gap 7.)

**Why variant pruning is *not* a safe quick win, found while scoping it.** Runtime only creates the
shader groups it has enabled (`SHADER_GROUP_BASE`, `_ADVANCED`, `_MULTIVIEW`, `_ADVANCED_MULTIVIEW`);
`enable_advanced_shader_group()` flips on when something needs separate specular, lightmaps, motion
vectors (TAA/FSR2), VoxelGI depth, etc.: possibly from a script at runtime, which an export cannot
see. A pruned variant that gets requested has **no WGSL and, after the SPIR-V drop above, no SPIR-V
either**, so it is a hard "cannot create shader" failure, not a slow path. Pruning therefore needs an
explicit per-project opt-out/opt-in (e.g. an export option listing groups to keep) or a SPIR-V
fallback for pruned groups, which gives back much of the saving. Not done; decide with a real
measurement of what ADVANCED costs per project first.

**Still open, and what to do next:**

1. **Ship fewer *reachable* variants**: prune by project settings. 33 variants per material is the
   remaining structural cost: 4 materials in a demo project is 132 containers.
2. **Compress the WGSL inside the container.** `code_compression_flags` is hardcoded to 0
   (`rendering_shader_container_webgpu.cpp:149`) while the base class already has `compress_code()` /
   `code_decompressed_size` plumbed. WGSL is text; the remaining 61 MB is 56 MB of it. Worth ~4× on
   its own, but only where the host is not already compressing the pck, and it would cost the
   zero-copy footer read (`wgsl_view` is a window into the container's own bytes, deliberately), so
   it trades load CPU for bytes. Measure against 1 first.

### 2.4 Startup's fixed floor: `Servers:Rendering` and the first frame `OPEN` *(old Task 14, subtask 2)*

**Root-caused 2026-10-20: the stall was the GPU process compiling things nobody used, serialised with the main
thread.** The tools below only ever looked at the page's main thread and at how long each WebGPU *call* took on it;
the work behind those calls happens on the GPU process, and nothing looked there. A Chrome trace with Dawn's
categories (`gpu.dawn`, `disabled-by-default-gpu.dawn`) over the platformer's startup (headless Chromium on
swiftshader, with a scratch template that skips the <48-textures Forward Mobile fallback so Forward+ runs)
shows, between `godot-before-callmain` and the first frame:

| where | what | ms |
|---|---|---|
| GPU process main thread (`CrGpuMain`) | `CreateComputePipeline` x89: every effect's compute pipelines, built at renderer init | **~5,900** |
| | `CreateShaderModule` x220-494: every baked variant of every loaded shader | 600-2,100 |
| page main thread | engine wasm, of which `wasm.CompileLazy` (V8 compiling 17,000 functions on first call) | 3,700 total, 1,140 lazy compile |
| page main thread | **idle**, between startup steps | **~4,900** |

The idle time is the link. The startup runs one step per `requestAnimationFrame` (`web_main.cpp`), and Chrome runs
Dawn on the same GPU-process thread that produces the page's frames, so after `setup2` has queued its pipelines
and modules, no frame -- and so no next startup step -- comes until that thread has compiled all of them. The two
processes took turns instead of overlapping. And the first frame needed **none** of the 89 compute pipelines and
~23 of the ~500 modules: they belong to effects and variants the scene never uses. (This is also what the
September "single blocking `writeTexture`" was: the call where the main thread's wire buffer filled up while the
GPU process was still compiling; it no longer shows since the glyph-atlas uploads were coalesced.)

**Fixed in the driver, no engine changes:** `compute_pipeline_create()` records the request and compiles on the
first `command_bind_compute_pipeline()` (`_ensure_compute_pipeline()`), and `shader_create_from_container()` keeps
each stage's final WGSL and creates the module when a pipeline first needs it (`_get_stage_module()`). Same
export, same commit, `callMain` to first frame:

| | runs (ms) | GPU process before the first frame |
|---|---|---|
| before | 6,787 / 6,734 / 6,872 | 89-91 compute pipelines (~5.9 s), 220 modules |
| lazy compute pipelines | 3,265 / 3,086 / 3,055 | 494 modules (~1.8 s) |
| + lazy shader modules | **2,775 / 2,857** | 22-24 modules (~0.4 s) |

Afterwards the startup steps run back to back (no idle gaps) and the GPU process works in parallel (~0.9 s busy).
What is left is main-thread CPU: `setup2` 1.6 s, `start` 0.65 s, first frame 0.37 s on this (slow, 4-core,
software-GPU) machine, about a third of it V8's lazy compilation. Absolute numbers on a real GPU will be smaller --
swiftshader compiles pipelines on the CPU -- but the structure is not specific to it: pipelines and modules are
compiled on `CrGpuMain` on every platform Chrome runs Dawn on.

The cost moves rather than vanishing for what *is* used: an effect's compute pipelines would compile on its first
dispatch (a hitch when, say, SDFGI is first turned on), and a shader variant's module on its first pipeline.

**Prewarm, landed the same day.** From ~120 frames after startup, `_prewarm_compute_pipelines()` (called from
`begin_segment()`) compiles the deferred compute pipelines in the background through
`createComputePipelineAsync()`, which Chrome compiles off `CrGpuMain`: one started per frame, at most two in flight,
in creation order. A pipeline bound before its result arrives compiles synchronously as before and the late result
is released; one whose specialisation re-runs Tint (the legacy path) is left to first use. Progress is published as
`window.godotWebGPUPipelineStats` (`deferred`, `compiledOnFirstUse`, `prewarmStarted`, `prewarmDone`). On the
platformer (forced Forward+, swiftshader): 184 deferred, 5 compiled on first use (the effects of the first
seconds), 150 compiled in the background within 60 s. Scene smoketest unchanged (22/23, same audio check). If the
render thread never returns to its event loop (separate render thread), the callbacks never fire and everything
falls back to compile-on-first-use, which is the behaviour without prewarm.

**Render pipelines compiled asynchronously, 2026-10-20.** A user trace of a game stuttering when a decal came into
view, then `gpu_process_trace.mjs --after 20000` on the same game (sewer-shift, Forward+, RTX 4080), showed the rest
of the stall: every render pipeline went through `createRenderPipeline()`, compiled on `CrGpuMain` at ~0.5 s per
Forward+ variant, because `API_TRAIT_REQUIRES_SYNCHRONOUS_PIPELINE_COMPILATION` makes `PipelineHashMapRD` run each
"background" compile inline -- 28 of them, 4.4 s, in bursts after the first frame and whenever a new surface was
seen, while Chrome's async path (149 pipelines, 2.9 s, all on `ThreadPoolForegroundWorker`) stalled nothing. Now
`PipelineHashMapRD::compile_pipeline()` -- ahead-of-time compiles (a material's ubershader while its scene loads) and
the specialisations the renderer draws with the ubershader until they are ready -- wraps the creation in
`RD::set_pipeline_creation_async()`, the driver creates through `createRenderPipelineAsync()`, and the pipeline waits
in the queue until `RD::render_pipeline_is_ready()`. A `get_pipeline()` that waits (the ubershader at draw time) or a
pipeline pending 300 frames (a render thread that never runs its event loop) compiles synchronously as before and the
late result is dropped. The external `wait_for_pipeline()` after mesh loading deliberately leaves pending ones alone:
on web that load is not backgrounded, and forcing them would compile every specialisation twice. Base defaults
(never async, always ready) leave Vulkan/Metal/D3D12 untouched. Strip pipelines (a second Uint16 variant) stay
synchronous.

| sewer-shift, idle RTX 4080, 2 runs | `CrGpuMain` before the first frame | sync render pipelines after it |
|---|---|---|
| before | 800-820 ms | 23, 1.34-1.36 s |
| async specialisations only | 800-835 ms | 20, 1.20-1.23 s (the ubershaders, now in a burst after frame 1) |
| + async ahead-of-time compiles | **550 ms** | **11, 0.17 s** |

Looking around the level (scripted pointer-lock turns, 3 runs each): before, one run froze 521 ms on 4 synchronous
Forward+ pipelines; after, no pipeline was created synchronously in any run. Left on `CrGpuMain`: `createShaderModule`
(0.26-0.73 s after the first frame, synchronous in WebGPU, parsed by Chrome on that thread) and the 26 compute
pipelines frame 1 binds (SSAO/SSIL/SSR/fog/cluster store, ~0.44 s). Starting all compute pipelines asynchronously at
creation was considered and not done: sewer-shift creates 169, whose modules alone (~370 ms, synchronous) would land in
the load, and their compiles would compete with the ubershaders frame 1 needs.

On the Razr 60 (Mali-G615, Chrome 155, Forward+; same two exports, 2 runs each, raw CDP over `adb forward`) the
freeze when the scene first draws went **18.0 / 17.0 s → 6.8 / 7.1 s**, synchronous render pipelines 33 → 18; `Player
Loaded` unchanged (~9.5 s). What is left there is the same set as on the desktop -- 27 compute pipelines frame 1
binds, ~12 ubershaders requested at draw time, ~72 modules -- each far slower on that GPU. The phone fetched only
`textures_etc2_astc.pck` (§2.18 on a real mobile device for the first time), ran 998 baked / 0 translated, rendered
correctly and logged no errors. Once running the game is GPU-bound there at ~9 fps (full resolution, SSAO/SSIL/SSR/fog):
§2.9's `.web_android` scaling overrides apply.

**Found the same evening, then fixed: `webrtc_parity` in Chrome logged `ERROR: WebGPU: device was lost`** (20 of 706
assertions, every Chrome fixture's "no engine error" check; the WebRTC behaviour itself passed, Firefox all of it). A
bisect pointed at `c19a9a73e` (5d3e4c672 and 98b210017 good in 7/7 runs, c19a9a73e bad 2/2; undoing only its lazy compute
pipelines made it pass), but that commit only moved the failure into the test's window. Locally `run_loopback.mjs`
launched Chrome with no `headless` option, so Playwright ran it headless: the swiftshader fallback adapter (16 textures,
hence the Mobile renderer in every fixture), and a GPU process that cannot back a WebGPU canvas -- at the first present
it logs `Could not find SharedImageBackingFactory ... WebgpuSwapChainTexture ... RGBA_8888` and the device is lost
(reason `destroyed`, or `unknown` with "A valid external Instance reference no longer exists"). Before `c19a9a73e` the
~26 compute pipelines compiled on swiftshader at init pushed the first present past the fixture's `END`, so the test
finished first; the eager-compute variant still lost the device, at 8.8 s instead of 5.0 s. Fixed with `headless: isCI`
(the comment already said "headed"): all four Chrome variants 353/353 on the current tree. The `CI=1` path (headless,
ANGLE on Vulkan) presents fine, 86/86. §3 trap 43.

**Investigated and not changed:** (1) V8's wasm code cache. The preloader hands `instantiateStreaming()` a
synthetic `Response` (for progress tracking), which in principle can never hit the cache; passing the real one
with progress read from a clone made no difference on a repeat visit (lazy compile ~0.95 s both ways, and no
cached module was ever deserialised, persistent profile or not), so it was reverted. (2) Wasm compilation hints:
Chrome has shipped explicit compile hints only for JavaScript, not Wasm, so the lazy compilation of
startup-only functions cannot be avoided from the page.

Measured (2026-09-26, `webgpu_tests/startup_phases`, user's real project; `OS_Web` now publishes
`main.cpp`'s benchmark marks to `window.godotStartupMarks` under `--benchmark`). Total stall 1925 ms
on the user's project vs 833 ms on a minimal control, decomposed:

| phase | minimal | user's project | nature |
|---|---|---|---|
| `Main::Setup` | 60 ms | 60 ms | fixed |
| **`Servers:Rendering`** | **509 ms** | **513 ms** | **fixed** |
| other `Servers:*` | ~70 ms | ~67 ms | fixed |
| `Startup:Scene` | 111 ms | 110 ms | fixed |
| `Startup:Main::Start` / of which `Load Game` | 16 / 8 ms | 328 / 325 ms | project |
| after `Main::start()` returns: main-loop init + first frame | 57 ms | **835 ms** | project |

Three terms, in order of size:

1. **First frame, ~835 ms**: holds a single blocking `queue.writeTexture` (761 ms in that run, about
   half of it GPU-process pipeline compilation). Largest term and nothing accounts for it yet.
2. **`Servers:Rendering`, ~510 ms, entirely fixed**: every project pays it, empty scene included.
   `createShaderModule` for all 363 modules is 22 ms and pipeline creation is 0 ms, so ~490 ms is CPU
   pulling 344 baked shader containers out of the pck and through the driver, not talking to WebGPU.
   Best target for a fix that helps every project.
3. **`Load Game`, ~325 ms**: genuine resource loading.

Do **not** re-derive these: shaders are no longer the cause (module + pipeline creation is ~10 ms of
~2000 ms), `verbose_stdout` costs ~1.5 s if left on, and the loading bar already covers the whole
startup (§4.11), so this is about wall-clock, not perceived progress.

**Scale check, added 2026-10-14 (§4.15):** on a 20 Mbit/s link with gzip, a baked export of
`3d/platformer` spends **23.5 s downloading and 2.3 s in this stall**. Everything in this item is
worth having, but §2.27 is 10× bigger on a real link: do that first. Two further data points from
the same runs: an *unbaked* export of the same project stalls **11.1 s** rather than 2.3 s
(`containerCreateMs` 6615 ms, `translated: 355`), which is what this stall costs without the baker;
and a dlink export's stall runs ~12% longer than a non-dlink one for identical work.

**Landed 2026-10-14: term 2 was text scanning, not "pulling containers through the driver".** Section
timers inside `shader_create_from_container()`'s stage loop on a *baked* `3d/platformer` export (599
stages, 9.0 MB WGSL, real GPU) gave a 391 ms loop of which **256 ms (65%) was
`_remap_unsupported_wgsl_storage_formats()` plus the read/write-split blocks**; the rest was convert 23,
`createShaderModule` 67, texture-dim scans 27, reclassify 13, storage scans 10. Two causes, both pure
CPU waste on every stage of every shader:

1. `_remap_unsupported_wgsl_storage_formats()` ended in an *unconditional* block that decoded the whole
   WGSL into a `String`, ran 14 full-text `replace()` scans, re-encoded and re-`malloc`'d it: for stages
   that name no 16-bit format at all. The format names only occur inside `texture_storage_*<fmt, access>`
   declarations, so the function now returns after one `strstr` when a stage declares no storage texture
   (and the 16-bit block has its own substring guard).
2. The two read/write-split loops called `strstr(p, X)` from each `@group(` declaration, then compared
   the result to the declaration's `;`, but an unbounded `strstr` walks to the end of the text whenever
   `X` is absent, so each declaration scanned the whole remainder. They now use `_strstr_before(p, semi, X)`.
   Behavior is identical: a match at or after `semi` already took the `continue` branch.

| | before | after |
|---|---|---|
| stage loop, baked platformer | 391 ms | **~180 ms** (176 / 186 over two runs) |
| of which remap + rw-split section | 256 ms | **24 ms** |
| `containerCreateMs` | 476 ms | ~400 ms (container-level overhead outside the loop is ~80 ms) |

Full `local_ci.sh --dev-mode` (real GPU) green afterwards. What is left in the loop is `createShaderModule`
(~70 ms, the browser's), convert (~23) and the texture-dim scans (~27, same unbounded-`strstr` pattern:
the next cheap target). The unbaked path (`to_convert` ~6.3 s of Tint) is untouched. **Method note:** the
timers were temporary (`_SLMARK(n)` accumulators printed to the console, removed again); and a rebuilt
template needs a rebuilt *editor* before a baked re-export, or the version hash mismatches and the run
silently takes the unbaked path (`baked: 0, translated: 355`): see the trap added in §3.

**Re-measured and attributed 2026-10-14 (late), baked `3d/platformer`, real GPU, loopback.** The texture-dim scan idea
is dead (~27 ms, ~1% of the stall). The real question was the ~1.1 s after `Main::start()`, and it now has an answer
from a working profiler (`startup_phases/cpu_profile.mjs`: CDP sampling, template built with `debug_symbols=yes` so
names resolve, **stopped at the first presented frame**, left running, the sampler distorts `queue.writeBuffer` from
14 ms to ~1.7 s):

| | ms | note |
|---|---|---|
| total stall (un-profiled `profile_phases.mjs`) | ~2100-2200 | `WebGPU API total` 40 ms (1.9%) |
| **engine wasm CPU up to the first frame** (profiled) | **~1140** | the rest of the stall is outside wasm: browser wasm tier-up, GPU-process round trips |
| `Main::setup2` | 580 | of which `RendererCompositorRD` 322 (`RendererSceneRenderRD::init` 205, `FSR::FSR()` 163: loads FSR's baked containers though FSR is unused), `ShaderRD::_load_from_cache` 198 |
| `Main::start` | 255 | resource loads 158, `GridMap::_octant_update` 94, Jolt `add_shape` 89, `PackedScene::instantiate` 75 |
| runtime glslang (GLSL → SPIR-V) | ~150 | material shaders (`BaseMaterial3D::_update_shader` 108): a baked export drops the SPIR-V (§2.27), so each material shader is still compiled from GLSL to get the hash the WGSL cache is keyed on; ~90 ms of that is glslang's one-time builtin symbol-table setup |
| `isWebGLAvailable` (page, before the fetch) | ~110 | `getMissingFeatures()` creates a WebGL2 context a WebGPU page never uses. `getMissingFeatures({webgl: false})` now skips it (HTML shells pass it for WebGPU); **gain is inside run-to-run noise** (before-callmain 567-597 ms either side), so it is a logical cleanup, not a measured win |

So there is no single big CPU term left to cut: the 1.14 s is a long tail (shader container load 200, glslang 150, FSR 163,
scene load/instantiate ~300). The only structural lever is to **not construct what the project never uses** (FSR,
SDFGI/VoxelGI/particles storage are built at renderer init): an engine-wide lazy-init change in shared code, high
risk for ~150-300 ms, not planned. §2.4 is therefore **effectively done**: what remains is design work, not tuning.

**Method traps found doing this** (add to §3 if they recur): an editor rebuilt with plain `scons platform=linuxbsd
target=editor`, i.e. **without `webgpu=yes`**: silently has no shader baker, exports a 1 MB pck, and the run reports
`baked: 0, translated: 355` with no warning (it cost three rebuilds here; `local_ci.sh` passes `webgpu=yes`). And the
version hash is the git HEAD at build time, so any commit between building the editor and the template unbaked the export.

### 2.5 Decide whether threading is worth having `DONE 2026-10-16`: yes: the separate render thread is the default for thread-enabled exports *(old Task 14 subtask 1.5.8.5, Task 12)*

**Closed 2026-10-16.** Implemented, measured (table below: main thread −82% on average across seven scenes) and made the
default through `variant/separate_render_thread` (`b4de0b0b4b`). What stays open underneath it, tracked here rather than as
new items: the perf tools (`api_profile.mjs`, `cpu_steady.mjs`, `perf_guard`) only see the main thread under Separate; no
uncapped fps in Separate (Chrome drives rAF of a worker-owned canvas at ~60 Hz whatever the flags); Safari and mobile are
unmeasured (§2.8, §2.9). The original question and the investigation that answered it are kept below for reference.

`threads=yes dlink_enabled=yes` (threads *and* GDExtension, which this fork never shipped) now
**boots clean** (§4.5), but booting is not being useful. Settle two things in order:

1. **Does it stay up?** Everything verified so far is headless swiftshader, a trivial scene, and
   startup only. Stability under load, audio, input and GDExtension are all unexercised under threads.
2. **Does it buy anything?** Threads cannot move shader or pipeline work off the critical path:
   WebGPU handles live in a per-thread JS table, so creation stays on the thread that imported the
   device (§4.5). Resource loading proper is only ~315 ms. The one legitimately parallelisable
   target is §2.4's ~490 ms of container-unpacking CPU, which touches no WGPU handle. **A hypothesis
   to measure, not a promise.**

Needs COOP/COEP wherever it is served (§1).

**2026-10-15 (data for the decision.** Profiling (§2.17, §2.30) shows every WebGPU export is 99-100% main-thread busy, so a
second thread is the only way to overlap work; but what is hot is *not* engine wasm (`-O2` changed nothing)) it is the
JS/browser call path: ~0.5 ms/frame of marshalling (`bigintToI53Checked`, `getJsObject`, `wasm-to-js`), ~1.4 ms/frame in
`submit` (largely waiting on the GPU process) on the heavy scene, and per-draw calls. A worker-owned renderer would overlap game
logic with that, but it needs `threads=yes` + COOP/COEP on the host, the device and its handle table on the render thread (§4.5),
and the canvas transferred as an `OffscreenCanvas`. Do §2.30's cheaper items first and re-measure how CPU-bound the heavy scene is.

**2026-10-16: investigation: worth it for logic-heavy games, feasible, design below.**
 - **Prize.** Capped profiles split each frame into game logic (`Main::iteration` minus `RenderingServerDefault::_draw`) and
   rendering. 3D platformer: logic 0.54 ms (physics 0.26, `_process` 0.35 incl. animation 0.10 and GDScript 0.07, audio 0.12),
   render 0.60, browser 0.17 of 1.31 busy -> a render thread cuts the main thread's critical path ~45%. Heavy Forward+ scene:
   logic 0.02 ms -> nothing to overlap. Real games sit nearer the platformer.
 - **Baseline.** `threads=yes` (non-dlink) builds and runs Forward+ on the real GPU; with rendering still on the main thread it is
   no faster (platformer 1.00/1.35 vs 0.97/1.23 ms busy, noise). With `rendering/driver/threads/thread_model=2` (Separate) the
   render pump runs on a WorkerThreadPool worker and dies on its first WebGPU call (`Cannot read properties of undefined (reading
   'createTexture')`): RenderingDevice and every WGPU object were created on the main thread, whose JS handle table the worker
   does not have.
 - **Browser mechanics proven** (`webgpu_tests/threading_proto/`: `./build.sh && node run.mjs "logic=8&render=8"`): a pthread
   created with `emscripten_pthread_attr_settransferredcanvases(&attr, "#canvas")` (needs `-sOFFSCREENCANVAS_SUPPORT=1` and
   `Module.canvas`) owns the canvas; it requests its own adapter/device asynchronously, imports it with
   `WebGPU.importJsDevice`, creates the surface from `"#canvas"`, renders one frame per wake-up, and returns to its event loop
   (`emscripten_exit_with_live_runtime()`), so frames present and WebGPU callbacks run. The main thread wakes it through
   `emscripten_atomic_wait_async` on a counter (if the counter already moved, waitAsync returns "not-equal" and never calls
   back: handle it). 8 ms logic + 8 ms render -> main thread 8.04 ms/tick instead of 16; the render thread presents at
   165 Hz while its work fits one vsync (FIFO quantises 8 ms to 12.12).
 - **Why Godot's render thread cannot be used as is on the web:** it is a WorkerThreadPool task that blocks forever in
   `_thread_loop` (`flush_all` + `yield`). A web worker that never returns to its event loop never presents its canvas (WebGPU
   presents at the end of the task), never resolves `requestAdapter`/`requestDevice`, and never runs `onSubmittedWorkDone`/
   `mapAsync` callbacks. And the device must be *created* on that thread.
 - **Design (all under `WEB_ENABLED && THREADS_ENABLED`, active only with thread_model=Separate; `threads=no` and Safe mode are
   untouched):**
   1. `RenderingServerDefault::init()`: on web, start the render thread through a platform hook (a dedicated pthread with the
      canvas transferred) instead of a WorkerThreadPool pump task.
   2. That thread creates its adapter/device asynchronously (same features/limits as `engine.js`), then (on its own thread)
      the parts `DisplayServerWeb` does on the main thread today: `RenderingContextDriverWebGPU` init, surface on the
      OffscreenCanvas, `RenderingDevice::initialize` + `screen_create`. Main-thread code must not touch RD before that.
   3. Pump: `flush_all()`, then wait asynchronously for the next push (a counter + notify hook in `CommandQueueMT`, set only by
      the web render thread), yielding to the event loop between flushes so each `_draw` presents.
   4. Main-thread waits (`push_and_sync`, `RS::sync`) stay blocking; on the browser main thread Emscripten busy-waits and keeps
      servicing proxied calls, so they do not deadlock.
   5. Canvas resize: route `window_set_size` to the render thread; the OffscreenCanvas size can only be set there.
   6. Driver/context `EM_ASM` that assumes `window`/`document`/`Module.preinitializedWebGPUDevice` must work in a worker.

**2026-10-16 (implemented; worth it; default for threaded exports.** A `threads=yes` template with
`rendering/driver/threads/thread_model=2` (Separate)) which the new web export option `variant/separate_render_thread`
(default on, shown only with `variant/thread_support`) selects by passing `--render-thread separate`: renders from its own
pthread on Chrome and Firefox (both 165 fps capped, pixel-identical to Safe mode on the platformer); the
page must be served with COOP/COEP. `threads=no`, and `threads=yes` with the Safe model, run exactly the code they ran before
(everything below is behind `WEB_ENABLED && THREADS_ENABLED && WEBGPU_ENABLED` and the model check; the scene smoketest,
Forward+ matrix and WebRTC parity exports are nothreads).
 - **Measured (platformer, 165 Hz cap, main-thread busy per rAF tick from `Performance.getMetrics`, 2 runs each):** nothreads
   0.88-0.93 ms (14-15%), threads+Safe 0.81-0.84 ms (13-14%), threads+Separate **0.42-0.43 ms (7%)**: the ~45% cut predicted
   above, at the same 164 fps. The render thread draws the
   frame in ~0.6 ms and wakes within ~0.05 ms of the `_draw` push.
 - **Before/after table (2026-10-16 evening; before = `17d5ee6a85`, the end of 2026-10-15, built as `tmpl_before.zip`; after =
   `db437ca832`; 1280x720, 165 Hz display, same real GPU; capped = main-thread ms per frame from `Performance.getMetrics`,
   render = the render-thread worker's CPU ms per frame from a CDP profile, uncapped = `--disable-frame-rate-limit
   --disable-gpu-vsync` engine fps, GPU = `gpu_time.mjs` busy ms/frame; unbaked exports; scratch `thrprof.mjs`/`thrperf.mjs`):

   | scene | before nothreads: capped / uncapped / GPU | after nothreads | after threads Safe | after threads Separate: main + render | after threads+dlink Separate |
   |---|---|---|---|---|---|
   | cameraSim | 0.51 ms / 837 fps / 0.64 | 0.49 / 832 / 0.58 | 0.56 / 865 | **0.09** + 0.44 | 0.09 + 0.43 |
   | heavy Forward+ (scene_i) | 1.93 / 229 / 3.40 | 1.15 / 292 / 1.46 | 1.16 / 282 | **0.06** + 1.18 | 0.07 + 1.22 |
   | 3D platformer | 0.84 / 833 / 0.40 | 0.79 / 821 / 0.42 | 0.80 / 809 | **0.36** + 0.50 | 0.39 + 0.50 |
   | scene_b PBR | 0.28 / 1012 / 0.28 | 0.27 / 1022 / 0.28 | — | 0.05 + 0.22 | — |
   | scene_d particles | 0.26 / 982 / 0.13 | 0.27 / 974 / 0.14 | — | 0.05 + 0.19 | — |
   | scene_f post-fx | 0.96 / 633 / 0.50 | 0.99 / 619 / 0.49 | — | 0.09 + 0.99 | — |
   | scene_g shadows | 0.44 / 846 / 0.34 | 0.40 / 867 / 0.34 | — | 0.06 + 0.36 | — |

   Reading it: today's GPU/CPU fixes show on the heavy scene (GPU 3.40 -> 1.46 ms, main 1.93 -> 1.15 ms, 229 -> 292 fps
   uncapped) and cameraSim's GPU (0.64 -> 0.58); the small scenes were already at their floor. The Separate model moves all
   rendering off the main thread (cameraSim 0.51 -> 0.09 ms, heavy 1.93 -> 0.06) and leaves game logic there (platformer's
   0.36 is physics/scripts/audio); the render thread's ms are the same work the main thread used to do. The Safe model is
   the nothreads number within noise, which is also why "before, threaded" is not a column: before today the thread model
   did not change where rendering ran. Uncapped fps is not measurable for Separate: Chrome's uncapped mode drives the rAF
   of a page whose canvas is worker-owned at ~60 Hz (same with every flag combination tried). cameraSim nothreads vs
   Separate screenshots differ only in the FPS counter text.
 - **How it works** (`platform/web/display_server_web.cpp`, "Separate render thread"): `web_main.cpp` calls
   `DisplayServerWeb::render_thread_prestart()` right after `Main::setup()`. A pthread with the canvas transferred as an
   OffscreenCanvas requests its own adapter/device (the main thread's features/limits), then startup waits a frame at a time
   until it has one (Chrome only resolves a worker's device request while the page's main thread is free, so it cannot be
   requested from inside `RenderingServer::init()`'s `push_and_sync`). `RenderingServerDefault::init()` starts the thread
   through `external_render_thread_start` instead of a WorkerThreadPool pump task; the thread creates the context and
   RenderingDevice on its first wake and from then on pumps `CommandQueueMT` (a `push_notify` hook bumps a counter the thread
   waits on with `Atomics.waitAsync`); it yields to its event loop after every frame drawn (so it presents) through a
   `MessageChannel` message, never a timer. `RendererCompositorRD::can_create_resources_async()` is false on this driver
   (`API_TRAIT_REQUIRES_SYNCHRONOUS_PIPELINE_COMPILATION`), so shaders/textures are created on the render thread, whose handle
   table owns them. Resize goes through `call_on_render_thread`. Shutdown: `~DisplayServerWeb()` runs the RD/context deletion *on* the
   render thread synchronously (`emscripten_proxy_sync`; an async dispatch ran after ObjectDB was gone and crashed the
   worker), destroys that thread's device, then lets the thread exit. `requestQuit()` is clean in Separate mode.
 - **The main thread never blocks on the render thread in steady state.** The browser main thread cannot block; Emscripten
   spins (`futex_wait_main_browser_thread`, `_emscripten_get_now` was 1.8 ms/frame = 47% busy in the first attempt). So
   `Main::iteration` calls the new `RenderingServer::sync_previous_draw()` (= `sync()` everywhere else) which on this path only
   compares `external_draws_pushed`/`external_draws_done`, and `web_main.cpp`'s `main_loop_callback` first asks
   `DisplayServerWeb::render_thread_wait_for_draw()`: if the previous frame is still rendering it skips the tick and resumes from
   an `Atomics.waitAsync` callback on `external_draws_done`. Per-call `push_and_sync` RS getters still spin (rare, correct).
 - **Browser capability fallback:** `engine.js` probes WebGPU-in-a-worker (`Engine.probeWebGPUWorker`, a blob worker, in
   parallel with the device request) and reports it as the `webgpu_render_thread` OS feature; `Main::setup` drops to the Safe
   model without it, or with any driver but WebGPU. Firefox 155 (Playwright) passes the probe and runs the Separate model.
 - **Known limits / open:** (1) `perf_guard` tools profile the page's main thread only, so under Separate they no longer see the
   WebGPU calls (`api_profile.mjs`, `cpu_steady.mjs`); `gpu_time.mjs` timestamps are on the render thread's device. (2) With
   `--uncapped` (`--disable-gpu-vsync`) Chrome drives rAF of a page whose canvas is worker-owned at ~60 Hz, so an uncapped
   Separate export reports ~58 fps at 5% busy: a tool artifact, not throughput; compare modes capped. (3) The render thread
   takes one worker from the pthread pool (`emscriptenPoolSize`, default 8). (4) Device loss on the render thread latches the
   same `GODOT_WEBGPU_DEVICE_LOST` flag (on the worker's globalThis) the driver already polls. (5) `requestQuit()` warns about 7 leaked
   Texture RIDs in every mode (pre-existing); the `null.currentTime` audio error it used to log is gone with PR #123996. (6) Unbaked exports translate ~355 shader
   stages at startup on the render thread (same work as Safe does on the main thread); the main thread stays responsive now
   that it waits asynchronously.

### 2.6 Real-GPU profile of a baked Forward+ export `DONE 2026-10-15`: frame stats, ring overflow and baked heavy export all done *(old Task 46 §6)*

The configuration this fork actually ships, and the one no number covers. §4.15 measured the
shader-container change (`index.pck` 101.5 MB → 57.1 MB, −43.7%, every behavioural counter
byte-identical, SPIR-V 66.8% of a baked container's payload) on **swiftshader**, i.e. Forward Mobile.
Run `profile_phases.mjs` against a baked export twice (normally and with `WEBGPU_BAKE_KEEP_SPIRV=1`)
reading `godotWebGPUShaderStats` (`spirvBytes`, `wgslBytes`, `footerParseMs`) and
`godotWebGPUFrameStats`. Expect `translated` near 0; the one real-hardware data point on record (the
user's project) reports `translated: 0`, so anything else is a real baking gap worth chasing.

**Half-done 2026-10-14** (while closing §2.3): a baked export of `3d/platformer` on the real GPU
reports `baked: 599, precompiled: 1, translated: 0`, `containerCreateMs` 442 ms, `wgslBytes` 9.0 MB,
`spirvBytes` 112 KB, so baking does reach the shipping configuration on real hardware, and
`translated: 0` now holds on a second project. First frame 3.26 s on loopback, of which 2.5 s is the
engine CPU stall. The `WEBGPU_BAKE_KEEP_SPIRV=1` comparison is also taken: 157.76 / 150.76 / 62.36 MB
for nothing-dropped / old rule / new rule, tabulated in §2.27. Still missing: `godotWebGPUFrameStats`
under sustained load, which needs a real GPU that is free. Do not re-derive the pck-size half:
§2.27 has it.

**Frame stats taken 2026-10-14** (real GPU, unbaked `benchmark_*` exports, 30 s each, `profile_phases.mjs`):
`benchmark_pbr` 165 fps, 37 draws, 6 passes; `benchmark_shadows` 164 fps, 173 draws, 115 push-constant
writes; `benchmark_postfx` 105 fps, 256 draws, 79 passes, 30 dynamic bind groups. In all three
`ringOverflows: 0` and `rwShadowRefreshes: 0`, and `setBindGroup` ≈ draws (bind-group skips are low but
nothing is redundant at scale). **Caveat:** these exports ran `SceneForwardMobileShaderRD`, i.e. Forward
Mobile, even on the real GPU, so they are not Forward+ numbers; they are also unbaked (`translated` 173-186,
`containerCreateMs` ~3 s). A Forward+ under-load figure still needs a Forward+ project (e.g. the
`forward_plus` matrix fixture) run through the profiler.

**Forward+ run taken 2026-10-14** (`forward_plus/export` through `profile_phases.mjs`, 40 s, real GPU,
confirmed `SceneForwardClusteredShaderRD`): 164 fps, 31 draws, 11 passes, 38 `setBindGroup`, 7 dynamic
bind groups, 32 push-constant writes, `ringOverflows: 0`, `rwShadowRefreshes: 0`. Unbaked (`translated` 238,
`containerCreateMs` 3.8 s). Caveat: that fixture is a light, mostly static scene sitting at the display
rate, so it shows the counters are clean on the Forward+ path, not how it scales. A heavy Forward+ scene
(many lights/shadows, SDFGI) was still needed for a real load figure, and a *baked* export for `translated`.

**Heavy Forward+ scene taken 2026-10-14**: `webgpu_tests/benchmark/godot/scene_i_forward_plus_heavy` (600 meshes,
12 shadowed omni + 6 spot + 4-split directional, SSAO/SSIL/SDFGI/glow/volumetric fog), exported with
`forward_plus/export_heavy.sh`, screenshot-verified rendering. Per frame: 161 fps, **3549 draws, 31 passes,
1110 setBindGroup, 3371 setVertexBuffer, 3608 push-constant writes, `ringOverflows: 1`, `rwShadowRefreshes: 40`**.
So under load the push-constant ring overflows once a frame (the lighter scenes never did) and 40 RW-shadow
texture copies happen per frame; neither is an error but both are real per-frame cost worth a look. 161 fps may
still be display-rate-capped, so fps is a lower bound on headroom, not a measurement. Console: only the known
§2.13 readback-returned-zeros warning. Still unbaked (`translated` ~475 Forward+ variants).

**`ringOverflows: 1` fixed 2026-10-14.** It was plain arithmetic: 3608 push-constant writes × 256 B slot = 924 KB
against a 512 KB ring, so exactly one mid-pass flush + submit + encoder rebuild per frame. `PUSH_CONSTANT_RING_SIZE`
is now 2 MB (8192 draws; only the dirty range is uploaded, so the cost is address space, not bandwidth). Heavy
scene afterwards: `ringOverflows: 0`, same 164 fps / 3549 draws; Forward+ matrix 64/64. Still open:
`rwShadowRefreshes: 40` per frame (**corrected 2026-10-16, §2.30:** the GPU does not lack the feature; the driver queried a WGSL language feature as a device feature, so these were *not* the
documented emulation copies, not a bug), and a *baked* heavy export for `translated`.

**(Historical, superseded below by the re-run.) 2026-10-15: blocked on the host, and a finding.** (1) `nvidia-smi` fails with a driver/library mismatch (kernel module 610.57.04, userspace 615.71.09), so Chromium cannot reach the RTX 4080 SUPER: the heavy scene ran Forward Mobile at 1-2 fps. A reboot or module reload is needed before any real-GPU number is valid; the figures from that run are discarded. (2) `startup_phases/*.mjs` launched Chromium without `--use-vulkan --use-angle=vulkan --use-vulkan=native --ignore-gpu-blocklist`; fixed to match `run_forward_plus.mjs`. (3) `BAKE=1 ./export_heavy.sh` now exists, but the heavy scene builds its meshes and materials in GDScript, so the exported pck is 11 KB and the baker has nothing to bake; a baked heavy export needs a scene saved as a `.tscn`/resources.

**(Historical: done, see "Re-run done" below.) RE-RUN AFTER THE REBOOT (paused 2026-10-15).** Everything measured on 2026-10-15 ran while `nvidia-smi` reported a driver/library mismatch (kernel 610.57.04 vs userspace 615.71.09), so none of it counts. Before re-running, confirm `nvidia-smi` works and that an adapter probe with the flags below reports the RTX 4080 SUPER with `maxSampledTexturesPerShaderStage` >= 48 (otherwise it is Forward Mobile and the run is meaningless). Required launch (now in all `startup_phases/*.mjs`): system Chrome `/usr/bin/google-chrome-stable`, headed, `--enable-unsafe-webgpu --enable-features=Vulkan --use-vulkan --ignore-gpu-blocklist`, Playwright's `--enable-unsafe-swiftshader` default dropped. Do NOT add `--use-angle=vulkan`, `--use-vulkan=native` or `--no-sandbox` to system Chrome: the page dies with "WebGL2 - Check web browser configuration" (found 2026-10-15). Re-run:
1. `forward_plus/export_heavy.sh` then `startup_phases/profile_phases.mjs --dir ../forward_plus/export_heavy --duration 40` (expect `SceneForwardClusteredShaderRD`, ~160 fps, `ringOverflows: 0`; the 1-2 fps Forward Mobile result of 2026-10-15 is invalid).
2. The same with `BAKE=1 ./export_heavy.sh` -> `export_heavy_baked` (only meaningful once the heavy scene's meshes/materials are saved resources; today the pck is 11 KB and nothing bakes).
3. Any other real-GPU tier touched this session: `run_forward_plus.mjs` (+ `--baked`), `local_ci.sh --bake`.
4. The editor/web interleave test of §2.19 was build-only and does not depend on the GPU; it stands.
Remaining plan after that: §2.29 WebRTC leg and re-baseline, §2.17, §2.14 sweep, §2.20/§2.21.

**Re-run done 2026-10-15 after the reboot** (system Chrome, flags above, adapter probe: nvidia / lovelace). Heavy Forward+ scene (`SceneForwardClusteredShaderRD`, 475 variants): 131-134 fps headed, 3549 draws, 31 passes, 1110 setBindGroup, 3608 push-constant writes, `ringOverflows: 0`, `rwShadowRefreshes: 40`; first frame after a ~19 s engine CPU stall (unbaked: `baked 0, translated 391`). The `BAKE=1` export is byte-identical in behaviour (`baked 0`) because the scene is built in GDScript and the pck is 11 KB, so nothing can bake; converting it to saved resources is still needed for a baked heavy number. Forward+ matrix, unbaked and `--baked` (with `WEBGPU_REAL_GPU=1`): 64/64 both. `run_forward_plus.mjs` now launches system Chrome the same way. Other scripts under `webgpu_tests/` still launch bundled Chromium with `--use-angle=vulkan --use-vulkan=native --no-sandbox` (e.g. `screenshot_comparison`, `scene_smoketest/test_*_visual.mjs`, `resource_lifecycle`); audit them before their next real-GPU run.

**Baked heavy Forward+ export measured 2026-10-15** (real GPU, system Chrome; `scene_i_forward_plus_heavy` converted to a saved `main.tscn` by `generate_scene.gd`, `main_runtime.tscn` keeps the script-built original). `BAKE=1 export_heavy.sh`: pck 34.6 MB vs 0.19 MB unbaked. Unbaked: `baked 0, translated 391`, `containerCreateMs` 12.8 s, engine stall 18.5 s. Baked: **`baked 759, translated 0, precompiled 1`**, `containerCreateMs` 333 ms, `wgslBytes` 18.2 MB, `spirvBytes` 112 KB, stall **7.7 s**, 139 fps, 3549 draws, `ringOverflows 0`, `rwShadowRefreshes 40` unchanged. So baking works on the heavy Forward+ path with nothing falling back to runtime Tint; §2.6's remaining work is `rwShadowRefreshes` only (documented emulation copies). **Trap (cost an hour):** an editor built without `webgpu=yes` has no shader baker, so every `BAKE=1` export silently comes out unbaked (0.19 MB pck, no message); and after any commit the editor and template must be rebuilt together or the baked cache is discarded (`baked 0` with a 34 MB pck). Build both with `webgpu=yes`; check `baked > 0` in `godotWebGPUShaderStats`.

### 2.7 Offer F10's default change upstream `OPEN`: human *(old Task 18.16)*

This fork now differs from stock Godot by one default: `WebRTCMultiplayerPeer`'s
`unreliable_lifetime`, 1 ms → 50 ms (`DEFAULT_UNRELIABLE_LIFETIME_MS`, §4.20 / F10). The sooner
upstream has the numbers, the less that drift matters, and it is the only item here that affects
projects on other platforms too. Everything needed exists: the measurements, the controls isolating
it to the lifetime *value* rather than the mechanism, and two fixtures (`loss_modes.gd` for the
mechanism, `mp_modes.gd` for the default). What is missing is the conversation, which is a human's.

### 2.8 Safari has never been run `BLOCKED`: needs a Mac

Applies to the scene smoketest, WebRTC parity and congestion tiers. The drivers exist
(`RTC_BROWSER=safari`, AppleScript, as `scene_smoketest` does it) and `local_ci.sh` invokes them on
`Darwin`, but this work was all done on Linux and Playwright's `webkit` is **not** Safari and has no
WebGPU. One `./webgpu_tests/local_ci.sh` on a Mac closes it. **Treat a first failure as a new data
point, not a regression.**

### 2.9 Android / iOS browsers `OPEN`: Android profiled 2026-10-17, iOS never run *(old Task 5.2)*

Desktop is confirmed across Chrome, Firefox, Edge, Vivaldi and Safari on macOS/Windows/Linux (Linux
needs Vulkan+WebGPU flags and a native package, not Flatpak/Snap). Safari/iOS 18+ has never been tried.
This is also what §2.18 exists to serve.

**Chrome/Android, first run 2026-10-17**: Motorola Razr 60 (MediaTek MT6878, Mali-G615 MC2 "valhall",
Android 16, Chrome 154) over USB, tooling in `webgpu_tests/perf_guard/android/` (adb reverse so the phone
loads `http://localhost:8099/` as a secure context, raw CDP through `adb forward` to
`localabstract:chrome_devtools_remote`). The adapter reports `maxSampledTexturesPerShaderStage` = exactly 48
(engine.js asks for the adapter max), so a `forward_plus` project runs **Forward+** on this phone. Everything
boots and renders correctly; the only console lines are the known §2.13 readback warning and the
`float32-blendable` notice.

The user's `cameraSim` (Forward+, DOF near+far, directional + 3 shadowed spots, 7 opaque draws, 1920x1080
backbuffer, 2.6 dpr) does **20.5 fps**, and it is **GPU-bound**: main thread 29% busy, `gpu_time`-style
timestamps on the page put **48.7 ms/frame on the GPU (90% of the timeline)**. The opaque lighting pass
`SceneForwardClusteredShaderRD:18` (the specialised colour pass, *not* the ubershader; 7 draws, depth prepass
for the same draws is 0.67 ms) **28.0 ms**, the four `BokehDofShaderRD` compute passes **14.5 ms**, tonemap
1.2, the 4096² shadow maps ~1.7, everything else under 1. Against the desktop profile of the same scene
(§2.14: opaque 0.29 ms, DOF 0.145) both big passes are ~100x, i.e. the hardware gap, not one pathological
shader. Variant matrix (release, main-thread rendering, one tab, cold boot, 10 s windows):

| variant | fps | p50 / p90 ms | main busy |
|---|---|---|---|
| release as-is / debug as-is / no dlink / nothreads / ASTC character texture | 20.5 / 20.3 / 19.2 / 20.8 / 20.5 | 41.5 / 83 | 19-32% |
| your project + the `.web_android` overrides below | **55.6** | 16.6 / 16.6 | 54% |
| shadows 2048 + soft filter quality 1 | 22.6 | 41.5 / 41.5 | 31% |
| bokeh quality Very Low + Box shape | 21.4 | 41.5 / 83 | 31% |
| `scaling_3d/scale` 0.75 | 30.1 | 33.2 / 33.2 | 42% |
| `scaling_3d/scale` 0.66 + cheap DOF + cheap shadows | 50.1 | 16.6 / 33.2 | 53% |
| same + `scaling_3d/mode` FSR 1.0 | 30.1 | 33.2 / 33.2 | 45% |
| `scaling_3d/scale` 0.5 (alone, or with the cheap DOF/shadows) | 59.6 / 56.9 | 16.6 / 16.6 | 53-56% |
| Forward Mobile (diagnostic only: the user's projects stay on Forward+) | 12.1 in the matrix (translation-contaminated); **21.6** settled | 124 / 124 | 20% |

So the template kind (debug/release, dlink, threads, the separate render thread) and texture compression
are irrelevant on this phone; the frame is per-pixel Forward+ work and scales with the 3D resolution almost
exactly (0.56x pixels → 1.47x fps, 0.25x → 2.9x). The DOF cost is fixed full-res bandwidth (sample count
barely matters). `.web_android`-suffixed project settings target this device without touching desktop
(`mobile` is not a web feature tag: the project's `*.mobile` overrides never applied here).

**Lighting-pass bisection, 2026-10-17** (`android/gpu_time.mjs --dump-wgsl` / `--replace-pair`: the three lit
materials' `mod:SceneForwardClusteredShaderRD:18:stg1` modules dumped from the phone, edited by function
*signature* (Tint mangles names but keeps parameter names) and substituted by exact code match; `full` control
reproduces 26.9 ms):

| cut in the fragment WGSL | `:18` ms | reading |
|---|---|---|
| none (control) | 26.9 | |
| fragment body returns at once | 1.85 | raster + RGBA16F write floor; ~25 ms is shading |
| `light_compute` (BRDF) returns at once | 8.4 | |
| every `textureSampleCompare` → 1.0 | 16.4 | shadow filtering ≈ 10 (8-tap PCF × 4 lights) |
| `light_process_omni/spot` return at once | 15.6 | the 3 spots ≈ 11.3 |
| spot shadow samplers → 1.0 | 18.6 | their shadows ≈ 8.3 |
| directional shadow samplers → 1.0 | 23.0 | ≈ 3.9 |
| `light_process_area` + `reflection_process` return at once | 27.2 | unused feature code is free |

The cuts are super-additive (BRDF 18.5 + shadows 10.5 > 25), i.e. part of the cost is register pressure /
occupancy of the whole program, not arithmetic alone. Everything that could have been *ours* was then checked and
cleared: (a) `:18` is the specialised colour pass (depth variants are 0-17, colour-pass flags start at 18), not the
ubershader; (b) the pipeline overrides reach Dawn: `--log-pipelines` shows `pso_sc_packed_0 = 0x308308B0`
(soft/penumbra samples 8/12, directional 8/12, soft-shadow flags off), so the PCF loops are compile-time;
(c) **f16 is a null result on this GPU**: Clustered's lighting locals are float where Mobile's were ported to half
(the shared `scene_forward_lights_inc.glsl` takes `half`/`hvec3`), so a boundary bridge was written (casts at the
six lighting calls, `F0`, `blur_shadow`, `reflection_process`, the clearcoat helpers; compiles with
`EXPLICIT_FP16` for every optional material path; Tint emits `enable f16;`) and substituted with the device
requesting `shader-f16`: **47.9 ms GPU vs a 48.7 ms f32 control** (`:18` unchanged within noise). The bridge is
not kept in the tree (no payoff here); the patch is kept as
`webgpu_tests/perf_guard/android/forward_clustered_explicit_fp16_bridge.patch`, worth re-trying on `web_ios` (Apple GPUs gain much more from f16). (d) `OpImageGather` is translated
natively (no gather emulation in the preprocessor), so FSR 1.0's 7.3 ms (two `FsrUpscaleShaderRD:1` passes at 1080p
output, plus a 1.2 ms `CopyToFbShaderRD`) is simply EASU+RCAS on this GPU: use bilinear. (e) **Forward Mobile
correction**: the 12.1 fps matrix row was contaminated by runtime shader translation during the window (unbaked
export); settled it is 21.6 fps, opaque pass 34.1 ms for 4 draws (no depth prepass → shaded overdraw), raster DOF
7.8 ms. So Forward+ is the better of the two here and the per-pixel lighting cost is inherent to these shaders on
a 2-core Mali, not a translation artifact. The user's project now carries `.web_android` (and milder, untested
`.web_ios`) overrides (`scaling_3d/scale` 0.6, bilinear, 2048 shadow maps, soft filter quality 1, bokeh Very
Low/Box) measured at **55.6 fps**.

Still open: a native-Vulkan number on the same phone (needs an Android SDK for an APK export (Java is present, the
SDK is not; a 4.7.2 official Android template with the 4.8 editor would also be a version mismatch); and the
separate-render-thread case, where the pthread worker never answers `Runtime.evaluate` (idle pool workers sit in
`Atomics.wait`, the render thread never idles)) `android/worker_gpu.mjs` is the unfinished self-driving in-worker
variant; measure such exports with `separate_render_thread=false`, which makes no fps difference on this phone.

### 2.10 Audit the storage-format-by-variant class `OPEN`: audited 2026-10-14

Three instances of the same bug have been found one at a time by running scenes: a shader declares
`layout(<fmt>, set = …) uniform image*` while its C++ caller binds a different format. Known instances
for shape: `ssao_interleave.glsl`'s `RB_FINAL` (§4.17), TAA's 2-channel velocity buffer (§4.12), the
depth back-copy's `rgba16f`-vs-`R32_SFLOAT` dispatch (§4.14).

**Audited 2026-10-14: every statically decidable part is clean.** Three cross-checks, all mechanical:

1. **Every storage-image declaration in the engine's shaders has a path.** 147 declarations across
   139 `.glsl` files, 21 distinct format qualifiers, all either WebGPU core storage-texel formats or
   handled by `_promote_storage_format()`. The only non-literal qualifier is `OCTMAP_FORMAT`, which is
   `#define`d per variant in `copy_effects.cpp:182` to `rgb10_a2` or `rgba16f`: both covered, and a
   neat illustration of why this class is named "by variant" and why grepping for literals misses it.
2. **The capability switch and the promotion agree.** All 37 `DataFormat`s that
   `texture_get_usages_supported_by_format()` reports as `TEXTURE_USAGE_STORAGE_BIT`-capable are either
   core storage formats or have a `_promote_storage_format()` case. None is capable-but-unpromotable,
   which is the §4.17 omission (`R8G8_Uint`) and the earlier `R16_UINT` one.
3. **The texture-side promotion and the WGSL-side remap agree**, format by format, across all four
   `texture-formats-tier1` × `tier2` combinations: including the two-step cases where
   `_remap_unsupported_wgsl_storage_formats()` takes `r16snorm` → `r16float` → `r32float` while
   `_data_format_to_wgpu()` + `_promote_storage_format()` take `R16_SNORM` → `R16Float` → `R32Float`.
   The 16-bit remap block is unconditional, matching "16-bit formats: always promote" on the texture
   side; the 8-bit and 10/11-bit blocks are tier-gated on exactly the same tiers as their promotions.

**What is left is coverage, not analysis.** The remaining question (does the texture a caller
actually binds match the format its shader declares, for every variant) is not statically decidable
without tracing RD texture creation to uniform-set binding across the whole renderer, and the payoff
of doing that by hand is low: all three instances were found by *running* a scene, and Dawn rejects
the mismatch loudly when it happens, so this is a detectability problem only in the sense that no run
had covered the variant. Close it with coverage instead (the Forward+ matrix (64 features) and
§2.16's regression corpus and live sweep) rather than by a manual trace.

### 2.11 VoxelGI measures 1.6× native Vulkan `CLOSED 2026-10-14` *(old Task 17.1, bug 2)*

With its two fixture bugs fixed, VoxelGI measures **12.243** in the Forward+ matrix against native
Vulkan's **7.742**: plainly working (the matrix asserts a floor, so it passes) but unexplained. Note
the thresholds are deliberately calibrated on native Vulkan, never on WebGPU. Needs a real GPU.

**Closed 2026-10-14: it was a real bug, not a calibration quirk.** The "1.6×" was WebGPU being *wrong in a way
that happened to produce a bigger delta*: with VoxelGI on, WebGPU's frame was 11 luminance units darker than
the off frame, Vulkan's 1.3 (ON frames differed by 9.8 mean-abs; OFF frames by 0.02). Bisected with
`Viewport.debug_draw`: `DEBUG_DRAW_VOXEL_GI_ALBEDO` matched Vulkan to 0.0006 (baked data upload and octree
traversal fine) but `..._LIGHTING` was 63 vs 119 mean luminance. The directional light was missing from the
voxel lighting. The fix is in `command_copy_buffer_to_texture`: the destination Z origin used only
`texture_subresource.layer` and ignored `texture_offset.z` (the 3D-texture slice origin), and the
`wgpuQueueWriteTexture` data size ignored depth (`aligned_bpr * rows_per_image`, not `* depth`). After it, the
lighting view matches Vulkan to 0.0006, the feature delta is **7.743 vs Vulkan 7.742**, ON frames differ by 0.002,
and the matrix is still 64/64. I did not separate which of the two edits carried the fix (they went in together);
both are correct by the WebGPU copy rules. Lesson: a matrix delta that is *larger* than the reference is still a
discrepancy. Compare the frames, not just the number. `run_forward_plus.mjs --save-dir DIR` now keeps every
captured frame for exactly that comparison against `--fp-matrix` output.

### 2.12 Delete dead `_depth_alias` code; the missing reverse fallback `CLOSED 2026-10-14`

**Deleted**, and the reverse fallback deliberately **not** added. Both decisions and their evidence
are in §4.12.

### 2.13 Stale Phase 7 TODOs: 7.8, 7.15, 7.17 `CLOSED 2026-10-14`

All three answered; none needed a fix beyond one message. 7.15 and 7.17 are no-leaks, 7.8 is an
inherent property of asynchronous readback in single-threaded wasm, now stated in the code and in
§4.2. That message was a `WARN_PRINT_ONCE` until 2026-10-17 and is now `print_verbose` (§4.28): on a
backend where every readback's first result is a zero-filled shadow by design, warning about it made
a correct export look broken.

### 2.14 Base-class interface audit, and a live sweep `OPEN`: audit done; first project swept clean 2026-10-15

- **Interface audit** (old Task 10.2): **done 2026-10-14, baseline `9973b23ec7`.** 187 virtuals
  across the three base headers; **every pure virtual is overridden** (0 gaps). 24 non-pure virtuals
  fall through to a base default, which breaks down as:
  - **12 `RenderingShaderContainer` extra-data hooks**: the WebGPU container overrides the five it
    needs (header and footer extra data, `_from_bytes_begin`) and genuinely does not use the
    per-shader / per-binding / per-specialization ones. Correct as is.
  - **2 compute-pass hooks**: `command_begin_compute_pass()` / `command_end_compute_pass()`. The
    render graph brackets *every* compute list with these (`rendering_device_graph.cpp:1180`), Metal
    overrides both, and this driver overrides neither. **That is §2.28**, and it is not cosmetic.
  - **8 `RenderingContextDriver` memory-reporting methods** (`get_device_total_memory`,
    `get_driver_allocation_count`, `get_tracked_object_type_count`, …): unimplemented, so the
    editor's memory profiler reads zeros for a web export. A real gap, but a reporting-only one;
    WebGPU exposes no allocation accounting to implement it from.
  - **`get_driver_workarounds()`**: the default is right. Its one flag, `avoid_compute_after_draw`,
    exists for an Adreno 6xx driver bug that Vulkan detects by driver version; a browser exposes
    neither vendor nor driver version, and whether the browser works around it on such a device is a
    §2.9 question.
  - `API_TRAIT_*`: 27 values, 23 with both a base default and a WebGPU case. The same 23, so no trait
    WebGPU relies on is missing its non-WebGPU default. The four without a base default
    (`API_TRAIT_ACCELERATION_STRUCTURE_INSTANCE_SIZE`, `API_TRAIT_SHADER_GROUP_*`) are upstream's
    raytracing traits, reachable only from raytracing paths this driver never enters. No stale cases
    for removed traits.
- **Live sweep** (old Task 10.4): every fixture tier only covers what it was written to cover. The
  deepest bugs in this project's history (SDFGI, FSR1/2, the `threads=yes` crashes, the baking
  crashes) all came from running a real project, not from fixtures. Use
  `webgpu_tests/screenshot_comparison/LIVE_REPRO_METHODOLOGY.md`.

**Live sweep, first project, 2026-10-15.** The user's real `cameraSim` project (Forward+ on web, DOF, 3-point lighting rig,
a scanned character, a UI) in a scratch copy (`LIVE_REPRO_METHODOLOGY.md` step 1; `builds/`, zips, `.godot` left out),
exported with the shader baker (`xvfb-run`, system template, `variant/extensions_support=false` since the dlink template
was not current) and run in system Chrome on the real GPU: **163 fps, `baked 427 / translated 0`, 2.0 s startup stall,
`SceneForwardClusteredShaderRD`, and the only console message is the known §2.13 readback warning.** The screenshot shows
the full scene rendering correctly (depth of field, spotlight cone, shadows, UI). Not yet swept: other real projects, the
dlink export of this one, and a native-Vulkan side-by-side. Note the exporter's "baked cache ... none of it matches"
warning appeared in the *editor's* export log although the export did bake 427 variants; likely about the editor's own
process, not worth chasing unless it recurs with `baked 0`.

**cameraSim re-test, 2026-10-16** (after §2.30's SSIL and read-write-storage fixes, `a79c6f242f`; editor and template rebuilt at
that commit; scratch copy as before). A/B with unbaked exports from a template with this session's driver changes reverse-applied
vs HEAD, plus a baked HEAD export. Uncapped: **~800 fps in all three** (1.21-1.36 ms/frame; CPU-bound, GPU ~50% of the timeline);
GPU time **0.65-0.68 -> 0.58 ms/frame** (-12%, `rwShadowRefreshes` 2 -> 0); baked `427 / translated 0`. Capped at 165 Hz the main
thread is **15% busy (~0.9 ms CPU/frame)**. Screenshots before/after are **byte-identical** (DOF, light rig, character, UI). Per pass
it is at native parity: opaque 0.29 ms vs 0.31 native (`--gpu-profile --resolution 1920x1080`), bokeh DOF 0.145 vs 0.128. Nothing
on this project is worth chasing GPU-side; it has ~6x CPU headroom at the display rate on this machine.

**Deploy side, 2026-10-17 (§4.23):** the containers now ship as a separate `index.shaders.pck` on web, so a
whole-file upload after a code change moves the 14.9 MB game pack and not the 35.6 MB of shaders, and the
browser can keep the shader pack cached across deploys. The download total is unchanged; this does nothing for
the first load, only for re-deploys and re-exports (7.8 s / 4.2 s instead of ~30 s). Pruning variants is still
the open question above.

### 2.28 Compute lists share one encoder: the graph's begin/end hooks are ignored `FIXED 2026-10-14` (end hook; matrix 64/64 on real GPU) *(found by §2.14's audit)*

`RenderingDeviceGraph::_run_render_commands()` brackets every compute list with
`driver->command_begin_compute_pass()` and `command_end_compute_pass()` (`rendering_device_graph.cpp:1180`).
The base implementations are empty, Metal overrides both, and this driver overrides **neither**: it
instead creates a `WGPUComputePassEncoder` lazily inside `command_bind_compute_pipeline()` when none
is active, and never ends one explicitly. The pass therefore survives until something else happens to
end it (a render pass beginning, or the command buffer ending), so *consecutive* compute lists share
one encoder, and with it one WebGPU synchronisation scope.

That is the condition `split_compute_pass_if_conflicting()` exists to detect and repair after the
fact: it tracks every dual-capable texture bound in the current pass and, on a conflict, ends the
pass, begins a new one, re-binds the pipeline, the gap groups and all four bind groups. The FSR1/FSR2
EASU-write-then-RCAS-sample ping-pong is the case it was written for. Honouring the two hooks would
make each Godot compute list its own pass, which is a fresh synchronisation scope by construction:
preventing that class rather than repairing it, and letting the per-bind texture bookkeeping go.

**Fixed:** the driver now overrides `command_end_compute_pass()` (ends the active compute encoder); the begin stays lazy in `command_bind_compute_pipeline()`. `split_compute_pass_if_conflicting` is kept as a backstop for dispatches within one list. Forward+ matrix 64/64 on a real GPU afterwards. Not yet done: removing the per-bind texture bookkeeping, and checking `current_pipeline` sharing.

Original analysis: worth doing, but not blind: it changes the hottest compute path and the features it affects (FSR1,
FSR2, SDFGI, SSAO/SSIL, volumetric fog) are exactly what the Forward+ matrix covers, so it wants a
real GPU for the before/after. Check while there whether `render_state.current_pipeline` being shared
between render and compute still reads correctly once passes are explicitly bracketed.

### 2.29 Make the baked export a real test tier `DONE 2026-10-15`: Forward+ matrix, scene-smoketest and WebRTC legs landed; deltas re-baselined *(from §2.16 gap 7 and §2.27)*

Every export helper in the suite passes `--headless`, which skips the export-time shader baker, so every
tier runs the unbaked path (`baked: 0, translated: 355`) while the configuration that ships is
`baked: 599, translated: 0`: a different container reader, load profile and failure surface. Baked exports
have been run by hand twice (Forward+ matrix 64/64, §2.27; platformer load profile) and never by CI.

`SMOKETEST_BAKE=1` on `run_scenes.mjs` (2026-10-14) already exports under `xvfb-run` without `--headless`.
**Landed:** `BAKE=1 ./export.sh` (forward_plus) → `export_baked/` via `xvfb-run` (29 s here; SKIP/exit 2 without xvfb-run); `run_forward_plus.mjs --baked` asserts `baked > 0`, `translated <= 80` and no cache-mismatch warning (verified red against an unbaked export: `baked: 0, translated: 200`), 64/64 on real GPU with `baked: 415, translated: 33`; `local_ci.sh --bake` runs both (opt-in). **Smoketest leg landed too:** `SMOKETEST_EXPORTS_DIR` + `run_scenes.mjs --baked` (asserts `baked > 0` and no mismatch warning per scene; gl_compatibility projects are exempt: the baker only bakes the project's own renderer, so the four 2D/GUI demos export with nothing baked). `local_ci.sh --bake` re-exports to `exports_baked/` (6.6 min here) and runs it: 21/21 on the real GPU. Still open: the WebRTC fixture leg, and re-baselining deltas (item 4).

Original plan:

1. `forward_plus/export.sh` (and `export_heavy.sh`, the WebRTC fixture) get the same switch, and
   `local_ci.sh` gains a `--bake` stage that exports baked variants into separate dirs
   (`export_baked/`) so the unbaked tiers keep their fast path.
2. Run, against the baked exports: the Forward+ matrix, the scene smoketest, and assert from
   `godotWebGPUShaderStats` that `translated` stays 0 for scenes with no runtime-built materials (the
   matrix fixture builds materials in GDScript, so it legitimately sees `translated ~33`: assert a
   ceiling, not zero) and that there is no cache-mismatch warning.
3. Say SKIP, not PASS, when `xvfb-run` is absent (macOS, CI runners without it), per the suite's rule.
4. Re-baseline: deltas of the baked matrix against the unbaked one stay within 5% (it was 2.3% max).
5. Watch export time: baking is minutes, not the 90 s the headless path allows.

Done when a regression that exists only on the baked path (a dropped variant, a container-format change,
a mismatched version hash) turns a tier red.

**WebRTC leg landed 2026-10-15.** `BAKE=1 webrtc_parity/export.sh` -> `exports/loopback_baked` (xvfb-run, exit 2 = SKIP without it); `run_tests.mjs` treats it as a fourth variant and asserts `shaderStats baked > 0` (printed by `run_loopback.mjs`); `local_ci.sh --bake` re-exports it. Real GPU, system Chrome: 353/353 assertions across nothreads, threads, dlink and baked. **Finding while doing it:** the WebRTC fixture project never set `rendering/renderer/rendering_method.web`, so every one of its exports was tagged `renderingDriver: opengl3` and the whole WebRTC parity tier had **never run on WebGPU** (the engine never even requested a device). Fixed in `fixtures/loopback_project/project.godot`; the suite passes on the WebGPU path. Two things seen there, not chased: one `device was lost` during `mesh_close` on the baked export in 1 of ~11 runs (0 of 10 reproductions, GPU otherwise idle), and this fixture logs "Platform supports less than 48 textures per stage... fallback to Mobile" where the heavy scene gets Forward+ (its page does not use the engine shell's max-limit request the same way). `run_loopback.mjs` also launched bundled Chromium with `--use-angle=vulkan`; now system Chrome with the three flags. Still open: item 4, the delta re-baseline.

**Delta re-baseline done 2026-10-15 (item 4).** Matrix 64/64 both ways on the real GPU. Of 64 deltas, 61 agree within 3% baked vs unbaked; `taa` (0.46-0.60) and `particle_attractor` (10.1-11.1) differ by more than 5% but vary just as much run to run within the *same* export (3 runs each), so that is noise, not bake. **One real oddity:** `ambient_light` is bimodal on the *unbaked* export (114.16 in 2 of 3 runs, 37.73 in the third) and steady at 37.73 on the baked one (3/3 plus the full run). Both clear `minDelta 12.6`. The `Environment` sky-radiance ambient baseline is plausibly still settling when the "off" frame is captured, so the slower unbaked start changes which state it lands on; not chased. If a matrix run ever fails `ambient_light`, look at the settle window first. §2.29 is otherwise complete.

### 2.15 `generate_lods()` returns zero LODs on web `CLOSED 2026-10-15`, not a LOD bug; it is §2.13's synchronous readback *(old Task 17.1, bug 3)*

Re-tested with a scratch project run natively and in a web export (system Chrome, real GPU). `ImporterMesh.generate_lods()`
on **CPU-built arrays** gives **4 LODs on both** native and web: the function is fine, and meshoptimizer is linked
into the web template. The old "0 on web, 9 native" came from feeding it `SphereMesh.get_mesh_arrays()`, which reads the
vertex buffer back from the GPU: on WebGPU that synchronous readback returns **zeros** (the §2.13 warning "a buffer
readback completed with no mapped data available yet, so it returned zeros"), so every vertex is (0,0,0), the merge
step collapses them to one vertex (`LOD Generation: Triangles 4224, vertices 2210 (merged 1)` in a `--verbose` run) and
no LOD is produced. Diagnosis trail: `dict_unique=1` for a Dictionary keyed by the readback vertices, `v1=(0,0,0)` vs
native `(0,0.5,0)`. **Consequence worth knowing:** any C++/GDScript path that calls `mesh_surface_get_arrays`,
`SurfaceTool.create_from(mesh)`, `MeshDataTool`, `Mesh.create_trimesh_shape()` etc. on a *GPU-resident* mesh silently gets
zeros on web. Meshes made from CPU arrays (importer, `ImporterMesh`, `ArrayMesh.add_surface_from_arrays` followed by
using the same arrays) are unaffected. Making `mesh_surface_get_arrays` work would need a CPU shadow of surface data
(a design decision, not a one-liner); leaving it documented.

### 2.16 Test-suite gaps `OPEN`: gaps 5 and 7 closed, gap 4 partly (perf_guard)

Six named gaps, each roughly a session, in rough value order:

1. **Named regression corpus**: no `regressions/` directory exists. Collect the SPIR-V inputs behind
   the bugs this project already fixed (`webgpu_tests/shader_corpus` is the natural home) with
   expected outcomes, so none can silently come back.
2. **Error-path tests**: nothing covers device-lost and recovery, OOM, invalid API use, context loss.
3. **Async readback tests**: nothing covers viewport capture correctness, GPU→CPU readback callbacks,
   or fence correctness under rapid submit cycles.
4. **Performance benchmarks in CI**: `PARTLY CLOSED 2026-10-15`: `perf_guard/run_perf_guard.mjs` asserts per-frame
   ceilings on WebGPU command encoders, submits, `writeBuffer` calls and bytes for four scenes (found measuring §2.17; the
   numbers are adapter-independent so it runs under swiftshader too, `PERF_GUARD_SCALE=0.1` proves it can go red, wired
   into `local_ci.sh`). Frame time itself, shader-compile throughput and texture upload are still unguarded.
5. **WGSL determinism check**: `CLOSED 2026-10-14`: `wgsl_cache/test_determinism.sh` (in `local_ci.sh`) runs the precompiler twice with different `PYTHONHASHSEED`s and compares the headers byte for byte (1,806,893 B, identical, and identical to the build's own header) and requires 0 glsl/tint failures. Found on the way: `thirdparty/...` includes resolved against the **cwd**, so running `wgsl_precompile.py` from another directory silently dropped the FSR shaders (header 1.53 MB) and still exited 0; includes now resolve against the repo root. Original text: nothing proves `wgsl_precompile.py`'s output is byte-for-byte
   reproducible across runs, which now matters twice over since `tint_convert_cli --batch` is also
   driven from the editor's export-time baker with its own fork/mutex concerns.
6. **Safari CI automation**: needs a macOS runner; see §2.8.
7. **No tier ever loads a baked export.** Every export helper in the suite passes `--headless`
   (`scene_smoketest/run_scenes.mjs:350`, `forward_plus/export.sh`), and `--headless` skips the
   export-time shader baker: confirmed 2026-10-14: the same project exports to a 1.09 MB pck headless
   and a 150.8 MB one under `xvfb-run`. So every tier runs `translated: 355, baked: 0` while the
   configuration that ships is `baked: 599, translated: 0`, which is a different code path through the
   container reader, a different load profile, and where §2.27 lives. **Done once by hand 2026-10-14**
   (a baked export of the Forward+ fixture passes 64/64 with deltas matching the unbaked run (§2.27))
so what is left is making it a tier rather than a manual run: `export.sh` should bake when
   `xvfb-run` is available and say so when it is not, which also needs the matrix re-baselined under
   it (it was, by that run).

### 2.17 Forward+ benchmark leg and the README's numbers `DONE 2026-10-15`: measured capped and uncapped; post-fx gap fixed *(old Task 9.16)*

**Superseded 2026-10-26 as the source of the README's numbers** by the load-ramp benchmark (`benchmark/run_ramp.sh`,
`webgpu_tests/README.md` §11, first results at the end of §2.30): it reports how much content each leg carries at 20 fps,
so the display cap that flattened every web column below no longer hides the difference. The README's table is generated
from it (`readme_perf_table.py`). The matrix below is kept as measured; its WebGL column was display-capped throughout.

**Done 2026-10-15.** `benchmark/run_matrix.sh` runs the 7 README scenes on four legs (native Vulkan Forward+,
WebGL (official 4.7.1 editor + 4.7.2 template; a 4.8 pck will not load in a 4.7 template), WebGPU/Forward Mobile and
WebGPU/Forward+ (`BENCH_RENDERER`, confirmed from the console banner)) and writes `benchmark/results/matrix.tsv`
plus per-run logs. `run_benchmark.sh` gained `BENCH_RENDERER`, `BENCH_AUTOQUIT`, `GODOT_WEBGL_BASELINE_EDITOR`, and
launches system Chrome with the standard flags. 28 runs, 22 m 43 s, real GPU (RTX 4080 SUPER, 165 Hz display).

| scene | native Vulkan | WebGL | WebGPU Mobile | WebGPU Forward+ |
|---|---:|---:|---:|---:|
| a sprites | 165 | 164 | 165 | 165 |
| b pbr | 165 | 161 | 165 | 165 |
| c instances | 2520 | 160 | 165 | 165 |
| d particles | 165 | 165 | 165 | 165 |
| e animated | 2809 | 154 | 165 | 165 |
| f postfx | 164 | 165 | **96** | **91** |
| g shadows | 2701 | 165 | 165 | 165 |

**What it says.** Every web leg is capped by the display (rAF), so on this hardware the web numbers do *not* separate
the renderers, and the inherited README "4-5x faster than WebGL" claims (Mac Studio, 2025) are not reproduced here:
the scenes are too light for a 4080. Native Vulkan is uncapped on c/e/g (vsync off in those projects), which is why it
shows 2500+. **The one real signal was `scene_f_postfx` (fixed later the same day, see below): WebGPU was ~45% slower than WebGL and native (96 / 91 vs 165)**,
with `draw_calls` 100 (Mobile) / 263 (Forward+) against 262 for WebGL. That is a genuine WebGPU post-processing cost
(SSAO + bloom + SubViewport), consistent with the 105 fps `benchmark_postfx` of §2.6, and is the next place to look
for a perf win. `cpu_avg` reads 0 on web (render-time measurement is disabled there).

**Post-fx gap closed 2026-10-15: `scene_f_postfx` WebGPU 91 -> 165 fps (display cap).** The main thread was 99% busy under
WebGPU (WebGL 42%), so it was CPU-bound; wrapping every WebGPU call showed 8.2 of ~10 ms/frame inside the API:
(1) **`createCommandEncoder` x80 + `submit` x80 per frame, 3.7 ms**: `command_begin_render_pass` finished, submitted and
re-created the encoder before every pass whose attachment also had TextureBinding usage ("proactive encoder isolation"),
i.e. nearly every offscreen pass. Removed (91 -> 123 fps; the Forward+ matrix, scene smoketest, resource lifecycle,
screenshot comparison, font/fog visual, spec-constant and WebRTC tiers all stay green). (2) **`writeBuffer` x14 of 704 KB
per frame, 4.6 ms**: the scene instance buffer is a dynamic-persistent buffer filled through `map_raw_for_upload` and then
flushed whole, so the full per-frame slice went to the queue though only a few KB of instances were written. New
`RDD::buffer_flush_range()` / `RenderingDevice::buffer_flush_range()` (default = the old full flush, so no other driver
changes) used by `_fill_instance_data` / `_render_shadow_process` in Forward+ and Mobile with the bytes actually filled
(123 -> 165 fps). `dev_mode=yes` (werror) build of template and editor clean. Method, reusable: a `Performance.getMetrics`
busy% to decide CPU- vs GPU-bound, then a prototype-wrapping timer over the `GPU*` classes (per-call counts and ms/frame);
keep it, it found both in minutes. A third whole-slice flush turned up through the new perf guard: the canvas instance buffer (2 MB slice, flushed whole every frame in *every* scene, 3D ones included, because of the FPS label/UI). `_canvas_render_items`' end-of-frame flush now passes the used range: per-frame upload 2.1 MB -> 64-350 KB. **Trap:** `run_scenes.mjs --export-only` silently exports nothing unless `GODOT_EDITOR_BIN` and `GODOT_TEMPLATE_ZIP` are set (its default is the macOS editor); a later run then measures stale exports. The perf guard's numbers are only valid after a fresh export.

**Uncapped run 2026-10-15, corrected** (`BENCH_UNCAPPED=1 ./run_matrix.sh` -> `results_uncapped/matrix.tsv`; opt-in, adds Chrome
`--disable-frame-rate-limit --disable-gpu-vsync` and native `--disable-vsync`, beyond the standard launch flags, so off by
default). **The first two uncapped tables were wrong**: the profiler's fixed 180-frame warm-up ends within a second once
frames are uncapped, so it measured the page's startup phase and the numbers swung 2x between runs (PBR Forward+ read 668,
then 301, then 961 for the same export). `benchmark_profiler.gd` now warms up for >= 180 frames *and* >= 6 s and collects
>= 300 frames *and* >= 4 s; native quits itself when done. Valid table (23 m run):

| scene | native Vulkan | WebGL* | WebGPU Mobile | WebGPU Forward+ |
|---|---:|---:|---:|---:|
| a sprites | 1962 | 165 | 1043 | 1031 |
| b pbr | 3350 | 165 | 996 | 901 |
| c instances | 2873 | 160 | 849 | 825 |
| d particles | 3664 | 160 | 1008 | 981 |
| e animated | 2704 | 165 | 946 | 869 |
| f postfx | 866 | 161 | 583 | 414 |
| g shadows | 3086 | 160 | 883 | 851 |

\* WebGL stays at ~165 even with the flags (Chrome's GL present path is not lifted), so that column is *not* uncapped and
no WebGPU-vs-WebGL ratio can be read from it; the README's inherited "4-5x" claim stays unconfirmed.
WebGPU runs at roughly 25-50% of native Vulkan on these scenes. **Forward+ is within 3-10% of Mobile on six scenes; the
earlier "Forward+ slower on particles/instances/shadows" was noise.** The one real gap is post-fx (414 vs 583).

**Profile of the Forward+ vs Mobile gaps (2026-10-15)**: tools: `perf_guard/api_profile.mjs` (main-thread busy %, calls/frame
and ms/frame inside every GPU* method, `--writes` detail) and `perf_guard/cpu_steady.mjs` (steady-state wasm CPU profile by
function; needs a `debug_symbols=yes` template, 184 MB zip, 4 min build). Both scenes are CPU-bound on the main thread
(99-100% busy). Method note: a call that looks expensive (a 44 KB `writeBuffer` at 300 us) is usually the main thread
*waiting* on a busy GPU process, not copying; judge by the engine-side wasm self time.
 - **Post-fx** (Mobile 1.8 ms -> Forward+ 3.0 ms/frame at the time): 79 render passes in both, but Forward+ adds 154 compute passes
   (910 compute `setBindGroup`; SSAO, glow, tonemap/copy and cluster build are compute in Forward+, raster in Mobile), 413
   draws vs 255, 546 push-constant writes vs 123. The biggest *avoidable* part was **`command_copy_buffer`: +0.55 ms/frame
   (20%)**, one `writeBuffer` into a staging block plus one `copyBufferToBuffer` per small update (165 `writeBuffer` calls vs 87).
   Fixed: staging-block uploads are deferred and merged into one `writeBuffer` per block, issued by `_queue_submit()` before
   every submit. +6% Forward+, +9% Mobile. What remains is inherent Forward+ structure (the extra compute passes); 414 vs 583
   is what is left, and native Vulkan runs this scene at 866, so it is heavy everywhere.
 - **Shadows** (Mobile 1.13 -> Forward+ 1.34 ms/frame): Forward+ made 516 draws, 12 passes and **517 push-constant writes** for 518
   draws, where Mobile (169 draws, 96 writes) already used the `firstInstance` path (`API_TRAIT_FIRST_INSTANCE_INDEX`). The
   Forward+ shader already adds `gl_InstanceIndex` to `draw_call.instance_index`, so the same optimisation ports directly:
   `RenderForwardClustered::_render_list_template` now sends a single non-multimesh instance's index as `firstInstance` and
   re-sends the push constant only when something else changes. **Heavy scene: push-constant writes 3608 -> 106 per frame**
   (same 3549 draws), 155 fps; shadows +11%, post-fx +12%. Correctness: the heavy scene renders correctly (per-object colours
   and shadows), the Forward+ matrix is 64/64 with 60 of 64 deltas within 3% of before (the rest are the known noisy ones),
   smoketest 21/21, perf guard green. The gap is now 851 vs 883 (4%), i.e. closed.
 - Two non-gaps found on the way: a 1.8 ms/frame floor of `submit` + `createView` (browser side) in every scene, and
   `getCurrentTexture` ~0.4 ms; neither is ours to fix.

**Unbottlenecking the CPU, options 1 and 2 on the heavy scene (2026-10-15).** Baseline (heavy Forward+ scene, uncapped, symbols
build): 176 fps, 5.69 ms/frame, 100% main-thread busy, 2.2 ms inside WebGPU calls, of which the per-draw calls are
`setVertexBuffer` x3371 (0.57 ms), `drawIndexed` x3547 (0.47), `setIndexBuffer` x2018 (0.35), `setBindGroup` x1161 (0.23); engine wasm self time
is small (culling 0.29, graph 0.15, `draw_list_draw` 0.13, instance fill 0.09). `submit` self time 1.4 ms is mostly waiting on the GPU process.
 - **Option 1 (fewer draws): landed: 3549 -> 1109 draws/frame, 176 -> ~207 fps (+18%), frame 5.69 -> 4.8 ms.** The shadow lists were
   sorted by the *main* material key (priority, shader, material, then mesh), so two meshes with the same shadow variant but
   different materials never sat next to each other and could not merge. Forward+ now sorts shadow lists by the **shadow variant**
   (shadow shader, shadow material set, mesh surface, LOD, double-sided flag; `SortByShadowVariant`) and uses the same key for the
   instancing "repeat" test (`_fill_instance_data(..., p_shadow = true)`), so consecutive same-variant elements become one
   instanced draw. Verified pixel-identical on the heavy scene (max difference 1/255 over 921,600 px), Forward+ matrix 64/64 (61 of
   64 deltas within 3%), smoketest 21/21, perf guard, screenshot comparison 8/8, `dev_mode=yes` template and editor clean.
   Other scenes are unchanged (they have few shadow draws): shadows 851 -> 862 fps (reported draws 337 -> 169), instances 825 -> 816 (noise).
   **Not done:** the depth pre-pass also draws the shadow variant but shares the main list (sorted by material), so it still draws
   per element (~600 here); batching it needs a separate depth ordering. The colour pass is per material by nature. Remaining
   per-draw cost is `setVertexBuffer` x2098: draws alternate between two vertex arrays in material order, so the redundancy
   filter cannot skip them.
 - **Option 2 (`-O2` for the engine). No gain, rejected.** `optimize=speed` (global `-O2`) on the same scene: 206-209 fps vs
 209-210 with the default `-Os`, and the wasm grows 42.7 -> 53.8 MB (+26%). The time is in the JS/browser call path, not engine
 wasm, so do not spend download size on it.
 - Still the largest lever for draw-heavy scenes: cutting the remaining per-draw calls (depth pre-pass batching, a mesh-first depth
 order), then the marshalling path (`bigintToI53Checked`, `getJsObject`, `wasm-to-js`, ~0.5 ms/frame here), then threading (§2.5).

**Depth pre-pass batching and the `setVertexBuffer` idea (2026-10-15).**
 - **Depth pre-pass batching: tried, measured, reverted (not worth it).** Premise: the plain depth pre-pass draws each element's *shadow
   variant*, so the shadow-variant sort/repeat that batched the shadow lists (above) should batch it too. Two catches. (1) Only the
   *plain* `PASS_MODE_DEPTH` uses the shadow variant; any scene with SSAO, SSIL, SSR, SDFGI, VoxelGI or a normal-buffer user (the heavy
   scene has SSAO + SSIL + SDFGI) runs `DEPTH_NORMAL_ROUGHNESS`, which draws each material's own shader and cannot be merged by
   variant. (2) The instance index is the element's position in its list, so a reordered depth list needs its own instance data
   (a new `RENDER_LIST_DEPTH` with a copied, sorted element list and a second fill). Prototype on `scene_j_forward_plus_depth` (the
   heavy scene without SSAO/SSIL/SDFGI): draws 1055 -> 546, fps 603 -> 622 (+3%, three runs each, +-1.5% noise). The saved calls are
   largely paid back by the extra copy, sort and instance fill, so the change was **reverted**; the J scene stays as a benchmark.
 - **`setVertexBuffer`: the driver already skips per-slot redundant binds** (and redundant index-buffer binds), so the 2098
   calls/frame were real changes: draws alternate between two meshes because the opaque list is ordered priority -> shader ->
   material -> mesh, and every mesh has its own material. **Fix: order by mesh before material on WebGPU**
   (`RenderList::SortByKeyGeometryFirst`: priority, shader, geometry, surface, material, then the low bits; chosen when
   `API_TRAIT_BATCH_INSTANCE_DRAWS`, i.e. WebGPU only; instancing "repeat" still needs the full key so it is unaffected). A mesh change
   costs three calls on WebGPU (two vertex buffers + an index buffer) against one for a material change, so this binds each mesh once
   per shader. Heavy scene: **`setVertexBuffer` 2098 -> 82 per frame, ~207 -> ~220 fps (+6%)**; J scene 603 -> 667 (+10%); instances
   +4%; shadows and PBR flat. Pixel-identical on the heavy scene (max diff 1/255), matrix 64/64 (60 of 64 deltas within 3%, same
   noisy four), smoketest 21/21, perf guard, screenshot comparison 8/8, `dev_mode=yes` template and editor clean. Caveat: opaque draw
   order changes (priority and shader grouping are kept), so coplanar equal-depth surfaces could resolve differently than before;
   none showed up in any tier.
 - Where the heavy scene stands (176 -> ~220 fps across the three changes today: shadow-variant batching, geometry-first order, plus
   the earlier firstInstance): remaining per-draw cost is `drawIndexed` x~550 plus `setBindGroup` x~1100 (one material set per draw, by
   construction in a scene with unique materials) and the ~0.5 ms marshalling path; the next structural step is threading (§2.5).

### 2.30 Unbottleneck the CPU `OPEN`: started 2026-10-15 *(from §2.17's profiling; feeds §2.5)*

**Why:** every WebGPU export is CPU-bound on the main thread (99-100% busy). Light scenes are API-bound (60-70% of the frame inside
WebGPU calls); the heavy scene (3549 draws originally) is engine-bound (~65% wasm). Tools: `perf_guard/api_profile.mjs`
(busy %, calls/ms per GPU method), `perf_guard/cpu_steady.mjs` (wasm CPU by function, needs `debug_symbols=yes`), `perf_guard/run_perf_guard.mjs`
(budgets). Read §3 "Measurement traps" first (time-based warm-up, waiting-vs-copying, stale exports).

**Done 2026-10-15** (all detail in §2.17 and `drivers/webgpu/README.md`): per-pass encoder split removed (80 -> 2 encoders and submits/frame);
`buffer_flush_range` for persistent instance/canvas buffers (2.1 MB -> 64-350 KB/frame); staging-block uploads coalesced; Forward+
`firstInstance` (push-constant writes 3608 -> 106/frame on the heavy scene); shadow lists batched by shadow variant (3549 -> 1109 draws);
opaque list ordered mesh-before-material on WebGPU (`setVertexBuffer` 2098 -> 82/frame). Heavy scene 176 -> ~220 fps; post-fx 91 -> 165 (capped).
**Measured and rejected:** `-O2` for the engine (0% gain, +26% wasm size); depth pre-pass batching via a separate sorted list (+3%, reverted).

**2026-10-16: the heavy scene is GPU-bound, not CPU-bound; one shader was 12x native.** Fresh non-`dev_mode` build at `17d5ee6a84`.
 - **The CPU numbers above were partly waiting.** Uncapped, the main thread spends ~1.7 ms/frame inside `getCurrentTexture`
   (0.62), `submit` (0.52-0.72) and `createView` (0.30-0.40); capped at 165 Hz those three vanish and the main thread is **47%
   busy = ~2.85 ms CPU/frame** (0.87 ms of it inside WebGPU calls). GPU timestamps (`perf_guard/gpu_time.mjs`, new) put the
   GPU at **3.2-3.3 ms/frame, 77-80% of the GPU timeline**, against **1.04 ms GPU / 0.33 ms CPU on native Vulkan**
   (`run_benchmark.sh native`, `BENCH_UNCAPPED=1`). The GPU process's command thread is only ~26% busy and the GPU's own
   resolution scaling is flat (shadows/SDFGI/fog dominate), so the gap is GPU work Dawn runs, i.e. what our translation produces.
 - **Per pass** (`gpu_time.mjs --passes`, compute pipelines now carry `cpipe#N:<shader>` labels) against native
   `--gpu-profile`: **SSIL 0.60-0.75 ms vs 0.063 native**, SDFGI integrate 0.40 + 0.08 and SDFGI direct light 0.16 (native
   SDFGI sections ~0.12 + part of the 0.19 "GI + depth pre-pass"), the colour pass 0.21 vs 0.23, shadows 0.18 + 0.08 vs ~0.17.
   Everything except SSIL and SDFGI is at native parity.
 - **SSIL. Fixed.** Bisected by substituting hand-edited WGSL (`gpu_time.mjs --replace-wgsl`): not the `last_frame` sample, not
   the views (mips are right); the cost was the per-tap helper re-initializing a function-local `array<vec4<f32>, 32>` sample
   pattern on every call. glslang emits an `indexable` Function variable plus a whole-constant `OpStore` before every runtime
   index into a GLSL `const` array; native drivers fold it, after the round trip through Tint and Dawn NVIDIA does not. The
   same constants as a module-scope `const` or `var<private>` take the pass off the top-8. New SPIR-V pass
   **`hoist_constant_local_arrays`** (before `split_initialized_local_arrays`) moves every Function-scope array that only ever
   holds one non-spec constant to a `Private` variable with that initializer, dedupes identical ones, and leaves anything
   written per element alone. 27 arrays hoisted across the precompiled engine shaders; **0** whole-array re-initializations
   remain there. Heavy scene: **GPU 3.3 -> 2.63 ms/frame (-20%)**, SSIL below 0.05 ms, ~225 -> ~235 fps uncapped (now only
   67% of the GPU timeline is busy, so the frame is mixed-bound). Forward+ matrix **64/64** (ssil 1.74, ssao 1.66 vs native), scene smoketest **21/21** (real GPU, Chrome, fresh exports),
   preprocessing tests 244/0 (new test 23 + fixture `constant_local_arrays.comp`), corpus 14/0, driver unit 370/0,
   `wgsl_precompile` 274/0/0. SSAO had the identical pattern but was already fast (the loop shape let the compiler fold it).
 - **Found on the way:** the precompiled header did not depend on the passes, so the fix first reached only runtime-converted
   shaders (§3 trap 20, fixed in `SCsub`).
 - **Also found:** `forward_plus/export_heavy*/` (a 42 MB wasm each) had been committed since `37a7b4359b`; now gitignored and
   untracked. The unpushed range (`acd6ec9ae4`..`f44c233f2b`) was rewritten on 2026-10-16 so it adds no new versions of them
   (hashes in this file updated; the old ones are gone). The versions in the pushed commits `37a7b4359b`, `af3d57ddd1` and
   `37d974ecab` (tag `Pre-optimisations`) remain; removing those would need a rewrite of pushed history and a force-push.

**2026-10-16 (later): read-write storage textures were always split: the biggest GPU cost after SSIL.** `gpu_time.mjs --passes`
now times copies too (each bracketed by two empty timestamped passes; `--rounds N` pools N windows, since SDFGI's per-frame work
varies and one ~18-frame window was too noisy to compare). The heavy scene ran **40 `copyTextureToTexture` per frame = ~1.3 ms
GPU**: full-texture refreshes of read-write shadows before every dispatch: SDFGI's 289x272x30 `rgba16sint` probe history 8x
(0.46 ms), a 2312x136x8 `rgba16float` 8x (0.35), the 128^3 light/aniso cascades (0.21 + 0.15 + 0.13). Cause:
`has_rw_storage_textures` asked the *device* for `readonly-and-readwrite-storage-textures`, which is a **WGSL language feature**
(`navigator.gpu.wgslLanguageFeatures`), never a device feature, so it was false in every browser and every `read_write` storage
texture was split into write + shadow read. Probed on this Chrome/RTX 4080 with a read-write BGL per format: core allows
r32float/uint/sint, and with `texture-formats-tier2` (already requested) exactly r8unorm/uint/sint, rgba8unorm/uint/sint,
r16uint/sint/float, rgba16uint/sint/float, rgba32uint/sint/float. Fix: `_wgsl_format_supports_read_write()` decides the split
**per format**; capable formats bind as real `read_write` (native semantics: reads see the dispatch's own writes, where the shadow
showed pre-dispatch values). The old flag is left false on purpose: the read-only -> sampled conversion it gates has always run
and is relied on (comment in the header). Only `rg8unorm` (SDFGI aniso1) still needs a shadow.
Heavy scene: **copies 40 -> 3.7/frame, `rwShadowRefreshes` 40 -> 4, GPU 2.63 -> ~1.5-1.7 ms/frame (native 1.04)**, ~235 -> 264-276
fps uncapped (engine stats 246-260); the GPU is now ~43% of the timeline, so the scene is **CPU-bound again**. Forward+ matrix
64/64 (sdfgi 36.65 vs 36.58 before, voxel_gi 7.743, particles within their usual noise), scene smoketest 21/21 Chrome **and**
21/21 Firefox (real GPU), perf_guard green, `dev_mode` `-Werror` clean. Firefox: same per-format rule, through its own
`wgslLanguageFeatures` and tier2 support.

**Per-pass sweep of the other scenes, 2026-10-16** (HEAD `a79c6f242f`; web = `gpu_time.mjs --uncapped`, GPU ms per frame from
timestamps; native = editor `--gpu-profile --resolution 1280x720`, same renderer; native's sections exclude the final blit/present):

| scene | web fps | web GPU ms | native GPU ms | web GPU % of timeline |
|---|---:|---:|---:|---:|
| benchmark_sprites (Mobile) | 984 | 0.08 | - | 8% |
| benchmark_pbr | 962 | 0.24 | 0.08 | 23% |
| benchmark_instances | 900 | 0.24 | 0.02 | 21% |
| benchmark_particles | 1000 | 0.23 | 0.04 | 23% |
| benchmark_animated | 928 | 0.29 | 0.02 | 27% |
| benchmark_postfx | 610 | 0.47 | 0.80 | 29% |
| benchmark_shadows | 868 | 0.26 | 0.11 | 23% |
| benchmark_batching (60k nodes) | 92 | 0.31 | 0.51 | 3% |
| heavy_i (Forward+) | 241 | 1.68 | 1.06 | 41% |
| depth_j (Forward+) | 647 | 0.55 | 0.45 | 36% |
| demo 3d lights_and_shadows | 870 | 0.28 | 0.32 | 25% |
| demo 3d particles | 873 | 0.22 | 0.14 | 19% |
| demo 3d platformer | 812 | 0.29 | 0.22 | 24% |
| demo compute texture | 903 | 0.21 | 0.05 | 19% |
| demo 2d particles | 844 | 0.26 | 0.10 | 23% |
| volumetric_fog | 942 | 0.21 | 0.09 | 20% |

**No new GPU outlier.** Every scene except heavy_i is CPU-bound with the GPU at 3-36% of the timeline. The small scenes' extra
~0.15 ms is fixed per-frame work, not shader cost (`benchmark_instances --passes`: blit 0.019, an empty pass clearing the 4096^2
shadow atlas 0.032, opaque 0.055 vs 0.024 native). heavy_i's remaining gap is SDFGI (item 0 below). `benchmark_batching` (60,000
MeshInstance3D, ~15 instanced draws) is engine-CPU-bound by design: ~0.8 ms of its ~11 ms frame is in WebGPU calls, and the
native *editor* build runs it at 74 fps (web release template 92). compute_heightmap renders on demand, so it has no frame rate
to measure. **Capped CPU (165 Hz):** heavy_i 47% busy (~2.85 ms, 0.89 in WebGPU calls), 3d platformer 21% (~1.27 ms, 0.29),
benchmark_pbr 7% (~0.42 ms, 0.11), so 70-77% of the main thread's work is outside WebGPU calls; attribute it with
`cpu_steady.mjs` (needs a `debug_symbols=yes` template) before choosing a CPU fix. The light scenes' uncapped ~1 ms/frame floor
is the browser's rAF/present cadence, not our work (benchmark_pbr needs 0.42 ms).

**CPU attribution (option 1) and the JS-glue question (option 3), 2026-10-16.** `debug_symbols=yes` template (184 MB zip, 4 min),
`cpu_steady.mjs` **capped at 165 Hz** (uncapped profiles count blocking waits as work), self time bucketed by kind:

| | heavy_i | 3d platformer |
|---|---:|---:|
| main thread busy | 1.99 ms/frame | 1.31 ms/frame |
| engine wasm (C++) | 1.20 (60%) | 0.70 (54%) |
| browser WebGPU methods | 0.42 (21%): `writeBuffer` 0.17, `setBindGroup` 0.11 | 0.16 (12%) |
| Emscripten JS glue | 0.19 (10%): `getJsObject` 0.07, `wasm-to-js` 0.03, `bigintToI53Checked` 0.015 | 0.10 (8%) |
| V8 `(program)` | 0.14 (7%) | 0.15 (11%) |
| other JS | - | **0.15 (11%): Web Audio `setVolume` + `_syncPlaybackRate`** |

Engine wasm on heavy_i by subsystem: `RendererSceneCull` 0.30 (`_render_scene` self 0.23, i.e. inlined light/shadow culling for 18
shadowed lights), `RenderForwardClustered` 0.21, `RenderingDevice` 0.15, `RenderingDeviceGraph` 0.14, our driver 0.10, sorting 0.06.
Native's whole CPU render time for this scene is 0.33 ms, so engine wasm runs ~3.6x native here. The platformer has no hotspot
(Jolt, animation, GDScript, rendering each 0.02-0.07).
 - **Option 3 (faster glue): measured, not worth a toolchain patch.** The glue is already one object-table lookup plus the call
   per WebGPU method. Tried in an exported `index.js`: making `WebGPU.Internals.jsObjects` a `Map` instead of the sparse array cut
   `getJsObject` 0.072 -> 0.056 but made `jsObjectInsert` 0.015 -> **0.372** ms/frame (~100 pass/command encoders are created and
   freed per frame), busy 2.05 -> 2.41 ms. Realistic ceiling of any glue patch: 0.02-0.05 ms/frame (1-2%). The only larger form
   is batching a pass's commands into one JS call (ceiling ~0.15 ms, 7%, on heavy_i): a driver redesign, not done.
 - **Web Audio: fixed.** The engine resends every playing sample's 6 channel gains and its pitch every frame; each assignment
   to an `AudioParam.value` costs. `library_godot_audio.js` now caches the last-written gains (`SampleNodeBus._setGain`) and
   playback rate (`SampleNode._syncPlaybackRate`, reset when `_restart()` creates a new source so the old timing is kept), and
   `setVolumes` passes `subarray` views instead of copies. Platformer: **0.148 -> 0.029 ms/frame** (what is left are real changes,
   3D attenuation as the camera moves). Smoketest platformer / stress / 2d platformer pass on the real GPU. No tier checks audio
   *output*; the change only skips writes of an unchanged value. Upstream-able as is. **Later 2026-10-16:** upstream PR
   godotengine/godot#123996 ("web: Various fixes to the Sample audio driver", unmerged, rewrites `library_godot_audio.js` as a
   closure with native `loop`/`loopStart`/`loopEnd` and a pitch-aware position worklet) is cherry-picked as `16a69c7728`; it
   still wrote every gain and pitch (plus a worklet `setValueAtTime`) each frame, so the skip-unchanged cache is re-applied on
   its structure (`createVolumeMixer`'s `setGain`, `syncedPitchScale`). The `web-audio/skip-unchanged-audioparam-writes`
   branch is superseded by that PR for upstream purposes.
   **2026-10-17:** the PR author asked how the glue was profiled; the method is now a standalone tool,
   **`tests/web_audio_profiling.mjs`** (zero dependencies, Node 22+): it attaches to an already open Chrome tab over the
   remote debugging port, injects a rAF frame counter, takes a `Profiler` sample at 200 µs and prints self/inclusive
   ms/frame per function (`--fn`, default `setVolume,_syncPlaybackRate`; the PR's driver names them `setGain`,
   `setPitchScale`). Usage in its header. Re-measured with it on the pre-PR platformer export: `setVolume` 0.115,
   `_syncPlaybackRate` 0.045 ms/frame self (13% of main-thread busy); with the cache on the PR's driver `setGain` 0.023 +
   `setPitchScale` 0.010. Testing it outside the repo's servers found that **PR #123996 breaks every non-isolated
   `threads=no` export** (`SharedArrayBuffer` referenced unguarded, §3 trap 22): fixed here in `8bd750b327`, to be
   reported upstream; all eight templates relinked with the guard.

**Engine wasm CPU vs native, 2026-10-16.** Two levers measured with the capped CPU metric (`cpu_steady.mjs` busy ms/frame,
two runs each, ~5% run-to-run noise), heavy_i / 3d platformer:

| template | heavy_i | platformer | wasm |
|---|---:|---:|---:|
| `-Os`, no LTO (what every build here and in CI produces) | 2.08 / 2.20 | 1.01 / 1.10 | 41 MB |
| `-Os` + `lto=thin` (official `production=yes` templates get LTO) | 2.27 / 2.11 | 1.05 / 1.14 | 42 MB |
| `optimize=speed` (`-O2`) + `lto=thin` | 2.05 / 2.12 | 0.99 / 1.07 | 60 MB |

**Neither moves CPU time**; -O2 costs +46% download. (This re-test matters: the earlier "-O2 gave 0%" was read off uncapped fps
while the scene was GPU-bound, so it could not have shown a CPU gain. Now it is confirmed on CPU time.)
**The "3.6x native" was wrong:** the native 0.33 ms is `viewport_get_measured_render_time_cpu()`, which covers only the measured
render section. Whole main-thread CPU natively (editor binary, `/proc/<pid>/task/<pid>/stat` utime+stime over 10 s) is
**0.66 ms/frame** (whole process 0.92) at 909 fps, against web engine wasm ~1.25 ms of a ~2.1 ms main thread. So engine wasm is
~1.9x native's *entire* main thread (which also includes NVIDIA's user-mode driver): an ordinary wasm-vs-native ratio, not a
pathology. On web the same profiler metric reads 0.00 (it needs driver timestamps), so there is no like-for-like there.
A per-function native comparison needs `perf`, which `kernel.perf_event_paranoid=4` blocks for a normal user
(`sudo sysctl kernel.perf_event_paranoid=1` to allow it). What would still pay on the CPU: algorithmic work in the engine's hot
paths (scene/light culling 0.30, Forward+ list building 0.21, RenderingDevice + graph 0.29 ms/frame on heavy_i: it would help
native too), or overlapping it with game logic via threading (§2.5).

**Function-by-function vs native, and the algorithmic fixes it found, 2026-10-16.** Native: `template_release debug_symbols=yes
disable_path_overrides=no` (release templates refuse `--path` otherwise) run on the project dir at `--max-fps 165`, `perf record -F
4999 -t <main tid>` (`kernel.perf_event_paranoid=1`; the stripped editor binary resolves no symbols). Web: `cpu_steady.mjs` on a
`debug_symbols=yes` template. Matched by function name, ms/frame (scratch `compare.py`).
 - **The outlier was a real engine bug, not wasm codegen.** `RendererSceneCull::_render_scene` self time: web 0.234, native 0.001.
   A temporary counter showed web re-culling and re-rendering **9 of the heavy scene's 18 positional shadows every frame** (native: 0).
   `LightStorage::shadow_atlas_update_light()` returns `should_redraw` without storing the light's version when a light is due for a
   reallocation (wants another quadrant, 500 ms tolerance passed) but no slot is free. If the version changed while the light was in
   that state, it never converges and the light redraws forever. A light is still dirty from creation for the first frames, so any
   long early frame triggers it: every web export has one (shader compilation). **Reproduced natively** with one 1.5 s
   `OS.delay_msec()` on frame 2 or 3 (2700 redraws / 300 frames; frames 1 or 5: none). Present in `upstream/master`. Fix: store the
   version on that path too (`a87c84d4a5`; upstream-ready branch `shadow-atlas/store-version-when-realloc-fails`, applies cleanly to
   upstream). Heavy scene: **CPU 2.08-2.20 -> 1.34 ms/frame (-37%)**, engine wasm 1.29 -> 0.75, render passes 31 -> 13, GPU 1.70 -> 1.52,
   pixel-identical (max diff 1/255); platformer 1.01-1.10 -> 0.90. Forward+ matrix 64/64, smoketest 21/21.
 - **After it:** web engine wasm 0.90 ms vs native's whole main thread 0.77 (Vulkan driver included); engine functions mostly 1-3x.
   The web-only rest was this driver's bind-group path (~0.14 ms) and RenderingDevice's per-set `prepare_for_use` records:
   - New trait `API_TRAIT_UNIFORM_SET_PREPARE_FOR_USE` (base default 1; WebGPU 0). RD recorded a graph instruction plus a virtual no-op
     driver call for every bound set of every draw/dispatch because WebGPU must report `HONORS_PIPELINE_BARRIERS` 0 (D3D12 without
     enhanced barriers really needs it). RD now caches the combined condition at init (`uniform_sets_need_prepare_for_use`), which
     also drops a virtual `api_trait_get` per set per draw. `_run_draw_list_command` 0.043 -> 0.030.
   - `WGUniformSet` keeps a 4-entry linear-search front for `rebind_cache` (cleared with it in `_purge_rebind_caches_for_shader()`):
     the hash lookup was 0.045 ms/frame. A one-entry most-recent slot never hit, because a material set is bound once per pass and
     each pass binds it against a different variant's layout. Now 0.000.
   Together ~0.04 ms/frame (the targeted functions 0.234 -> 0.198); the whole-frame number is inside this machine's current noise.
 - What is left is flat: `draw_list_draw` 0.089 (~80 ns/draw), `_scene_cull` 0.061 (2.4x native), `_fill_instance_data` 0.061
   (2.2x), browser `setBindGroup` 0.10 and `writeBuffer` 0.09, V8 0.15. No single item is worth a change of the size above;
   the next real CPU lever is overlapping this with game logic (§2.5 threading).

**Open, in suggested order (re-ordered 2026-10-16: GPU-side first, it is where the heavy scene's time is):**
0. **SDFGI: mostly done 2026-10-16 (below).** What is left: SDFGI integrate 0.47 ms in 4 small dispatches (111 workgroups each)
   that WebGPU must fence against each other (all four bind the shared, writable `ambient_texture`; natively they sit in one
   compute list without barriers and overlap). Merging them into one dispatch means binding the per-cascade history/average
   textures together (an array texture or atlas) -- an engine change in `gi.cpp` + `sdfgi_integrate.glsl`, worth ~0.3 ms GPU on a
   frame that is now CPU-bound. Also §2.21 item 1 (shareable formats: the light cascades are `rgba16float`, 2x native's packed
   format). The `WEBGPU_DECLARE_TEXTURE3D_ARRAY8` if-chain is **not** a web-only cost: native compiles the same GLSL.
   Then a `gpu_time.mjs --passes` sweep of other scenes for more "fine natively, slow after Tint" shaders.
1. ~~**Marshaling path**~~ measured 2026-10-16 (above): the glue is ~10% of CPU and a faster object table is a net loss; not worth a toolchain patch.
   emdawnwebgpu. Options: fewer calls (below), or a toolchain patch with fast paths for `setBindGroup`/`setVertexBuffer`/`drawIndexed` (same upkeep burden as `misc/emsdk_patches/`).
2. **Remaining per-draw calls on the heavy scene**: ~550 `drawIndexed` and ~1100 `setBindGroup` (one material set per draw in a unique-material scene). Ideas: skip rebinding a
   material/uniform set that did not change (bind-group skips are 0 here: check whether the tracker compares sets, not just slots); batch same-material runs.
3. **Normal/roughness depth pre-pass** (used with SSAO/SSIL/SSR/SDFGI) still draws per element with each material's own shader; not batchable by variant (see §2.17).
4. **Frame-time guards** in `perf_guard` (it only guards call counts and bytes today) and an **uncapped WebGL leg** (needs another harness; Chrome's GL present path stays at ~165). The WebGL half is done 2026-10-26 by the load-ramp benchmark below; the frame-time guards are still open.
5. ~~**Threading**: §2.5, after 1-2 are re-measured.~~ Done 2026-10-16: §2.5 closed, separate render thread is the default.
**Not worth repeating:** engine `-O2`/`optimize=speed`; global INITIAL_MEMORY; depth-list copying; assuming a slow-looking `writeBuffer` is a copy (it is usually the main thread waiting on the GPU process).

**Load-ramp benchmark, 2026-10-26 (work task 20): the WebGL comparison item 4 asked for.** `benchmark/run_ramp.sh`
grows one kind of content per ramp until the frame rate falls to 20 fps and reports how much it took (N), so WebGL's
display cap stops mattering; `readme_perf_table.py --write` turns a result into the README's performance table.
Method, legs and the fairness rules in `webgpu_tests/README.md` §11; traps 66-67. First measurement
(`results_ramp/2026-10-26/`, RTX 4080 SUPER, Chrome 156, 2 runs, all 60 ramp-runs converged, spread <= 6.5% outside
Firefox): WebGPU Forward+ carries **1.23x WebGL's draw calls, 1.61x its moving nodes, 1.50x its particle emitters, 6.4x
its shadowed PBR spheres, but only 0.67x its full-screen fill**; against native Vulkan Forward+ it is 0.45x (draws),
0.75x (nodes), 0.67x (fill), 0.99x (lit), 0.31x (particles). Open questions, in order:
1. **Fill is 0.67x on WebGPU while WebGL and both native renderers agree at 1,076 layers.** Native Vulkan Forward+ uses
   the same RGBA16F target, so suspect the generated WGSL for the fill shader's loop (SPIRV-Cross output, precision)
   or the pacing; compare `ramp_browser.mjs --no-pace` and `gpu_time.mjs --passes` on the fill export.
2. **Particles 0.31x native** (2,091 vs 6,661 emitters): per-emitter compute dispatch cost on WebGPU? Profile with
   `api_profile.mjs`.
3. **Lit 6.4x WebGL is mostly the Compatibility renderer, not the API**: native Compatibility is also 0.26x native
   Forward+ there (it draws every shadowed light as another pass and does not instance), so quote it as Forward+ vs
   Compatibility. Draws and nodes are the cleanest WebGPU-vs-WebGL API comparison.
4. **Firefox** draws varied 13,967 / 26,153 between runs (61%): needs 3+ runs before quoting.

### 2.18 Texture compression as an export option `DONE 2026-10-20`: per-family texture packs *(old Task 39)*

Desktop is settled: BC formats work in both browsers, BC1 equals uncompressed at RMSE 0.0006. The export
options themselves (`vram_texture_compression/for_desktop` / `for_mobile`) were already upstream; what was
missing is that exporting both put both families in the main pack, so **every player downloaded every texture
twice** to serve desktop and mobile from one export.

**Landed 2026-10-20:** `vram_texture_compression/separate_packs` (default on, shown when both families are
exported). The web exporter's save function diverts imported `*.s3tc|bptc.*` files into
`<name>.textures_bc.pck` and `*.etc2|astc.*` into `<name>.textures_etc2_astc.pck`
(`EditorExportPlatformWeb::_save_pack_file_split_textures()`). The shell's `Engine.pickTexturePack()` picks one
from the WebGPU device's features (WebGL extensions under Compatibility), preferring BC as the engine does (the
importer lists BC first), and preloads it as `<main pack>.textures.pck`, which `ProjectSettings` mounts beside the
main pack. `ResourceFormatImporter` now skips a `path.<feature>` variant whose file is not there, so a device that
supports a family whose pack it did not get (ASTC-only with an ETC2 texture, say) falls through to one it has.
Not with an encrypted pack (same rule as the shader pack).

Verified in headless Chromium with the platformer's 28 3D textures forced to VRAM compression: BC device →
only `textures_bc` fetched, 28 `.s3tc.ctex` loaded; BC stripped from the device → only `textures_etc2_astc`,
`.etc2.ctex` loaded natively; no compression feature at all → `textures_bc`, CPU-decompressed (bcdec), as
before. **Still unmeasured:** Safari/iOS (§2.8) and a real Android device (§2.9): the formats there are what the
option is for.

### 2.19 Interleaved-build stale object (the real fix `OPEN`) NOT REPRODUCED 2026-10-15 *(old Task 40)*

**2026-10-15:** on `webgpu-4.8` an editor build followed by a non-dlink web release build, then a dlink one, all in one tree, gave clean templates both times (`initialize_betsy_module` count 0, `register_module_types.gen.*.o` regenerated after each header change; `modules/SCsub` ends with `env.Depends(lib, env.Value(env.module_list))`). The workaround stays documented until it recurs; if it does, capture `scons --debug=explain` for the stale object before touching anything.

The workaround is in §1 and is reliable; the underlying SCons dependency gap is not fixed.
`register_module_types.gen`'s object does not get rebuilt when the platform/target changes, so the
template links against a stale one and the export dies in `callMain()` with `TypeError: resolved is
not a function` and no Godot-level message at all. Worth a real dependency fix because the symptom
names nothing and costs an hour every time it is met fresh.

### 2.20 `SUPPORTS_HALF_FLOAT` experiment `OPEN` *(old Task 46 §5)*

`has_feature(SUPPORTS_HALF_FLOAT)` is hardcoded `false` ("not reliably available"), but `shader-f16`
is available in Chrome on most desktop hardware and the driver already demonstrates the right
pattern (`has_rw_storage_textures` queries `device.features.has(...)` at runtime). It would halve
bandwidth and register pressure in shaders that use it and open FSR2's FFX_HALF path. **Not a safe
flip**: it changes which variants the engine generates, the baker's `get_target_feature_overrides()`
has to agree, and §4.16's catalogue of benign bake failures needs re-checking. Real upside on mobile.

### 2.21 Deferred emdawnwebgpu feature adoption `OPEN` *(old `emsdk-upgrade.md` Phase 5)*

**Prioritized by the user 2026-10-25** (with §2.37), after an evaluation of emdawnwebgpu's alternatives found none
better: these are capabilities emdawnwebgpu already gives us. Context from the converter swap (§2.35): SPIRV-Cross patch
0006 already emits 16-bit norm *storage* formats where the device has them, and Firefox's naga rejects CanvasSdf's
`r16snorm` storage texture without `STORAGE_TEXTURE_16BIT_NORM_FORMATS` (the driver remaps it, §4.14). Item 2 must keep
that runtime fallback. Firefox fails `sdfgi` parity with both converters (task 11, 2026-10-25); check item 1 against it.

Four items deferred during the Emscripten 4.0.11 → 6.0.9 upgrade (§4.21), each independently
landable, and each to be landed and verified *separately*, because a regression from one must never
be diagnosed alongside another's:

1. **Revisit the SDFGI shareable-format workaround** now that texture views can override `usage`.
   Prototype the narrower-usage view (dropping `StorageBinding` for the read-only reinterpreted
   view) that Phase 9 Round 21 identified; if native shareable formats now work, weigh reverting
   `RD::SUPPORTS_SHAREABLE_TEXTURE_FORMATS` to `true` on WebGPU, which deletes a WebGPU-specific
   branch in `gi.cpp` plus its decoded-storage fallbacks. Needs a live SDFGI regression check.
2. **Native 16-bit norm texture formats** (`R16`/`RG16`/`RGBA16` `Unorm`/`Snorm`) behind the
   `unorm16-texture-formats` device feature, keeping the Float-equivalent fallback as a **runtime**
   capability check. `pixel_formats_webgpu.h`'s "no upgrade path currently exists" comment is now
   stale. **Caveat that already bit once**: a native `R16_SNORM` attempt made things worse, because
   Dawn reports its sample type as `UnfilterableFloat` while the canvas SDF uses a filtering sampler.
3. **Multi-draw-indirect has no number.** The capability-gated fast path
   (`WGPUFeatureName_MultiDrawIndirect`) is functionally verified but was never measured on a
   high-indirect-draw-count scene, which is what its own acceptance criterion asked for.
4. **Subgroup capability reporting stays disabled.** The device feature is used internally by
   built-in shaders; only the user-facing capability query still reports 0. Reporting real values is
   a deliberate later follow-up.

### 2.22 Small perf items `DONE 2026-10-15`

- **`INITIAL_MEMORY` is 32 MB with `ALLOW_MEMORY_GROWTH=1`. Measured 2026-10-15: not worth changing.** Wrapping
  `WebAssembly.Memory.prototype.grow` over a 25 s load shows 9 grows for the cameraSim project (final 169 MB) and 11 for
  the heavy Forward+ scene (final 238 MB), costing **0.1 ms in total**: Chrome grows linear memory without copying. The
  `initial_memory=` SCons option already exists if a deployment still wants it; the default stays.
- **The 45 MB side module's levers are module-level** (`module_*_enabled=no`) and transport
  compression: `-Os` + thin LTO is already production, and `EXPORT_ALL=1` applies to the 1.3 MB
  *main* module, so neither is the cause. Compression is now measured: 45.3 MB → 11.9 MB gzip → 9.5 MB
  brotli, and end to end it is worth 3.5× on the whole load (§4.15). **README now says to serve compressed (2026-10-15); `webgpu_site` still does not, and none of the local servers did until
  `profile_phases.mjs --compress`. That is the cheapest load-time win available to anyone deploying
  this and it costs no engine work.
- Recorded so they are not "found" again: `_check_device_lost()`'s per-frame `EM_ASM_INT` is ~1 µs
  (0.006% of a 60 fps budget); subpass post-processing is off under `WEB_ENABLED` and costs one extra
  render pass, unfixable without input attachments; `uniform_set_create()`'s nested linear scans sit
  behind the engine's own uniform-set cache and every RD backend pays the same shape of cost.

### 2.23 Box3D remainders `OPEN`

`modules/box3d_physics` is the default 3D engine and validated against Jolt and GodotPhysics3D
(§4.6).

**`precision=double` checked 2026-10-14: it builds and it runs.** `scons platform=linuxbsd
target=editor precision=double` links clean (`BOX3D_DOUBLE_PRECISION` reaching both the module and
the vendored library through `SCsub:78`), all three Box3D objects compile, and the only warnings in
the build are GCC ABI notes from Jolt, not Box3D. Behavior checked too, not just the compile: a
headless scene dropping a sphere onto a static box settles at **y = −0.0001 under both `double` and
single precision** (Jolt, same scene and build, settles at −0.0200), so double precision changes
nothing observable. Fixture kept out of the repo: it is six lines of GDScript, and
`LIVE_REPRO_METHODOLOGY.md` is the pattern for re-making it. The feature gaps are deliberate and reported at runtime
through `Box3DDiagnostics::report_unsupported()` (soft bodies (`SoftBody3D` is inert), generic 6DOF
joints (approximated when the locked axes allow), joint motors/springs beyond hinge motors) and
closing any of them is open-ended work, not a task. Remember the approximations when comparing
against another engine: cylinders are 32-sided prisms, `WorldBoundaryShape3D` is a 2000 m box, height
maps are triangle meshes, and damping uses Box3D's formula rather than Godot's. Two-sided trimeshes
(`backface_collision`) are no longer a gap since December 2026 (§4.114).

### 2.24 Upstream contribution of the driver `OPEN`: human

A PR description was drafted long ago (§5) and the Rust dependency was removed specifically to make
upstreaming possible (§4, naga→Tint). Nothing has been offered upstream. Strategic, human-owned, and
the four-year-old proposal #6646 is still the entry point.

### 2.25 Side project: Node dedicated-server backend, not started

Evaluated 2026-10-12 against `webgpu-4.8`. **Verdict: feasible and worth building, but not as "a
geckos.io server"**. Build a Node orchestrator and transport on `node-datachannel` that presents
itself to Godot as a stock WebRTC peer (three negotiated channels, ids 1/2/3, raw payloads), keep
authoritative match simulation in headless Godot and authoritative metagame in Node. The Godot client
is then stock `WebRTCMultiplayerPeer` plus a GDScript signalling addon, so `@rpc` works unchanged on
web and native. Nothing was built or run; every claim in the retired docs was labelled *verified* /
*documented* / *inferred*, and the inferred ones need a Phase 0 spike. The week-by-week schedule and
the measured answer to "how much would a Node-side simulation buy me" are in git history (§5), and
the whole thing depends on §4.20's F3 finding. Human-scoped: weeks, and a product decision first.

### 2.26 Braced GDScript (`.gdb`): DONE, see §4.33

### 2.31 Forward+ gaps WebGPU itself cannot close `OPEN`: spec-limited; documented, each warns or degrades *(found by §4.29's sweep)*

What is left after §4.29's sweep, every one checked against the driver and the spec rather than the old notes. None is a
driver bug; each needs a WebGPU feature that does not exist yet or a renderer-side redesign. Listed with what happens today:

| gap | today on WebGPU | what would close it |
|---|---|---|
| SDFGI voxelization's image atomics (`imageAtomicOr` on the shared facing grid) | plain read-modify-write; occasional lost facing bits, measured 0.028 mean diff static, 0.025 moving | WGSL texture atomics (proposal only), or a buffer-backed grid in `sdfgi_preprocess.glsl` |
| MSAA 2x / 8x | WebGPU allows sample counts 1 and 4 only; `_clamp_sample_count()` makes every MSAA mode 4x | spec |
| Wireframe / `polygon_mode` line and point | no polygon mode in WebGPU; draws filled | a line-list index rewrite for debug draw, if anyone wants it |
| Variable rate shading, multiview (XR) | not exposed | spec |
| Sampler border colour | clamp-to-edge; the two engine readers that relied on a 0 border (contact shadows, §4.29) emulate it in GLSL | spec; user shaders with `repeat_disable` + border get edge clamp |
| `alpha_to_one` | ignored | spec |
| Separate front/back stencil compare/write masks | front-face masks used for both, `WARN_PRINT_ONCE` (ops and compare are per face) | spec |
| HDR output (`hdr_2d`, HDR swapchain) | 8-bit sRGB canvas | `GPUCanvasToneMapping` `extended` + `rgba16float` canvas, not wired |
| More than 48 sampled textures (or 8 storage textures) in one stage | arrays beyond the per-stage budget stay collapsed to element 0, with a one-time `WARN_PRINT` naming shader, set and binding | adapter limits; only a pathological custom shader hits it |
| 16-bit unorm/snorm sampling (`R16`, `RG16`, `RGBA16` unorm/snorm) | `texture-formats-tier1` makes them unfilterable on Dawn, so they stay unsupported and the engine's fallbacks are used | a filterable tier |
| FSR2 | runs through the `NO_IMAGE_ATOMICS` buffer path; edge-only diff 0.55 vs Vulkan (fp16 vs fp32 resolve) | `SUPPORTS_HALF_FLOAT` work, §2.20 |

Follow-ups from the same sweep, none of them a known breakage:

1. **Re-measure omni shadow cost.** `API_TRAIT_FORCE_OMNI_DUAL_PARABOLOID` is 0 now, so omni lights default to cube shadows
   (6 passes per light instead of 2). The 133 → 76 ms win in `webgpu_site/PERFORMANCE_AND_OPTIMIZATION.md` was measured with
   the override on; the shadow-stress scene (32 omni lights) has not been re-run. `perf_guard` and the smoketest stayed green.
   If it regresses badly, the answer is a per-project opt-in, not forcing it back for everyone.
2. **Report the `POINT_COORD` bug upstream** (human). A material that reads `POINT_COORD` without writing `POINT_SIZE` draws
   nothing on any driver without `SUPPORTS_POINT_SIZE` (D3D12 too); the fix is the three-line `#define` in both scene
   `_inc.glsl` files.
3. **Name the 4x4 depth texture in a float slot.** A `--verbose` run of the fixture logs "a 4x4 depth texture is bound where the
   shader declares a float texture" a few times per frame. 4x4 is the size of Godot's default depth placeholder, so it is
   probably harmless, but it was not traced; the message now names shader, set and binding, so one `--verbose` run answers it.
4. **No dedicated test for the lightmap and VoxelGI arrays.** `texture_array` exercises the expansion through a material; a
   scene with several lightmaps or VoxelGI probes would cover the engine's own arrays.

### 2.32 Sample playback's remaining gaps: bus effects and streaming `OPEN`. Deferred 2026-10-18 *(from §4.30)*

Web sounds default to Sample playback (`audio/general/default_playback_type.web`), which Web Audio plays outside
`AudioServer`. After §4.30 it matches `AudioServer` on everything it does, but two things it cannot do at all:
**bus effects** (reverb, EQ, compressor, and the analysis ones (capture, spectrum, record) get no data) and
**streaming** (a sample is decoded whole on its first `play()`: a hitch, and the track in memory as 32-bit floats).
`playback_type = Stream` per player is the native mixer and has neither gap. Decided 2026-10-18 to leave the defaults
alone for now and make the gaps visible instead, so they are not reported as bugs:

- export: the web export logs a warning naming every bus with enabled effects while `default_playback_type.web` is Sample;
- runtime: `AudioServer::_warn_sample_bus_effects()` warns once per bus when a Sample sound starts on a bus whose send
  chain has effects, and `AudioDriverWeb::register_sample()` warns about streams over 30 s (`LONG_SAMPLE_SECONDS`).
  On web both go to `console.warn` (WebLogger); natively they never fire. `run_e2e.mjs` requires each exactly once.

Options when this is picked up:

| approach | pros | cons |
|---|---|---|
| **Auto-route `Default`**: threaded exports resolve it to Stream everywhere; single-threaded ones to Stream only for players whose bus chain has effects or whose stream is long, with a bigger mix buffer on that path | exact native parity wherever it applies (every effect, capture/spectrum, streaming, generators); small change (one decision point, plus `AudioStreamPlaybackPolyphonic::play_stream`); explicit `playback_type` still wins | on single-threaded exports Stream mixes on the main thread: a long frame (shader compile, GC) underruns the 512-frame ring buffer and crackles, hence the bigger buffer, which adds latency (~85 ms at 4096 frames) to those sounds; a bus that gains effects after a sound started does not move it; a behaviour change for every web game |
| **Web Audio effect equivalents** on the sample bus graph | never touches the main thread; keeps Sample's latency | approximate: EQ, filters, delay, amplify, panner, distortion can come close (`BiquadFilterNode`, `DelayNode`, `WaveShaperNode`); reverb (`ConvolverNode` with a generated impulse vs Godot's Freeverb), chorus, phaser, compressor, limiter would sound different; capture/spectrum/record impossible (no data path back); a large job, and each effect needs its own parity test like `run_tests.mjs` |
| **Godot's own effect DSP in a Wasm audio worklet** (`-sAUDIO_WORKLET`) | exact effects with Sample's off-main-thread mixing | threads-only (shared memory); the effect instances would run outside `AudioServer`'s locking; the biggest job of the three |
| **Both** auto-route and Web Audio effects | Stream parity where it is safe, approximate effects elsewhere | the cost of both |

`webgpu_tests/web_audio/` is where any of these would be tested: `run_tests.mjs` for DSP against native ports,
`run_e2e.mjs` and the `audio_parity` smoketest scene for the engine.

### 2.33 MetaHuman importer: DNA rig, clothing, hair `DONE 2026-10-20`. Rig, clothing, strands, shell, simulation; open: an M1 run, wrinkle masks

Import an Epic MetaHuman DCC-style export as a rigged Godot scene (body and face rig, clothing, hair) with hair either
dynamic or baked to a mesh. **Target: 90 fps or better on an M1 MacBook and a mid-range laptop, in a WebGPU export.**
The only sample is `~/Downloads/Ava.zip`, given to the user as an example; who or what exported it is unknown, so the
importer must not depend on anything only that exporter writes.

**What an export holds** (measured on Ava, 2026-10-20):

| part | format | numbers |
|---|---|---|
| head rig + meshes | `head.dna` (DNA 2.5, `MH.6`) | 8 LODs, 870 joints (840 at LOD 0, 84 at LOD 4), **0 blend shapes**: the face is joints only; up to 12 influences per vertex; 174 GUI → 263 raw controls, 545 PSDs, 82 animated-map channels, 1 RBF solver (neck correctives); 50 meshes (head, teeth, saliva, eyes, eye shell, lashes, lacrimal edge, cartilage per LOD) |
| body rig + meshes | `body.dna` (DNA 2.8, `MHB.1`) | 4 LODs, 342 joints, 176 raw controls, 72 RBF solvers + 8 twist / 8 swing setups (correctives), body LOD 0 30,455 vertices |
| clothing | `Clothing/outfits.fbx` | one mesh skinned to the same 342-joint body skeleton, 2 used materials |
| grooms | 4 Alembic (Ogawa) files | hair 100,498 strands / 3.86 M points from 1,280 guides; fuzz 44,550 strands; eyebrows 1,915; eyelashes 787. Guide interpolation (`groom_sim_curve_a/b`, weights, per-vertex lerp) is already in the files |
| assembly | `CharacterAssemblyManifest.json`, `ExportPlan.json`, `Geometry/*.json` | components, materials (hair melanin/redness, fabric colours), groom physics parameters, and `visible_triangles` per mesh: `[face, p0, p1, p2]` in position indices; it drops ~13 k body triangles hidden under the clothes |
| maps | 38 PNGs | `Head_Normal` and `Head_SRMF` are 8192², ~256 MB of VRAM each uncompressed. SRMF = specular, roughness, metallic (0), unknown A. Wrinkle color/normal deltas (CM1-3, WM1-3) are exported but **the region masks are not**, so the 82 animated-map channels cannot be applied yet |

**DNA facts that cost time to establish:**
- DNA space is Y-up, +Z front, centimetres (`coord_sys` right/up/front): the same orientation as Godot, so only ×0.01.
- In quaternion mode (`rl4::Configuration::rotationType`), joint pose = translation `neutral + delta`, rotation
  `neutral * delta`, scale `neutral + delta`; `RigLogic::getJointVariableAttributeIndices(lod)` lists only the
  attributes that move at that LOD.
- Correctives (body RBF/twist/swing, the face's neck RBF) take the driver joint's rotation **relative to its neutral**
  as raw controls `joint.qx/qy/qz/qw` (every solver's `default` pose is the identity quaternion).
- The head DNA's root, `spine_04`, is stored in **world** space; its other 26 joints shared with the body match the
  body's local transforms. Merge by name and take shared joints from the body.
- `Geometry/*.json` `faces` are the DNA faces in position indices. Body UVs sit in UDIM tile 1002 (u ≈ 1.5) and wrap.
- Truncating to Godot's 8 influences loses on average 0.9% of a head vertex's weight (8,385 vertices are over 8),
  17.6% at worst; at 4 influences 11% on average: unusable.

**RigLogic is open source:** [OpenRigLogic](https://github.com/EpicGames/openriglogic) (MIT) is the DNA reader and
evaluator Unreal uses. Built with Emscripten 6.0.9 and timed in Node: head LOD 0 **86 µs** with SIMD (`RL_BUILD_WITH_SSE`
+ `-msse4.2`, which emulates SSE over SIMD128: `wasm_simd` alone does not turn on its vector paths), 327 µs scalar,
58 µs native; body 19 µs. The rig evaluation is ~0.1 ms of a character's frame.

**Licensing is not settled:** June 2025 coverage of MetaHuman 5.6 says characters may ship in other engines under the
Unreal Engine EULA (free below $1 M revenue, a seat license above); a 2026 blog disputes it. Read Epic's EULA text before shipping.

**Plan** (effort at Opus 5, medium):

1. **Rig, meshes, materials, clothing** (1-2 weeks): `modules/metahuman/`, `thirdparty/openriglogic/` (5.8 branch).
   - `.dna` scene importer: `head.dna` builds the whole character from its folder (body DNA, manifest, clothing,
     maps), `body.dna` the body alone. Without a manifest it still imports the DNA rigs and meshes.
   - One merged `Skeleton3D` with one shared `Skin`, so all LODs drive one render-server skeleton.
   - Authored LODs as visibility ranges; the rig follows them through `RigInstance::setLOD`.
   - 8-influence weights; hidden body triangles culled; the hidden slots (saliva, cartilage) dropped.
   - Custom skin, eye, teeth and cloth shaders.
   - Map import settings: size limit 2048 by default, VRAM compressed, normal maps flagged. They are applied through
     `reimport_append` with a generator marker, so a user's own settings are never overwritten.
   - Runtime: `MetaHumanRig`, a `SkeletonModifier3D`. Each frame it feeds driver rotations to the body correctives
     and face GUI controls to the face rig, then writes only the variable joints. Controls are properties, so
     animation tracks can key them.
   - The DNA is stored stripped of geometry, which is already baked into the meshes.
2. **Groom reader + baked hair** (~1 week): a minimal Ogawa reader (the scratch probe is ~200 lines), Z-up→Y-up,
   strand decimation, and root binding to the head surface. Eyebrows, lashes and fuzz then skin like any mesh.
   Solid-shell bake: voxelize, mesh, simplify with meshoptimizer, bake a flow map for an anisotropic highlight.
3. **Hair cards** (~1 week): cluster strands into cards and bake an atlas (albedo/alpha/depth/root-tip).
   Alpha to coverage is already wired in the driver.
4. **Dynamic strands** (1-2 weeks): simulate only the guides (~20 k particles, using the manifest's physics
   parameters), and render decimated strands as camera-facing ribbons interpolated from the guides in the vertex
   shader. Either mode can also sway through generated chain bones and `SpringBoneSimulator3D`.

Gaps to close or decide: wrinkle masks (not exported); a refit of the >8-influence face weights against sampled rig
poses if truncation shows; ARKit / Live Link control mapping (not in DNA).

**Phase 1: done 2026-10-20.** `modules/metahuman/` with OpenRigLogic vendored (`thirdparty/openriglogic/`, 5.8 branch,
one patch: `<type_traits>` for Emscripten's libc++).
- `.dna` scene importer (`editor/editor_scene_importer_metahuman.cpp`):
  - one `Skeleton3D` (1,185 bones for Ava) with one shared `Skin`;
  - every DNA LOD as visibility ranges (face 1.5/3/5/8/12/18/26 m, body 3/8/16 m, `metahuman/lods/distance_scale`);
  - top-8 renormalized weights; hidden-under-clothing triangles culled (body LOD 0 30,455 → 25,328 vertices);
  - clothing rebound from FBXDocument (the Unreal FBX skeleton is Z-up under a -90° X parent; `Root` vs DNA `root`);
  - shaders for skin, eye, wet shell, teeth (mouth darkening from teeth mask 002 R), blended procedural eyelashes and
    cloth (`editor/metahuman_shaders.h`);
  - map import settings applied once (VRAM compressed, 2048 limit, normal maps flagged and Y-inverted): the 8K head
    normal and SRMF become 5.6 MB each.
- `MetaHumanRig` (`SkeletonModifier3D`, `metahuman_rig.cpp`):
  - body correctives from driver rotations, face from `expressions/*` or `face_board/*` properties;
  - writes only the LOD's variable joints;
  - skips RigLogic when its inputs are unchanged;
  - LOD by camera distance from `head`/`pelvis`, where the meshes' visibility ranges measure from.
- `MetaHumanDNA` keeps the stripped DNA.
- Tests: `webgpu_tests/metahuman/run.sh <export.zip> [--shots] [--export]`, nine checks: structure, eye meshes on their
  joints (2.6 mm), jaw opens, an elbow bend drives the correctives.

Measured:
- **8-influence truncation**: rest pose exact; under a strong pose (jaw open + smile + blink at 1.0) mean 0.05 mm,
  max 2.7 mm, 110 of 24,049 head vertices over 1 mm. Not worth a refit yet.
- **WebGPU, baked** (1,030 shaders baked, 0 translated), Ava framed head-and-torso so every rig and mesh is at LOD 0,
  40 expressions and both arms animated, RTX 4080 SUPER, 1920x1080: **~1.1-1.4 ms/frame uncapped (700-880 fps)**.
  **GPU 0.20 ms/frame** (`gpu_time.mjs`), 32 draws, 11 passes, so the frame is main-thread CPU. Both rigs together
  add ~0.2 ms of process time (capped run, rig on 0.51 vs off 0.33 ms).
- **Download**: `index.pck` 73.6 MB (textures 2048, head scene 10.5 MB, all LODs) and `index.shaders.pck` 54 MB
  (advanced group baked for SSS).
- **Not measured: an M1 or a mid-range laptop.** By these numbers, one character has a large margin at 90 fps.

Engine fixes found on the way, all in §3:
- trap 44: `rendering_method.web` now follows the project's renderer;
- trap 45: the baker scans `.godot/imported`;
- trap 46: the export cache keys on the import's `.md5`;
- trap 47: the scene importer keeps a format importer's mesh-instance settings.

**Phases 2-4: done 2026-10-20.**

Grooms:
- `editor/metahuman_groom.cpp` reads Unreal's groom Alembic (Ogawa only, one curves object). Godot = (x, z, y)/100
  of the file: the fit against the DNA's eyelash mesh decided it (0.46 mm against 0.59 mm mirrored).
- Every curve takes the skin weights of the head vertex nearest its root (4 kept). That binds the scalp to the
  `FACIAL_*_Hair*` joints, so the hairline moves with the brows.

Representations (`editor/metahuman_hair.cpp`, `editor/metahuman_shaders.h`):
- **Strands:** camera-facing ribbons at least 2 px wide, coverage-scaled.
  - Brows and lashes are blended; the groom lashes replace the DNA cards.
  - Scalp hair is opaque: 20% of the curves at 10 points, with root darkening and an optional hashed coverage for
    projects with TAA.
  - `ALPHA` clamps `v_coverage` before `pow()` (2026-10-26, §4.41): grooms that taper to a width of exactly 0 (Ava's
    eyelashes: 1574 tip vertices) interpolate coverage to about -1e-9 beside the tips, and `pow()` of that is NaN on
    NVIDIA and lavapipe. The opaque and hashed strand variants edit the shader through `HAIR_STRANDS_ALPHA_LINE`.
    Checked by `webgpu_tests/metahuman/nan_check.gd` (in `run.sh`).
- **Skin pores, 2026-10-26 (work task 25, merged `fd53d6d657`):** the tiling pore normal was tiled at a fixed 16 repeats
  per UV unit, so pores were ~2x too large on the face and ~7x on the body, natively too (WebGPU = Vulkan to 0.0008
  levels).
  - The map: `Head_DetailNormal` = `Body_DetailNormal`, a generic 1024² micro-skin tile. The export names Unreal's
    `Micro Skin Tiling` but carries no value. Ava's body UVs are 3.4x coarser than the face's (median 1.34 against
    0.395 m of skin per UV unit).
  - The fix: the importer scales the tiling from each skin mesh's median UV density so one repeat covers 1.2 cm of skin
    (`metahuman/materials/skin_detail_size`; the map's pore marks then land at ~900 per cm², and its detail below the
    ~1 mm the 8K normal resolves). Ava: head 32.9, body 111.7. The detail fades out over the LOD 0 range (head
    0.75–1.5 m), as Unreal turns it off from face LOD 1. Also fixed: the skin shader read the RG-compressed normals'
    blue (0) as z (§3 trap 72). Cheek at 0.25 m: pore features 9.6 → 5.5 px; arm at 0.5 m: detail rms 1.71 → 0.70.
  - Ruled out by measurement: the 2048 size limit (keeps 92% of the 8K normal's mm-scale slope energy), web filtering,
    mips, `SamplerLodBias`.
  - Open: the lips get pores (Unreal's `Micro MaskA-D` region masks are not exported); the cloth shader has the same
    z pattern; the user's look on size and strength (hand-offs page `look-skin-pores`). Tracked as §2.46, with the
    WebGPU after-capture that hung.
- **Shell:** voxelized (3 mm), closed, stray pieces dropped, smoothed, surface nets, simplified to 8,000 triangles,
  flow tangents smoothed over the mesh for the anisotropic highlight.
  - It cross-fades in beyond 3 m.
  - A shadows-only copy casts the hair's shadow, so the strands cast none: the shadow pass went from 0.165 to
    0.021 ms.

Phase 3 (hair cards) was superseded: decimated real strands at that budget look better than cards would, and need
no texture-baking pipeline.

Dynamics (`metahuman_hair_simulator.cpp`):
- The simulator steps the 1,280 guides at 16 points each (Verlet, segment lengths, a shape constraint from root to
  tip, head/neck/spine/shoulder spheres) at a fixed 120 Hz.
- Each frame it uploads the offset of every guide point from where skinning puts it (RGBA16F, 32 × guides). The
  strand and shell vertex shaders follow their two guides from the groom's own interpolation (`groom_sim_*`).
- Idle hair keeps exactly its groomed shape: offsets are measured from the settled rest pose (Unreal's "gravity
  preloading" problem).
- `verify.gd` checks idle, head-turn and settle.

Measured (RTX 4080 SUPER, Chrome, 1920x1080 page, Ava at LOD 0, face, arms and head animated, all 1,142 shaders baked):
- Frame: 1.52 ms uncapped. GPU: 0.43 ms with scalp strands, 0.23 ms with the shell alone.
- Pack: `index.pck` 95 MB, `index.shaders.pck` 62 MB.
- The offset upload still lands as 20 `copyBufferToTexture` calls per frame (0.066 ms). The driver's staging split
  was not chased.
- Not measured on an M1. Scaled by compute and bandwidth (~12x), the GPU half is about 5 ms.

New §3 entries: 49 (shader define order), 50 (a projection with negative [1][1]), 51 (camera-facing geometry in a
shadow pass), 52 (a step-size-dependent rest pose).

### 2.34 Ray and path tracing on WebGPU Forward+ `MEASURED 2026-10-23`: software-only by necessity; desktop passes the gate 3–4×, the phone is 100× slower: desktop-only feature, Tier A next

**Design document: `webgpu_site/RAY_TRACING_DESIGN.md`**. The full design (acceleration-structure layer, traversal include, shading at a hit without bindless, lights, frame integration, denoising, platform gating, the tiers with costs and acceptance tests) and **the full path tracer, designed and saved for later consideration** (its §7: wavefront scheduler, BSDFs, NEE, Movie Maker integration, projected cost). This entry keeps the research trail, the measurements and the status.

**The constraint that shapes everything: WebGPU has no hardware ray tracing, and none is coming soon.** The spec issue
([gpuweb #535](https://github.com/gpuweb/gpuweb/issues/535)) sits at "Milestone 4+" with no date; the Chrome lead's position
(Oct 2025) is that Dawn has nothing, that it cannot come through browser extensions, and that bindless resources are a
prerequisite that is itself years out. WGSL has no `rayQuery`, no acceleration-structure binding type, no RT pipeline
stages. So on this target "ray tracing" can only mean **compute-shader traversal of an acceleration structure we build
ourselves, in storage buffers**: the same thing Unity's TrueTrace, WebRTX and every WebGPU path-tracer demo do. That is
not only a limitation: the same code runs on Metal and D3D12 (where upstream has no RT implementation either) and on
GPUs without RT cores, so a software path is the only one that makes an RT feature available on every Godot backend.

**Upstream state (the 4.8 base of this branch).** `RenderingDevice` has a full hardware RT API since PR #99119 (merged
2026-01-27, fixes in #122051 / #123093 through Oct 2026): `blas_create` / `tlas_create` /
`acceleration_structure_instance_write`, `command_build_blas` / `command_build_tlas`, RT pipelines with raygen / miss /
closest-hit / any-hit / intersection stages, shader binding tables, `raytracing_list_*`, two feature bits
(`SUPPORTS_RAYTRACING_PIPELINE`, `SUPPORTS_RAY_QUERY`). **Only Vulkan implements it, and no Godot renderer uses it**: a
grep of `servers/`, `modules/` and `scene/` finds the API's only client to be `ShaderRD`'s stage plumbing. Open upstream
items: BLAS refit/compaction missing, the ray-query flag cannot be enabled at device creation, push constants arrive as
zeros in raygen on NVIDIA. Around it: NVIDIA's `nvidia-pt-dlss` fork (GDC 2026) replaces rasterisation with full path
tracing plus DLSS Ray Reconstruction, NVIDIA Vulkan only; a student project did hybrid RT reflections through an RT
pipeline from a Forward+ depth/normal reconstruction; Calinou's assessment is that without bindless, RT shadows and AO are
feasible in Godot and reflections/GI are not yet. **This driver** returns `false` for both feature bits and every RT entry
point is an `ERR_FAIL` stub (`rendering_device_driver_webgpu.cpp:3676`), which `RenderingDevice` guards against anyway.

**What the engine already has that is software ray tracing**, i.e. prior art inside this tree:

| what | where | shape | on web? |
|---|---|---|---|
| lightmapper | `modules/lightmapper_rd/lm_compute.glsl` `trace_ray()` | uniform grid (`grid` texture → cluster list → clusters of `CLUSTER_SIZE` triangles with cluster AABBs), CPU-built in `_create_acceleration_structures()`; closest-hit and any-hit; hit albedo/emission from a UV2 atlas `texture2DArray`: its answer to "materials at the hit point without bindless" | **no**: editor-only module (`config.py`: `env.editor_build`), so not in the template, not in the precompile list, not in the corpus |
| SDFGI | `environment/gi.cpp`, `sdfgi_*.glsl` | ray-marching a signed distance field in cascades | yes, at parity (§4.29) |
| VoxelGI | `voxel_gi*.glsl` | cone tracing a voxel octree | yes, at parity |
| contact shadows | `_process_sscs` → `sscs_buffer` (set 1 binding 37), `min()`ed into the directional shadow term in `scene_forward_clustered.glsl:2655` | screen-space depth ray march | yes |

So GI by ray marching exists; what does not exist anywhere in the runtime is **triangle-accurate ray tracing**.

**What is feasible, in order of value per effort.** Every tier shares one acceleration-structure layer (below).

- **Tier A: RT shadows and RT AO (geometry only).** Needs no material at the hit, except alpha-tested surfaces
  (treat as opaque first; an alpha-mask atlas later). Integration is small: a compute pass in `_pre_opaque_render` after
  the depth prepass, which already produces depth and `normal_roughness` for SSAO/SSIL/SSR. **RT AO writes the SSAO
  texture** (`RB_SCOPE_SSAO`/`RB_FINAL`, sampled as `ao_buffer` set 1 binding 27): zero change to the scene shader.
  **RT directional shadows write a screen-space mask** consumed exactly where `sscs_buffer` is today (one more
  `min()` into `shadow`, or a replacement for the shadow-map lookup when the mask covers the pixel); omni/spot RT shadows
  are the same mask with a layer per light, like `sscs_index`. Soft shadows: N rays toward the light's disc with a
  temporal blue-noise sequence and the TAA/temporal reprojection the renderer already has. Value: pixel-exact contact
  without PCF/bias artifacts, no shadow-atlas passes for the lights that use it (6 passes per omni light today, §2.31
  follow-up 1).
- **Tier B: RT reflections replacing SSR** (post-opaque, writes `RB_SCOPE_SSR`, sampled as `ssr_buffer` binding 35).
  Needs shading at the hit: the realistic answer is a hybrid. Reproject the hit into the current frame's colour where it is
  on screen (what SSR does), and otherwise a coarse surface cache (lightmap/UV2 atlas as the lightmapper does, or
  reflection-probe/SDFGI radiance at the hit) rather than evaluating materials. Scope: large; the cache is most of it.
- **Tier C: path-traced GI** (1 spp ReSTIR-GI style, denoised, as an alternative to SDFGI). Research-grade: the denoiser
  (SVGF or a temporal/spatial pair) is more work than the tracing. The probe decides whether even 1 spp fits.
- **Tier D: a progressive reference path tracer** (Movie Maker / stills, no frame budget). A *generic* Godot path tracer
  is a bindless problem: every material is its own shader, which a compute kernel cannot evaluate at a hit. The feasible
  subset is StandardMaterial3D-like materials with their textures in an atlas or in texture arrays within the 48-per-stage
  budget (§2.31). Honest scope: a reference mode for standard materials, not for arbitrary shader code.

**The acceleration-structure layer (shared):**

- **BLAS per mesh surface**, a binned-SAH BVH2 (BVH4 / compressed wide BVH later if the probe shows traversal-bound)
  built on the CPU: `MeshStorage` keeps the CPU `SurfaceData` (`mesh_get_surface()`), so positions are there without a
  readback (the readback would be §3 trap 54 all over again). Build cost: the JS probe builds 190 k triangles in 200 ms;
  C++ is several times faster and it can run on a worker in threaded builds; better still, **bake at export** next to the
  WGSL (`ShaderBakerExportPlugin` pattern, §4.23) and ship the trees in the pack.
- **TLAS per frame** over the culled `RenderGeometryInstance` list (transform, BLAS id, flags/mask, material id), CPU-built
  (thousands of instances, well under a millisecond) and uploaded as a storage buffer; two-level traversal in GLSL
  (instance → object-space ray → BLAS). MultiMesh/particles are instances; their transform buffers are already storage.
- **Skinned / blend-shaped meshes:** `skeleton.glsl` already writes skinned vertices to a storage-usage vertex buffer per
  frame; a compute refit (leaf AABBs from the skinned vertices, then bottom-up by level) keeps the BLAS valid. Rebuild
  small ones outright.
- **Where it lives:** a driver-agnostic `RendererRD` effect (next to `environment/gi.*` and `effects/ss_effects.*`) with a
  shared `rt_trace_inc.glsl`, so it also runs natively (and so the Forward+ parity harness can compare web against
  native: RT features have no native Vulkan *reference* otherwise; their truth is a many-spp brute-force render of the
  same fixture). **Rejected for now:** implementing upstream's acceleration-structure API inside the WebGPU driver and
  lowering GLSL `rayQueryEXT` to a traversal in a SPIR-V pass. It would let future upstream ray-query shaders run
  unchanged, but Tint has no ray-query ops, so it is a DXR-fallback-layer-sized project, and upstream has no such
  shaders yet. Revisit if they appear.
- **WebGPU-specific constraints, all survivable:** no bindless → one node buffer and one triangle buffer for the whole
  scene (Chrome exposes the adapter's `maxStorageBufferBindingSize`, which `engine.js` already requests; swiftshader
  reports 1 GiB, the default is 128 MiB); 10 storage buffers per stage on Chrome; no 64-bit atomics (no LBVH Morton
  sorts with 64-bit keys: use 32-bit or the CPU); subgroups are available (Chrome 134+) for compaction later; a
  `array<u32, 48>` function-scope traversal stack and the data-dependent loop compile and run through Tint (probe); the
  output textures must be storage-capable formats, which the SSAO path already handles for `R8_UNORM`.

**Budget arithmetic** (to fill in with the real-GPU probe): 1080p is 2.07 M pixels, so a kernel at *N* Mrays/s costs
2074 / *N* ms. A 60 fps frame has 16.7 ms and a hybrid effect can take 3–5 ms of it, so a full-resolution one-ray-per-pixel
effect needs **400–700 Mrays/s** of its ray type, a half-resolution one with temporal accumulation a quarter of that. Rough
expectation for a well-written BVH2 in WGSL on the 4080 SUPER: hundreds of Mrays/s to low Grays/s coherent, a few hundred
Mrays/s incoherent (software traversal is typically 4–8× behind the RT cores). Mobile (Razr 60, Adreno) will be one to two
orders of magnitude lower, which is why any RT feature is a per-project opt-in with a quality ladder, never a default.

**The probe: `webgpu_tests/raytracing_probe/` (`node run_probe.mjs`, README there).** Standalone page: deterministic
procedural scene (ground + tessellated spheres and boxes to a requested triangle count), binned-SAH BVH2 in JavaScript,
one WGSL compute shader with `primary` (coherent, closest hit), `shadow` (to a point light, any hit) and `bounce`
(cosine hemisphere from each hit, closest hit) entry points, each timed over 20 dispatches with GPU timestamp queries;
prints Mrays/s, hit fractions, traversal steps, BVH build time and depth, the adapter's features and the limits that bound
a software tracer, and draws the result so a broken traversal is visible. **It is also a correctness test**: a grid of 66
primary rays is re-traced on the CPU by brute force over every triangle in double precision and must agree with the GPU
traversal (it does, to 1.4e-5), the hit, occlusion and bounce-hit fractions must be the ones the fixed camera gives, and
the BVH depth must fit the 48-entry stack; the runner exits 0/1 on the checks and 2 when a real-GPU run landed on the
fallback adapter. It launches the system Chrome headed with the real-GPU flags (§3 "Measurement traps"); `--software`
runs swiftshader at 320×180, which proves the kernels and nothing about hardware; `--url-only --port 8099` serves it for
a browser you already have up or for the phone (`adb reverse tcp:8099 tcp:8099`, then the printed `http://localhost:8099/...`
URL in Chrome on the Razr 60; the result is on the page itself).

| run | adapter | triangles | BVH build | primary | shadow | bounce | 1 spp frame |
|---|---|---|---|---|---|---|---|
| 2026-10-23, `--software`, 320×180, 12/12 checks | swiftshader (fallback) | 18 k | 37 ms | 6.0 Mrays/s, 11.7 steps | 3.8 Mrays/s, 26 % occluded | 2.9 Mrays/s, 23 % hit | 31 ms |
| 2026-10-23, `--software`, 640×360, 66/66 rays = brute force | swiftshader | 190 k, depth 21 | 200 ms | 3.9 Mrays/s, 15.4 steps | 3.0 Mrays/s | 2.1 Mrays/s, 21 steps | 172 ms |
| **2026-10-23, real GPU, 1920×1080, 20 dispatches, 12/12 checks** | **RTX 4080 SUPER** (Chrome/Dawn/Vulkan; subgroups 32, `shader-f16`, 16 storage buffers/stage, 2 GiB binding) | 93 k, depth 20, 6 MB | 101 ms (JS) | **0.39 ms, 5.3 Grays/s**, 14.4 steps | **0.24 ms, 5.4 Grays/s** (1.27 M rays), 25 % occluded | **0.54 ms, 2.3 Grays/s**, 30 % hit, 19.4 steps | **1.17 ms** |
| same | same | 945 k, depth 23, 60 MB | 749 ms (JS) | **0.55 ms, 3.7 Grays/s**, 16.9 steps | **0.33 ms, 3.8 Grays/s** | **0.67 ms, 1.9 Grays/s**, 35 % hit, 23.8 steps | **1.55 ms** |
| **2026-10-23, Razr 60, 1280×720, 10 dispatches, 6/6 checks** | **Mali-G615 MC2** (Chrome 155, `arm / valhall`; subgroups 16, `shader-f16`, 16 storage buffers/stage), screen on, tab in front | 93 k, depth 20 | 177 ms (JS) | **20.7 ms, 45 Mrays/s**, 14.4 steps | **14.3 ms, 40 Mrays/s** (0.57 M rays), 25 % occluded | **29.6 ms, 19 Mrays/s**, 30 % hit | **64.6 ms** |

The software rows prove the kernels and the picture (correct spheres, boxes, blocked shadow rays, sky), nothing about
hardware. **The desktop rows are the decision**: GPU timestamps and wall clock agree to within the 50–100 µs submit
overhead, the traversal matched brute force on every sampled ray, and the GPU was idle (4 %) during the run. The gate below
asked for 300 Mrays/s incoherent for half-resolution Tier A and 600 for full resolution; the 4080 SUPER delivers **1.9–2.3
Grays/s incoherent** and **3.7–5.3 Grays/s coherent**, so one full-resolution primary + shadow + bounce sample per pixel
costs 1.2–1.6 ms of a 16.7 ms frame. **The phone is a different world: 19 Mrays/s incoherent, 40–45 coherent, a hundred
times less**. One 720p bounce ray per pixel is 30 ms on its own, and even quarter-resolution AO (230 k rays) would be
12 ms, so no RT effect fits a mobile frame on this class of GPU. The traversal was correct on both (every sampled ray
matched brute force), so the gap is hardware, not a translation problem. Read the desktop rows with three discounts: the scene is geometry only (no material fetch, no alpha
test, no TLAS instance transform (expect ~1.5× for a two-level traversal); it is cache-friendly (60 MB of BVH and triangles
sits in the AD103's 64 MB L2, a game scene with textures in flight will miss more) expect 2–3× in a real frame); and the
guess above ("a few hundred Mrays/s incoherent") was 5–10× too pessimistic, which says the WGSL→SPIR-V→NVIDIA path adds
no measurable penalty to a plain stack traversal. Even with every discount, **Tier A fits at full resolution on this class
of GPU with room for several rays per pixel, and Tier C's *tracing* at 1 spp fits (the denoiser is then the cost).**
The phone row settles the defaults: **RT is a desktop-class feature. A per-project opt-in that the engine turns off (or
falls back to SSAO/shadow maps) when the adapter is mobile-class**, which the adapter info the shell already reads
(`arm`/`qualcomm` vendors) or a first-frame throughput check can decide at startup.

**Next steps, in order:**
1. **Measure.** **Done 2026-10-23 on both.** Desktop: the gate (≥ 300 Mrays/s incoherent for half-resolution Tier A,
   ≥ 600 for full) is passed 3–4× over. Phone (`node run_probe_phone.mjs`, which drives the device's Chrome over adb +
   CDP): 19 Mrays/s incoherent, far under the ~100 that would have allowed a mobile mode: RT stays desktop-only.
2. **If viable, prototype Tier A engine-side**, behind a project setting (`rendering/raytracing/*`, default off): RT AO
   first (writes the SSAO texture, no scene-shader change, so the existing SSAO fixture in the Forward+ matrix exercises
   it), then directional RT shadows through the `sscs_buffer` path. BLAS at load from the CPU surface data, TLAS per frame,
   skinned meshes excluded until refit exists. Truth for tests: a many-spp render of the same fixture, not native Vulkan.
3. **BVH infrastructure proper**: export-time bake, GPU refit, BVH4 if traversal-bound.
4. Tiers B–D only on the numbers from step 1.

Effort: Tier A prototype 2–3 weeks, of which the acceleration-structure layer is about one; Tier B another 2–3; Tier C
open-ended; Tier D 2 weeks for the standard-material subset once the layer exists.

### 2.35 SPIRV-Cross's WGSL backend instead of Tint `DONE 2026-10-25` → §4.36: swapped; Tint deleted

**Closed 2026-10-25.** The swap ran as tasks 00–19 on a work board (`webgpu_notes/work/`, retired with it) and ended
with Tint deleted; results, numbers and what each task changed are in §4.36, follow-ups in §2.38–2.44. The
evaluation below is kept as written, since it is what the decision was made on.


**What it is.** [Ludicon/spirv-cross-wgsl](https://github.com/Ludicon/spirv-cross-wgsl) (Ignacio Castaño) is
KhronosGroup/SPIRV-Cross plus one backend, `spirv_wgsl.{hpp,cpp}` (4,640 lines, `CompilerWGSL : CompilerGLSL`), on a
`wgsl` branch that merges upstream automatically. First commit 2026-10-02; one author; 165 reference shaders under
`shaders-wgsl/`, its output checked with Tint in its CI; Apache-2.0 OR MIT. It emits spec constants as `@id(N) override`,
splits combined image samplers (sampler at `binding + 16`, or Tint's layout with `--wgsl-resolve-binding-conflicts`),
turns push-constant blocks into a uniform buffer at a chosen group/binding, adds `diagnostic(off, derivative_uniformity)`
when implicit derivatives are used, and has a warning channel for lossy translations (non-finite constants, depth compare
at non-zero LOD, bias outside fragment, weak compare-exchange, ignored builtins such as `gl_PointSize`). It throws on what
WGSL cannot express: arrays of textures/samplers/buffers, 16-bit integers, geometry/tessellation, image atomics, etc.
**We already vendor SPIRV-Cross** (`thirdparty/spirv-cross`, for Metal), so adopting it is the WGSL files plus a version
bump, not a new dependency.

**Measured 2026-10-25 on the 276 variants `wgsl_precompile.py` builds** (81 shader files; `webgpu_tests/spirv_cross_eval/`,
`./run.sh <out> <spirv-cross>` reproduces all of it; Chrome on the 4080 SUPER, every optional feature enabled):

| | Tint (current) | spirv-cross, raw glslang SPIR-V | spirv-cross after `run_pipeline()` |
|---|---|---|---|
| converted | 276/276 | 195/276: 79 "Arrays of textures and samplers are not supported", 1 subgroup op, 1 storage format | **276/276** |
| valid in Chrome | 276/276 | 107/195: 86 duplicate bindings (combined-sampler split at the default offset) | **275/276** |
| bindings + kinds + override ids equal to Tint's | — | — | **276/276** |
| WGSL bytes, all variants | 6,287,157 | — | 6,686,228 (+6%) |
| biggest variant (Forward+ colour uber, lightmap+motion+sepspec frag, 288 KB SPIR-V) | 0.43 s | — | 0.035 s |
| whole corpus, one process per module | 8.8 s | — | 1.7 s |

- **It replaces Tint, not our passes.** Raw glslang output fails on exactly what `spirv_preprocess` exists for
  (texture arrays → `expand_binding_arrays`); after the passes it accepts everything, and the interface comparison is
  what makes it a drop-in: the driver's bind-group layouts and pipeline constants come out the same.
- **The one invalid shader** is `effects/fsr2/fsr2_compute_luminance_pyramid_pass.glsl` (`no_image_atomics`, comp):
  "`workgroupBarrier` must only be called from uniform control flow", reached through `SpdDownsampleNextFour` from
  `SpdDownsample`. Barrier uniformity has no diagnostic switch; Tint's structurization of the same SPIR-V passes, so the
  difference is in how SPIRV-Cross emits that control flow.
- **The Tint times include running our passes a second time** on already-preprocessed input; `perf` is not permitted
  on this machine (`perf_event_paranoid=4`), so the Tint-only share was not separated. The ~10× is an upper bound.
  It matters less than it looks: baked exports translate nothing at runtime (`baked 747 / translated 0`, §4.23), and the
  cold export's whole Tint stage is 1.8 s of 7.8 s.
- **Size is estimated, not measured.** Tint is 11.5 MB of 202.5 MB of web-template objects (5.6%); natively its objects
  are 18.5 MB against ~4.2 MB for SPIRV-Cross core + GLSL + WGSL. The web wasm has no name section, so the saving in
  `godot.wasm` is unknown until a template is built without Tint. Tint is also 384 translation units in every one of the
  eight web variants `build-linux.sh` builds.
- **Validation is not parity.** Nothing above renders anything. Tint's WGSL is what `run_forward_plus.mjs --parity`
  (71/71, §4.29) has been judged on.

**Value, in order.** (1) A fallback when Tint aborts (`TINT_UNIMPLEMENTED` on `sewer-shift`, §4.27): cheap, the library is
already here. (2) A second converter in `shader_corpus`: the interface comparison catches Tint and pass regressions.
(3) A full replacement: smaller wasm, shorter web builds, no Tint patches to carry. Only behind Forward+ `--parity`
and a GPU-time comparison.

**Decision 2026-10-25 (user): do the full swap**, patching SPIRV-Cross locally as needed (never upstreamed), until
Forward+ is back at parity with Vulkan. The tree before it is tagged `pre-SPIR-V-Cross`.

### 2.36 Web export asks for performance, a screen that stays on, and its orientation `DONE 2026-10-25` → §4.37

**Closed 2026-10-25** (work task 19, merged `6d8a3e6dc0`): Wake Lock, `html/orientation`, fullscreen on the first tap,
high-performance on every adapter request. What was built and how it was checked: §4.37. The request and the survey
below are as written before the work.


**Ask (user, 2026-10-25):** the web export template should signal that it wants performance mode, that the screen should
stay awake, and that it prefers the orientation set in the export panel, adding a portrait/landscape export option if
there is none.

**What exists today (checked 2026-10-25):**
- *Performance:* the WebGPU adapter is already requested with `powerPreference: 'high-performance'`
  (`platform/web/js/engine/engine.js`, and the render thread's own adapter in `display_server_web.cpp`). Nothing else
  is signalled. The web has no general "performance mode" API: `powerPreference` is a hint the browser may ignore (it
  matters on dual-GPU laptops and some phones), and the Compute Pressure API only reports, it cannot request.
- *Screen awake:* nothing. `DisplayServerWeb::screen_set_keep_on()` is an empty override and `FEATURE_KEEP_SCREEN_ON`
  is commented out in `has_feature()`, so the project setting `display/window/energy_saving/keep_screen_on` (default
  true) does nothing on the web. The Screen Wake Lock API (`navigator.wakeLock.request('screen')`, secure context,
  Chrome/Edge/Safari 16.4+/Firefox 126+) does it; the lock is released whenever the page is hidden and must be
  requested again on `visibilitychange`.
- *Orientation:* the export option `progressive_web_app/orientation` (Any / Landscape / Portrait) exists, but it is
  written only into the PWA manifest, so it applies only to an installed PWA. `FEATURE_ORIENTATION` is commented out
  and `screen_set_orientation()` is not implemented, so `display/window/handheld/orientation` is ignored on the web.
  `screen.orientation.lock()` works on Chrome for Android only in fullscreen (or an installed PWA) and rejects
  elsewhere; desktop browsers reject it. Side bug in the same code: `CLAMP(orientation, 0, 3)` indexes a 3-entry array
  (and `display` is clamped to 4 for a 4-entry one), so an out-of-range preset value reads past the end.

**Plan:**
1. Keep-awake: implement `screen_set_keep_on()` with the Wake Lock API in `library_godot_display.js`, re-acquire on
   `visibilitychange`, apply the project setting at startup, report `FEATURE_KEEP_SCREEN_ON`. Fail quietly
   (`print_verbose`) where the API is missing.
2. Orientation: a non-PWA export option (e.g. `html/orientation`: Project Setting / Any / Landscape / Portrait,
   default follows `display/window/handheld/orientation`), passed in `GODOT_CONFIG`. The shell calls
   `screen.orientation.lock()` when it enters fullscreen (the only time Chrome for Android allows it) and, while the
   device is held the other way and the lock is unavailable, may show a "rotate your device" hint. Implement
   `screen_set_orientation()` / `FEATURE_ORIENTATION` on top of the same code. Keep the PWA option, or make it default
   to the new one, so there is one place to set it; fix the clamp bug.
3. Performance: keep `powerPreference: 'high-performance'`, make sure every adapter request uses it (the shells in
   `misc/dist/html/`, the render thread, the editor), and document that the web offers no stronger signal. Check on the
   Razr 60 whether Chrome's behaviour differs (§2.9 recipe).

**Test:** the Razr 60 over adb (keep-awake: screen does not dim past the system timeout while running; orientation:
fullscreen locks to the export setting), desktop Chrome and Firefox (no errors where the APIs are missing or reject).

### 2.37 Record each render pass in wasm memory, replay it in one JS call `OPEN`: prioritised by the user 2026-10-25

**Why.** Every WebGPU call from the driver is a wasm→JS crossing into emdawnwebgpu's glue (one `getJsObject` table
lookup, then the browser method). Measured 2026-10-16 (§2.30, `cpu_steady.mjs` capped, heavy_i / 3D platformer): main
thread 1.99 / 1.31 ms per frame, of which engine wasm 60% / 54%, browser WebGPU methods 21% / 12%, **Emscripten glue
0.19 / 0.10 ms (10% / 8%)**. A faster glue table was tried and lost (§2.30 option 3), and replacing emdawnwebgpu with
another binding (juj's wasm_webgpu, evaluated 2026-10-25) keeps the same per-call shape while giving up the `webgpu.h`
API native Dawn shares, so the remaining lever at this layer is fewer crossings: record a render pass's commands
(`setPipeline`, `setBindGroup`, `setVertexBuffer`, `setIndexBuffer`, `draw*`, `setViewport`, `setScissorRect`, ...) into
a flat buffer in wasm memory and replay the whole pass from one JS function with direct references to the GPU objects.
Ceiling on desktop heavy_i: ~0.15 ms/frame (~7% of main-thread CPU); on phones each crossing costs several times more
(the May 2026 IPC arc measured crossings at 20–45% of mobile frame time before the per-call optimisations), so the Razr
60 is where it should pay most and where it must be measured.

**Prior design.** `webgpu_notes/COMMAND_STREAM_RECORDER_PERF_OPTIM.md` (read it with
`git show bb79e0122f^:webgpu_notes/COMMAND_STREAM_RECORDER_PERF_OPTIM.md`), Approach 2 "Godot-level JS batch replay",
designed 2026-05-04 and not built because the per-call work of §4.21 closed the gap first. The same doc weighs render
bundles, indirect draws and custom bindings; the decision then was command buffering only.

**Plan.**
1. Measure first on the current tree: `cpu_steady.mjs` on heavy_i and the platformer (desktop, capped) and the Razr 60
   (§2.9 recipe), glue and WebGPU-method self time per frame, so the result has a baseline.
2. Recorder in `rendering_device_driver_webgpu.cpp`: render-pass commands append fixed-size records to a per-pass wasm
   buffer; `command_end_render_pass()` (and any command that must not be reordered against it) flushes with one
   `EM_JS` call. The JS side resolves handles once per object through emdawnwebgpu's table (or a parallel array the
   driver fills at object creation), and calls the `GPURenderPassEncoder` methods in a tight loop. Compute passes
   second, only if the measurement says they matter.
3. Keep the direct path behind a switch for A/B and as a fallback; the recorder must be bit-identical in output
   (Forward+ `--parity`, the scene smoketest and `perf_guard` budgets unchanged) and no slower anywhere.
4. The render thread (§2.5) has its own device and encoders: the replay runs on whichever thread owns the pass.

**Done when** the Razr 60 and desktop numbers show the main-thread saving, parity is unchanged, and `perf_guard` passes.
Effort: ~2–4 sessions.

### 2.38 Converter smoke check and stored references out of the work board `DONE 2026-10-28` → §4.75; the CI half → §2.54 *(from §4.36)*

The one check that the converter still produces what the driver expects without rendering anything is
`webgpu_notes/work/smoke.sh`: it builds `wgsl_convert_cli`, converts every engine variant `wgsl_precompile.py` builds,
compares bindings, kinds and override ids with `webgpu_tests/spirv_cross_eval/interface_reference.json`, runs
`webgpu_tests/wgsl_text_scan/run_tests.sh` against `scan_reference.txt`, and compiles every module in Chrome. It lives in
the swap's work board, which is being retired, and `wgsl_text_scan/run_tests.sh` takes a smoke run directory as input,
so the text-scan tier has no producer outside the board. Nothing in `local_ci.sh` or CI runs either.

**Do:** move `smoke.sh` and `smoke_expected_invalid.txt` to `webgpu_tests/spirv_cross_eval/` (or a `converter_smoke/`
tier), drop its board-only parts (leases), point `compare_interface.py`'s and `run_tests.sh`'s comments and the
CLAUDE.md Testing block at it, and add it to `local_ci.sh --quick` (no GPU: Chrome compiles WGSL on any adapter). Also
watch the first GitHub run after the swap: work/9 changed matrix keys (`wgsl-cli`), the artifact name
(`wgsl-convert-cli`) and the cache keys of every workflow without a CI run (§4.36). Effort ~0.5 session.

### 2.39 The baked Forward+ fixture still converts ~97 stages at load `OPEN`: pre-existing, every converter *(from §4.36)*

`run_forward_plus.mjs --baked` ends in RESULT FAIL on its bake gate (`translated <= 80`) with every converter, Tint
before the swap included: 8 Forward+ scene-shader groups (×12 stages) and one particles stage are converted at runtime,
because the baker never sees those versions. Parity itself is 87/87 (71/71 when this was written), so this is load time, not correctness, but the
gate being red means the tier cannot catch a real baking regression. Start from the fixture's `--verbose` "Shader cache
miss for ..." lines against the export's "Shader baker: baking ..." fingerprints (§3 traps 40, 45, 49 are the three
earlier causes of the same symptom). Effort ~1 session, needs the GPU.

**2026-10-26:** the matrix grew to 82 arms (work/21), whose new materials and shaders are built in GDScript at run
time and so can never be baked; translated rose to ~117 and the gate's ceiling was raised to 130 to keep it green. That
makes the gate looser, not this item fixed: the ~97 engine stages above are still inside the 117. Fixing this item
should bring the ceiling back down to the GDScript-built count plus a margin.

*2026-10-26:* the bake gate's ceiling is 150 (`run_forward_plus.mjs` `TRANSLATED_CEILING`): 117 with the work/21 arms, 133 once work task 26's `dof_nan` arm added a GDScript-built NaN material, which the bake cannot see. A broken bake translates ~440, so the gate still catches it.

### 2.40 SDFGI differs from native in Firefox only `OPEN` *(from §4.36)*

In Firefox desktop (Linux, wgpu on Vulkan) `sdfgi` and `sdfgi_camera_move` are 0.277 from native Vulkan (tolerance
0.08), with Tint-converted and SPIRV-Cross-converted exports alike; Chrome passes the same exports. The difference is
subtle by eye. Frames: `webgpu_notes/work/results/11-firefox/sdfgi_frames/` (in git history once the board is gone).
Some SDFGI pass behaves differently on Firefox/wgpu. Bisect by swapping single modules' WGSL
(`gpu_time.mjs --replace-wgsl`, if it runs under `--browser firefox`) or by disabling SDFGI's passes one at a time, and compare with naga's
own translation of the module. Effort ~1 session, needs the GPU and Firefox (`scene_smoketest/firefox_prefs.mjs`).

### 2.41 Subsurface scattering on the Razr 60 is 11.1 from desktop Vulkan `OPEN`: pre-existing *(from §4.36, §2.9)*

fp_check's `subsurface_scattering_1` on the phone (Mali-G615, Chrome) is 11.1 mean abs diff from desktop Vulkan with
both Tint and SPIRV-Cross, while desktop WebGPU passes; every other look matches. Not the swap. Compare with an Android
Vulkan render if one can be made, then bisect on device by swapping WGSL modules (`phone_bench.mjs --swap-wgsl`, the
method that found patch 0019's zero-trip loop, §3 trap 58). Effort ~1 session, needs the phone lease.

### 2.42 FSR2 accumulate and scene set 1 binding 24 get the blank depth fallback `DONE 2026-10-28` → §4.74 *(from §4.36)*

With `--verbose`, every frame logs `'Fsr2AccumulatePassShaderRD:1' set 1 binding 5: a 320x180 depth texture is bound
where the shader declares a float texture`: FSR2's accumulate pass reads `r_input_depth` as a float texture, so the
driver substitutes the blank fallback (§3 trap 29). It is read only to derive motion vectors where there are none
(`GODOT_DERIVE_INVALID_MOTION_VECTORS`, i.e. the sky), and a fallback reading 0 is the sky's reversed-Z depth, so the
fixture shows nothing. `SceneForwardClusteredShaderRD` set 1 binding 24 logs the same (a 4x4 depth texture; it is §2.31's
"trace the 4x4 depth placeholder message"). Check FSR2 with the camera moving and the sky in view; if it differs, make
the binding a depth texture by name (`*_depth*`) or teach the reclassifier its use. Effort ~0.5 session, needs the GPU.

### 2.43 Audit swizzled texture views `DONE 2026-10-28` → §4.73 *(from §4.36, §3 trap 55)*

WebGPU texture views have no component swizzle, and `RenderingDeviceDriverWebGPU` stores a view's swizzle without
applying it, with no warning. FSR2's reactive mask was such a view and read the wrong channel for months (amd-fsr2 patch
0005). Find every other non-identity swizzle that reaches the driver: `texture_storage.cpp` builds views from
`ret_format.swizzle_*` for image formats such as L8/LA8 (some are already converted to RGBA up front, §3 trap 17), and
`RenderSceneBuffersRD`'s `alpha_only_view` exists for MetalFX. For each, either convert the data, do the swizzle in the
shader, or have the driver warn once when it drops one. Effort ~0.5–1 session.

### 2.44 `run_spec_ops.sh`'s `op_FConvert_f32` probe is invalid SPIR-V `DONE 2026-10-28` → §4.72 *(from §4.36)*

`webgpu_tests/spirv_cross_eval/spec_op_probes.py` builds `op_FConvert_f32` as an FConvert to the same width, which the
validator rejects ("Expected component type of Value to be different"). Since `run_pipeline()` validates its input
(§4.36), the probe's legacy (frozen) path is rejected, so `run_spec_ops.sh` should report it as a new failure. Run it
once (needs the GPU), then drop the probe or list it as expected. Effort <0.5 session.

### 2.45 Occlusion culling on the web: the raycast module (Embree) in web templates `DONE 2026-10-26` → §4.38

**Closed 2026-10-26** (work task 22, merged `b13c7bee24`; default decided in `508f4ed3b2`). Moved whole to §4.38.

### 2.46 MetaHuman skin follow-ups after the pore fix `OPEN` *(from §2.33, work task 25)*

Task 25 (merged `fd53d6d657`) fixed the pore scale (§2.33's 2026-10-26 bullet). Left open:

- **The cloth shader reads blue as z** (§3 trap 72): `modules/metahuman/editor/metahuman_shaders.h`'s cloth fragment
  takes `texture(normal_map, UV).rgb * 2.0 - 1.0` and the same for `micro_normal_map`, so z is -1 on RG-imported
  normal maps, as the skin shader's was. Rebuild z from xy as the skin shader now does. Natively visible too; check
  with `webgpu_tests/metahuman/run.sh --shots` after a fresh import (§3 trap 71).
- **The lips get pores:** Unreal masks the micro detail by region (`Micro MaskA`-`D`), which the export does not carry.
  The SRMF alpha (black on lips and eyelids) looks like a fuzz mask and was deliberately not used. Needs a mask source.
- **The WebGPU "after" capture never ran:** `webgpu_notes/work/results/25-metahuman-skin-coarse/capture_web.mjs` on
  worker 25's `web_after` export hung before its first SHOT twice, even with 10 minutes. The "before" pair matched
  Vulkan (WebGPU = Vulkan to 0.0008 levels) and the fix touches neither the renderer nor the converter, so this is a
  missing confirmation, not a known difference. Find why the capture hangs (headed system Chrome, real adapter).
- **The user's look** on size and strength: hand-offs page `look-skin-pores` (frames in the task's `looks/`). The
  user's camera-sim needs a **Reimport** of `scenes/Ava/head.dna` to get the fix.

Effort ~0.5 session for the cloth fix plus a GPU run; the lip masks need data the export lacks.

### 2.47 Editor update check: the blind spot and two pending user questions `OPEN` *(from §4.45, work task 30)*

The check against this fork's releases is done (§4.45, merged `4b4bd00e62`). Open:

- **Two user decisions** on the hand-offs page, each implemented with its default: `update-newer-rule` (newer = the
  release's `main-<sha>` commit is not the build's and was committed later; the alternative is a fork version number in
  `version.py`, the tag and the title) and `update-repo` (default `Shane-Gadsby/godotwebgpu`). A different answer is a
  small change in `editor/project_manager/engine_update_label.cpp` (and, for a version number, the release workflow).
- **The blind spot of the commit-date rule:** a build from a branch committed after a release but not containing it
  (`webgpu-4.8` before a fix that is only on `main`) is not told about that release.
- **Coupling to the release workflow:** the check reads the commit from the release's `main-<sha>` tag and the engine
  version from the `godot-webgpu-*-<version>` asset names; `.github/workflows/runner.yml`'s `draft-release` job must
  keep both.

Effort <0.5 session once the user has answered.

### 2.48 Survey: post-processing effects Godot lacks `SURVEYED 2026-10-28` *(user request; work task 41)*

**Done (work task 41):** `webgpu_notes/work/results/41-postprocess-survey/SURVEY.md` ranks nine gaps with evidence. Recommended to build: colour grading on Environment (baked into one internal 3D LUT; all renderers, no new binding), screen-space light shafts, Panini projection (in the lens resample), colour vision deficiency simulation/correction, then local exposure (Forward+ and web). Later: custom tonemap curve, GTAO (with §2.34's RT AO), web HDR output, micro shadows. Not gaps: contact shadows (upstream, Forward+), sharpening (§4.50), lens dirt (`glow_map`), desktop HDR output. The user's picks are the `pp-*` questions on the hand-offs page; each chosen effect becomes its own task. **Built so far:** micro shadows §4.59 (task 49), light shafts §4.64 (task 46), colour grading §4.65 (task 45), Panini §4.66 (task 47), GTAO §4.68 (task 48), custom tonemap §4.70 (task 56), local exposure §4.71 (task 57). **All `pp-*` "Build it now" picks are built**; colour vision (§2.48 entry 8) and web HDR output (entry 7) are "Later". custom tonemap curve and local exposure next.

Investigate which post-processing effects Godot's renderers (Forward+, Mobile, Compatibility; web included) do not
have, the way the camera survey of 2026-10-28 found the camera attributes that became work tasks 33–38. **Exclude what
that batch covers** (lens optics, motion blur and rolling shutter, bokeh/blades/tilt-shift/starburst, halation, lens
flare, veiling glare, diffusion filters, metering, auto white balance, in-camera NR and sharpening, monitoring overlays,
grain §4.47, camera LUTs §4.48).

- **Method:** compare Godot's post stack (Environment: tonemap, glow, adjustments + colour correction, SSR, SSAO, SSIL,
  SDFGI, fog/volumetric fog; Viewport: TAA, FSR, SMAA, FXAA, debanding; Compositor effects) with Unreal's post-process
  volume, Unity HDRP/URP's volume overrides and Blender's compositor/Eevee, and check this fork's tree for each gap
  before listing it (grep, as the camera survey did).
- **Candidates to check, not conclusions:** grading controls beyond BCS (lift/gamma/gain, shadows-midtones-highlights,
  channel mixer, curves, split toning, hue-vs curves); local exposure / local tonemapping; screen-space contact shadows;
  screen-space light shafts (god rays); panini projection; outlines / edge detection; screen-space distortion (heat haze,
  underwater); exposure fusion / HDR display grading controls; GTAO/HBAO-quality AO; sharpening outside FSR.
- **Output:** a ranked list (realism or usefulness, effort, per-renderer feasibility, WebGPU cost: passes, bindings,
  bandwidth, whether the Forward+ tonemap push constant or task 33's CameraEffects UBO is involved), with where each
  belongs (Environment, CameraAttributes, Compositor, project settings), for the user to choose from. Put choices on the
  hand-offs page.

Effort ~0.5 session for the survey; each chosen effect becomes its own task.

### 2.49 Web loading screen: progress bar colours `DONE 2026-10-28` → §4.56 *(user request; work task 42)*

When the loading bar is shown, let users pick its **border**, **background** and **fill** colours in the Web export
options, next to the existing **Loading Screen** group (`loading_screen/<stage>/text`, `show_text`, `show_spinner`;
`web_loading_screen_stages[]` in `platform/web/export/export_plugin.cpp`, wiki "Web Export Options → Loading screen").

- The bar is the `<progress id="status-progress">` element in the default shells (`misc/dist/html/full-size.html`,
  `webgpu-full-size.html`), styled in their CSS. Add three Color export options (e.g. `loading_screen/progress_bar/
  border_color`, `background_color`, `fill_color`), defaulting to today's look so existing exports are unchanged, and
  apply them in both shells. `<progress>` needs vendor pseudo-elements for its parts (`::-webkit-progress-bar`,
  `::-webkit-progress-value`, `::-moz-progress-bar`) or a styled div; check Chrome, Firefox and Safari.
- Pass them to custom shells too: add them to the `$GODOT_LOADING_SCREEN` JSON (or a sibling placeholder), and keep
  custom shells that don't use them working.
- **Add a toggle** (user, 2026-10-28): a `loading_screen/progress_bar/enabled` export option in the Web preset
  (default on, today's behaviour) that shows or hides the bar in the default shells and is passed to custom shells; the
  three colour options are visible in the export dialog only while it is ticked (`get_export_option_visibility()`).
- Docs: the class/export docs, and the wiki's Web Export Options page (the wiki can be pushed).

Effort <0.5 session.


### 2.50 Build scripts: the no-threads, no-dlink web templates first `DONE 2026-10-28` → §4.60 *(user request; work task 50)*

The user exports with the **no-threads, no-dlink** web templates (debug and release) far more than any other, and wants
to start exporting as soon as those two exist instead of waiting for the whole set. Today `build-linux.sh` builds the
editor, then the native templates, then the 8-variant web matrix with `dlink` and `threads` outer loops starting at
`yes`, so `threads=no dlink_enabled=no` comes **last**; `build.sh`, `build-macos.sh` and `build-windows.ps1` only build the
`dlink_enabled=yes threads=no` pair and not the non-dlink one at all.

- Every `build-*` helper: right after the editor (and the converter/baker prerequisites the templates need), build
  `template_debug` and `template_release` with `threads=no dlink_enabled=no` **and install them immediately** into the
  places the rest of the run installs templates (`builds/<version>/`, the editor's export templates folder), so the user
  can export while the rest builds; then the remaining variants and native templates as today. Print a clear line when
  the pair is installed ("ready to export").
- Keep the editor/template hash match (§3 trap on committing mid-build): same tree, same run, nothing changes.
- The narrowed-matrix flags (`--web-targets/--web-threads/--web-dlink`) keep working; the pair is just ordered first.
- Check the per-step timing table and the final summary still read correctly. `build.sh`/`build-macos.sh`/
  `build-windows.ps1`: add the non-dlink no-threads pair (they lack it) and put it first.

Effort <0.5 session (scripts only; one full `build-linux.sh` run to confirm the order and the early install).

### 2.51 Web export: a Start button and "preload before run" `DONE 2026-10-28` → §4.61, §4.63 *(user request, 2026-10-28)*

The user expected these in the Web export options: a camera-sim session wrote full specs for them on 2026-10-28 that never
reached this board; they are now `webgpu_notes/work/tasks/51-web-start-button.md` (with the user's extra styling) and
`53-web-preload-before-start.md` (a proper `Engine.prototype.prefetch()` instead of camera-sim's `window.fetch` wrapper),
originals in `webgpu_notes/work/inputs/camera-sim-2026-10-28/`. **Those task files supersede the outline below.**

- **Preload before run** (`loading_screen/preload_before_run` or similar, default off): the page downloads everything
  the game needs (wasm, pck, the shader packs `<name>.shaders.pck` / `.shaders_extra.bin`, the texture pack the device
  samples, §2.18/§2.27) and does as much start-up as the engine allows before the user starts it, so starting is instant.
- **Start button** (default off, or on whenever preload is on; decide and document): a button on the loading screen that
  starts the game (and gives the page the user gesture audio/fullscreen need). Options: text, and its look: background
  colour, border colour, border width, border radius, font family, font size, font colour, padding; `cursor: pointer` by
  default; slightly darker on hover and slightly darker again while pressed (derived from the background colour, with
  overrides). Shown only while enabled (`get_export_option_visibility()`), passed to custom shells through a placeholder
  like `$GODOT_PROGRESS_BAR` (§4.56), applied in both default shells.
- Defaults leave existing exports unchanged; accessibility (keyboard focus ring, Enter/Space, aria label); Chrome and
  Firefox checked with the launch rule (§3 trap 79); wiki Web Export Options updated.

Effort ~0.5-1 session.
---

### 2.54 First GitHub run after the converter swap `OPEN`: needs the user's push *(from §2.38, §4.36)*

Work task 09 renamed CI's matrix key (`wgsl-cli`), the converter artifact (`wgsl-convert-cli`) and the cache keys of
every workflow that builds it, and no workflow has run on GitHub since (the lead and workers never push). **For the
user:** on the first push of `webgpu-4.8` / `main` after the swap, watch 🧪 WebGPU Tests and 🔗 GHA for (1) a job that
downloads the old `tint-convert-cli` artifact or expects `bin/tint_convert_cli` (artifact-not-found or missing-file in
the shader-corpus / precompile steps; grep `.github/` for `tint`), (2) a cold cache on every job the first time
(expected; only a second cold run is a problem), and (3) the `dev_mode=yes` web build of the SPIRV-Cross wrapper (the
one part built with `-fwasm-exceptions`). Effort: one CI run's watching, ~15 min.

### 2.55 Web: MultiMesh set with `multimesh_set_buffer()`, then edited per instance, loses the other instances `DONE 2026-10-30` → §4.100 *(found by work task 81)*

Pre-existing (before task 81 too). `MeshStorage::_multimesh_make_local()` builds the CPU cache by reading the GPU buffer
back; on the web that synchronous read has nothing yet (zeros before §4.96, empty now, and the cache starts as zeros
either way), so `multimesh_set_buffer()` followed by `multimesh_instance_set_transform()` (or any per-instance setter)
uploads zeros for every instance but the edited one with the next dirty region. Fix candidate: on the web, keep a CPU
copy in `_multimesh_set_buffer()` (make the cache local from `p_buffer` directly) so no readback is ever needed; test
with a scene that sets a buffer and then moves one instance, natively and in Chrome. Effort: ~2 h with the test.

### 2.56 Native MP3 playback ends and loops ~50 ms before `AudioStreamMP3.get_length()` `DONE 2026-10-30` → §4.101 *(found by work task 82)*

Natively (PulseAudio driver) `tone.mp3` finishes at 0.497 s against a reported length of 0.548 s, and its loop reads
40-60 ms ahead of a loop of `get_length()`; the web's Sample rendering loops at `get_length()` and matches the model. One
of the two is wrong for parity, likely the MP3 decoder's padding/delay handling against the length computation.
`mp3_finish` passes natively only because its tolerance (50 ms + a frame) absorbs it; `mp3_loop_position*` fails
natively with a real audio driver (old and new `main.gd`). Look at the MP3 stream module against an MP3 with known
encoder padding. Effort: ~2-3 h.

### 2.57 Lights: a mains/flicker frequency option (50 Hz, 60 Hz, 120 Hz) `PHASE 1 DONE 2026-10-30` → §4.102; phase 2 → §2.65 *(user request, 2026-10-30; work task 85)*

The user asked for a light frequency option on the lights, e.g. 50 Hz, 60 Hz, 120 Hz. Real lights on AC mains pulse in
brightness, and a camera shows it whenever its exposure does not average whole cycles: steady at 1/50 or 1/100 s under
50 Hz mains, beating at 1/200 s or with a frame rate off the mains (§2.58), and horizontal bands rolling through the
frame under a rolling shutter (`CameraAttributes.rolling_shutter_*`, §4.51). A camera-sim feature, alongside the camera
batch's shutter, motion blur and rolling shutter.

**Decided (user, hand-off `light-flicker-label`, 2026-10-30): label by mains frequency**; the lamp pulses at twice it
(100/120 Hz), plus Custom.

Lead's sketch:
- **Light3D property** (Light group; Light2D too if cheap): `light_flicker_frequency`, an enum Off (DC, today's
  behaviour, the default) / 50 Hz / 60 Hz / 120 Hz / Custom with a Hz value, and a modulation depth (incandescent pulses
  a little, magnetic-ballast fluorescent and cheap LED drivers a lot; maybe presets by lamp type).
- **Open: what the number means.** Mains at 50 Hz makes most lamps pulse at 100 Hz (twice per cycle); a "120 Hz" option
  reads like the pulse rate under 60 Hz mains. Either label by mains frequency and derive the pulse rate, or label by
  pulse rate. Ask the user (hand-off), default: label by mains frequency, pulse at twice it, plus Custom.
- **Phase 1, all renderers, cheap:** each frame, scale the light's energy by the waveform averaged over the camera's
  exposure window (`CameraAttributesPhysical` shutter speed, or the shutter angle against the camera frame rate of
  §2.58), from a time base that is the camera's frame timestamps, not the wall clock. CPU only; Forward+, Mobile,
  Compatibility and WebGPU alike.
- **Phase 2, Forward+:** with a rolling shutter, each row exposes at a different time, so the light's factor depends on
  the pixel's row: pass the flicker parameters in the light data and evaluate the waveform at the row's readout time in
  the scene shader (this is what makes the banding).
- Test: a light under 50 Hz at 1/100 s is constant frame to frame; at 1/200 s it oscillates at the expected beat; bands
  under a rolling shutter have the predicted count (readout time × pulse rate) and drift; Off is bit-identical to today
  in all three renderers; WebGPU parity with native (`run_forward_plus.mjs --parity`, a new arm). Look hand-off with
  videos (it plays out over time). Effort: phase 1 ~half a day, phase 2 ~1 day.

### 2.58 Camera frame rate (24, 25, 30, 60 fps ...) `DONE 2026-10-30` → §4.103 *(user request, 2026-10-30; work task 86)*

The user asked for a camera fps option, e.g. 24 fps, 25 fps, 60 fps. Today the camera batch's shutter angle is measured
against the render frame time (§4.51: blur = motion per frame × exposure time / frame time), so 180° means 1/330 s at
165 Hz and 1/120 s at 60 Hz; a film camera's 180° at 24 fps is 1/48 s whatever the display does.

**Decided (user, hand-off `camera-fps-hold`, 2026-10-30): optional hold**: exposure always follows the camera rate;
frame holding is a separate tick box, default off.

Lead's sketch:
- **CameraAttributes property** `frame_rate`: 0 = follow the render rate (today's behaviour, the default), presets
  23.976 / 24 / 25 / 29.97 / 30 / 48 / 50 / 59.94 / 60 / 120, or any value.
- **Exposure from it:** shutter angle → exposure time = angle / 360 / frame_rate, so motion blur matches the camera
  whatever the display rate; `CameraAttributesPhysical` with `motion_blur_use_shutter_speed` keeps taking the shutter
  speed, but warn (configuration warning) when 1/shutter_speed exceeds the frame period. Rolling shutter readout is
  likewise capped at one frame period.
- **Open: does the image also update at that rate?** A camera at 24 fps on a 60 Hz display holds frames (24p cadence,
  judder) while the game runs at full rate. Ask the user (hand-off); default: an option, `frame_rate_hold_frames`
  (default off). With holding on, the viewport renders only on camera-frame boundaries and the motion blur must measure
  motion over the camera frame interval, not the last render frame (motion vectors are per render frame today).
- **Other work that needs it:** light flicker (§2.57) needs the camera's frame timestamps and exposure window; film
  grain could step at the camera rate too.
- Test: blur length = speed × angle/360/frame_rate within 1% at 60, 144 and uncapped render rates (§4.51's measurement
  method), held frames change exactly on camera-frame boundaries, 0 is bit-identical to today in all three renderers,
  WebGPU parity. Look hand-off with videos at 24 fps held and not held. Effort: exposure ~half a day, frame holding ~1 day.

### 2.59 Shutter angle on CameraAttributesPhysical and CameraAttributesPractical `DONE 2026-10-30` → §4.104 *(user request, 2026-10-30; work task 87)*

The user asked for a shutter angle on the physical and practical camera attributes. Today the angle only exists as
`motion_blur_shutter_angle` in the base class's Motion Blur group (§4.51), measured against the render frame time, and
`CameraAttributesPhysical` hides it whenever `motion_blur_use_shutter_speed` is on (the default), so a physical camera
cannot be set by angle at all.

**Decided (user, hand-off `physical-shutter-angle-mode`, 2026-10-30): a mode switch** on Physical, Speed or Angle;
the chosen one drives exposure, brightness and blur, the other shows read-only.

Lead's sketch:
- **An exposure setting, not a motion blur one:** `exposure_shutter_angle` (1-360°, default 180) in the Exposure group of
  both classes; motion blur, rolling shutter and light flicker (§2.57) all read the exposure time from it. Keep
  `motion_blur_shutter_angle` loading (compat `_set`/`_get` onto the new property) so existing scenes keep their value.
- **Angle → time needs a frame rate:** exposure time = angle / 360 / frame rate, the camera frame rate of §2.58 (or the
  render rate while that is 0, today's behaviour). Build after §2.58, or with it.
- **Physical: angle and shutter speed state the same thing**, linked by the frame rate (1/speed = angle / 360 / fps).
  Open: a mode (`exposure_shutter_mode`: Speed / Angle) where the chosen one drives and the other is shown read-only, or
  the angle only for motion blur while the speed keeps setting brightness. Ask the user (hand-off); default: the mode.
  Under physical light units the exposure time also sets brightness, so Angle mode must feed the same EV computation.
- **Practical:** the angle sets the exposure time for motion blur, rolling shutter and flicker; no brightness change
  (practical exposure stays a multiplier).
- Test: an old scene with `motion_blur_shutter_angle` loads unchanged; 180° at 24 fps blurs as 1/48 s (§4.51's
  measurement, within 1%); Physical in Angle mode gives the same EV as the equivalent speed; defaults bit-identical to
  today in all three renderers; WebGPU parity. Effort: ~half a day after §2.58.

### 2.60 A light's size shapes its specular highlight (soft, softbox-sized catchlights) `DONE 2026-10-30` → §4.105 *(camera-sim request, 2026-10-30; work task 88, tag camera-sim)*

camera-sim (Ava's eyes): the catchlights are hard 1-2 px pure-white sparkles that hop between pixels as she moves.
Measured by camera-sim natively on Vulkan (1080p, 200 mm close-up, 12 consecutive frames): as is, 2-13 clipped pixels a
frame at 26 distinct positions; key spot light `light_specular` 0 → 0; WET roughness 1.0 → 0; room DirectionalLight
specular off → no change; animation paused → a steady 6. So: the key spot light's specular on `eye_shell`/`eye_edge`.
Causes:
1. `modules/metahuman`'s WET shader (`editor/metahuman_shaders.h`, `eye_shell` and `eye_edge`) has roughness 0.04, a
   near-mirror cornea and lower-lid tear line (physically right).
2. Omni/spot lights are punctual for specular: `light_size` only becomes `A` in `light_compute()`
   (`scene_forward_lights_inc.glsl`), which wraps `NdotL` and offsets the `dot()`s; it never widens the GGX lobe, so a key
   light standing in for a softbox at 1.5 m reflects in a GGX(α 0.0016) cornea as a sub-pixel point that clips.
3. camera-sim renders with FXAA only (no TAA/FSR 2), so the sub-pixel highlight aliases and pops frame to frame.

Wanted: a light's specular highlight with the light's physical size, so a key light set to a softbox (~0.6 m at 1.5 m)
gives a soft, softbox-sized catchlight on the cornea and every glossy surface, changing with size and distance (camera-sim
teaches portrait lighting; that is the point). **Constraint:** usable without what `light_size` does today, since in
camera-sim any `light_size` > 0 turns on PCSS, which smears the hair's shadow-proxy mesh into dark cheek blotches, and
its `NdotL` wrap blew out the eye whites at 0.3 m. Default off / pixel-identical; Forward+ and WebGPU at least, Mobile if
cheap.

**Decided (user, hand-off `light-specular-size`, 2026-10-30): `light_specular_size`**, a new omni/spot property that
only widens the specular highlight (no PCSS, no `NdotL` wrap), independent of `light_size`. camera-sim will not use the
spot + area-light hybrid below; it waits for this and will set its key/fill/rim spots' specular size to the softbox
size. The AreaLight3D notes below are kept as the evaluation that led here; §2.61 is off camera-sim's path but still a
real bug.

Lead's notes:
- **First, try `AreaLight3D`** (upstream since 4.7, LTC, all three renderers, ran on WebGPU since the 4.7.2 sync, §4.3):
  a rectangular light with `area_size`, whose specular already has the light's real size and shape: a softbox *is* a
  rectangle. Check it on Ava's eyes with camera-sim's harness, and what its shadows do to the hair proxy (they soften by
  the area size too). Not in the Forward+ matrix: add an `area_light` arm with `--parity` whatever the outcome.
- **If area lights do not fit** (shadow behaviour, cost, no spot cone), an opt-in on omni/spot that widens only the
  specular: Karis 2013's representative point with energy normalisation (sphere/disc), or roughness widening
  α' = clamp(α + size / (2 · distance)). Either a separate `light_specular_size` property or a flag making `light_size`
  shape the specular only. Put the choice to the user (hand-off `light-specular-size`).
- **WET roughness interaction:** once lights have size, 0.04 is right. Until then a rougher shell (0.15) gives a soft
  round catchlight but lights `eye_edge` as a white streak along the lower lid (visible in `compare.png`'s wet15 and
  wet25 rows). Don't fix the eyes by raising roughness; re-check `eye_edge` once the specular has size.
- Evidence (copied from camera-sim's scratchpad): `webgpu_notes/work/inputs/88-light-specular-size/`: `compare.png`
  (zoomed eyes: as is / wet 0.15 / wet 0.25), `compare_taa.png` (as is / TAA only / TAA + wet 0.15), `eyes.gd` (a
  SceneTree script: `DISPLAY=:0 <editor> --path /mnt/109313D2109313D2/godot-game-dev/camera-sim --rendering-driver vulkan
  --fixed-fps 60 --script eyes.gd`, env `OUT=<dir> VARIANT=default|nospec|wet15|taa|taa+wet15`; saves 12 consecutive
  320x160 eye crops of the 1920x1080 SubViewport). Never modify camera-sim; scratch copies only.
- **AreaLight3D evaluated by camera-sim (2026-10-30, native Vulkan, 4080, editor of 07:53):** key SpotLight3D (energy
  1.5, 55°, `light_size` 0, bias 0.01 / normal bias 0.5, `shadow_blur` 3) replaced by an AreaLight3D at the same
  transform, 0.6 x 0.6 m, `normalize_energy` on, energy 1.3 (cheek luminance 0.591 vs 0.590).
  - *Specular: as hoped.* A softbox-shaped catchlight (a clipped square, ~270 px at 200 mm / 2.5 m), steady: 269-283
    clipped px a frame, against the spot's 2-13 hopping over 26 positions. The eye shell's lower edge also gets a bright,
    aliased streak, from `eyeshell` itself (it stays with `eyeEdge` unlit).
  - *Shadow: broken*, so it cannot replace the key: §2.61 (task 89).
  - *Cost* (`viewport_get_measured_render_time_gpu`, median of 120 frames): spot 3.00 ms, area with shadow 6.35 ms,
    area without shadow 2.79 ms: the area shadow alone is ~3.5 ms.
  - *Hybrid works:* spot unchanged, plus a shadowless AreaLight3D at the key's transform with `light_cull_mask` only
    layer 20; `eyeshell_lod0` (and `eyeEdge`) on layer 20, the camera sees it, the spot's mask drops it. Wide shot
    pixel-identical to spot-only (mean |d| 0.00), face crop differs only in the eyes (1.58), catchlight the softbox
    square, +0.3-0.46 ms. Unexplained: with only `eyeshell` on layer 20 (`eyeEdge` lit by neither key) the catchlight
    faded in over 12 frames (0 → 263 px) instead of being steady; with `eyeEdge` on layer 20 too, steady from frame 1.
  - Not tested: WebGPU, Mobile. Files: `inputs/88-light-specular-size/area/` (`eyes_hybrid.png`, `eyes_compare.png`,
    `face_compare.png`, `full_compare.png`, `shadow_where*.png`; `area.gd`, env `OUT`, `VARIANT=spot|area`, `AREA=w,h`,
    `ENERGY`, `NOSHADOW=1`, `DEFAULTBIAS=1`, `HYBRID=edge|noedge`).
  - Lead's reading: the hybrid is a usable camera-sim workaround today (its call, not an engine change). For the engine
    task, the open questions are now the fade-in, the lower-edge streak, and whether a specular-only size on omni/spot is
    still wanted given the hybrid. The catchlight is hard-edged because the cornea is a near-mirror, which is right for a
    softbox.
- Test: clipped-pixel count and positions over 12 frames with camera-sim's harness (target: a stable catchlight, no
  hopping); highlight size scales with light size / distance as the model predicts; off is bit-identical in all three
  renderers; WebGPU parity. Look hand-off: screenshots of each variant and a video of the eyes moving. Effort: area-light
  evaluation ~2 h; the omni/spot opt-in ~1 day (Forward+ and Mobile shaders, light data, docs).

### 2.61 AreaLight3D shadows: no silhouette, a dotted acne-like darkening over everything lit `ANSWERED 2026-10-30` → §4.106: upstream behaviour, not the fork *(found by camera-sim's task 88 evaluation, 2026-10-30; work task 89, tag camera-sim)*

In camera-sim's studio scene (native Vulkan, Forward+, editor of 07:53 Oct 30), an AreaLight3D (0.6 x 0.6 m, normalise
energy on, range 10) with shadows on casts **no silhouette shadow of the subject on the backdrop** (a SpotLight3D at the
same transform casts a clear one); instead the shadow darkens everything the light reaches (backdrop, her front, shirt)
with a dotted, acne-like texture. Same with bias 0.01 / normal bias 0.5 and with AreaLight3D's defaults 0.1 / 1.0.
`light_size` 0, so no PCSS (`soft_shadow_size` comes from `PARAM_SIZE`, not `area_size`: `light_storage.cpp:1241`). It
also costs ~3.5 ms of GPU on a 4080 at 1080p (6.35 ms with shadow vs 2.79 without).

Evidence: `webgpu_notes/work/inputs/88-light-specular-size/area/shadow_where.png` (left: the frame; right: where the
shadow darkens it, x6), `shadow_where_defbias.png`, `full_compare.png`; repro `area.gd` (see §2.60).

Lead's assessment (2026-10-30, before anyone here ran a test): the evidence points to an engine-side area-shadow problem
but does not prove it. Bias-independent (two settings), no silhouette at all, and a cost (3.5 ms) larger than the whole
spot-lit frame (3.00 ms) do not look like tuning. Not yet ruled out: it was seen in one complex scene only (MetaHuman,
the hair's shadow-proxy mesh, range 10, shadow atlas settings); never compared with stock upstream 4.8; area lights
never run on WebGPU or Mobile here. **First step, ~10 min, no build:** the minimal scene (a box in front of a wall, one
AreaLight3D with shadows) on the current `bin/` editor, native Vulkan, Forward+. A correct box shadow → it is camera-sim's
scene (then bisect the scene: hair proxy, range, atlas, cull masks); the same dotted darkening → an engine bug, then the
same scene on a stock upstream 4.8 build to place it, then Mobile and WebGPU. Screenshot each variant (look hand-off).

Also unexplained, from §2.60 (task 88), worth a look while in the area-light code: the eye-only hybrid's catchlight
faded in over 12 frames (0 → 263 px) when `eyeEdge` was lit by neither key, steady from frame 1 when it was; a ramp
over frames suggests something accumulating (auto exposure, a temporal buffer, a lazily allocated shadow/atlas slot),
not the LTC math. The bright aliased streak on `eyeshell`'s lower edge is more likely a 0.04-roughness mirror catching
a large light at grazing angles under FXAA only (material + aliasing) than a light bug.

Do: first decide **upstream or fork**: reproduce with a minimal scene (a box in front of a wall, one AreaLight3D) on this
fork's editor and on a stock upstream build of the same base (4.8). If upstream: check godotengine/godot issues for area
light shadows, file one if absent (the user decides on reporting), and fix here if it is cheap. If the fork: bisect
through the camera batch and renderer changes. Then check WebGPU (add an `area_light` arm to the Forward+ matrix with
`--parity`, shared with §2.60) and Mobile. Effort: ~2-4 h to place it; the fix unknown.

### 2.62 Sync with upstream Godot (4.8 beta) `DONE 2026-10-30` → §4.98 *(user request via camera-sim; work task 90, tag camera-sim)*

Merged upstream master `7be59b463a` (4.8 beta) on `sync/4.8-beta`, verified, merged into `webgpu-4.8`. The camera-sim
smoke check used for it (both downloads, native and web) is in `webgpu_notes/work/inputs/90-camera-sim-smoke/`: reuse
it on the next sync.

### 2.63 Emscripten 6.0.12 for dlink+threads `DONE 2026-10-30` → §4.107 *(from §4.98)*

Upstream (0fd56b4b3e) now requires Emscripten 6.0.12+ for `dlink_enabled=yes threads=yes`; this fork pins 6.0.9 with its
two toolchain patches (`misc/emsdk_patches/`, §4.5), and `platform/web/detect.py` accepts a patched 6.0.9 in place of
6.0.12. Find out what 6.0.12 fixes (whether it includes 0001's ASM_CONSTS race or 0002's eager heap views), then either
move the pin, the CI `EM_VERSION` and the patch pins to 6.0.12 (dropping a patch it makes unnecessary), or record why
6.0.9 stays. Test: the threads+dlink web template boots with a GDExtension, no `ASM_CONSTS`/heap-view errors.
Effort: ~2-4 h.

### 2.64 Forward+ matrix self-test: four NaN arms with a zero threshold `DONE 2026-10-30` → §4.99 *(pre-existing; found by §4.98)*

`self_test_forward_plus.mjs` fails "no feature has a zero threshold -- dof_nan, glow_nan, ssr_nan, auto_exposure_nan"
on `webgpu-4.8` before the sync too (the arms came with the NaN-containment work). Either give them the threshold
their delta test needs or mark them parity-only in `features.mjs` the way the self-test expects. Effort: ~30 min.

### 2.65 Light flicker phase 2: rolling-shutter bands, per pixel in Forward+ `DONE 2026-10-30` → §4.108 *(from §4.102, work task 85)*

Phase 1 scales each flickering light's energy by its waveform averaged over the frame's exposure (all renderers). With
a rolling shutter each row exposes at a different time, so the bands need the factor per pixel: the light's mains
frequency, depth and phase in the GPU light data, and the frame time, exposure and readout in the scene data, evaluated
at the row's readout time in light_process_omni/spot. LightData has one spare float left after §4.105 (specular_size
took the other), so this grows the struct: check the converter smoke references and the WGSL text scans after it.
Test: band count = readout time x pulse rate, drifting; off bit-identical. Effort: ~1 day.

### 2.66 Unused features must not slow WebGPU rendering `DONE 2026-10-30` → §4.109 *(user request, 2026-10-30; work task 94)*

The user asked that every feature added over the last few weeks cost nothing meaningful when it is not used. The
features: the camera batch (grain, LUT, lens optics and the CameraEffects UBO, motion blur and rolling shutter, metering,
auto white balance, noise reduction, sharpening, monitoring overlays and histograms, bokeh shapes, tilt-shift,
starburst, halation, lens flare, veiling glare, longitudinal CA, local exposure, light shafts; §4.47-4.59), micro
shadows, camera frame rate/hold and shutter angle (§4.103-4.104), light flicker (§4.102, §2.65 phase 2: per-light and
SceneData growth, a branch per omni/spot), light_specular_size (§4.105), the MultiMesh buffer copy (§4.100), MetaHuman,
Box3D (default physics, CPU), braced GDScript. Off means their defaults, as a project that never touches them.

Method (compare like with like, Forward+ on the RTX 4080 and the Razr 60, Chrome; Firefox once):
1. **Baseline**: `6be4634c33` (2026-10-20, before MetaHuman and the camera batch). The 4.8 beta sync
   (§4.98) lies in between, so also build a third point: the sync merge's upstream parent alone is not runnable with the
   fork's driver, so instead compare HEAD against HEAD with each feature group's always-on cost removed (ablation
   builds), and use the baseline only for the overall number.
2. **Per frame on the CPU**: `perf_guard` (WebGPU calls and bytes per frame) and `perf_guard/api_profile.mjs` /
   `cpu_steady.mjs` on the scene smoketest exports and the benchmark scenes (`webgpu_tests/benchmark`): anything
   new per frame with the features off (uniform uploads, CameraEffects UBO writes, metering or histogram readbacks,
   per-viewport frame-hold lookups, light flicker factors).
3. **Per frame on the GPU**: `perf_guard/gpu_time.mjs --uncapped --passes`: passes that run although their feature
   is off, and the scene pass itself (shader branches, larger LightData/SceneData, specialisation constants that do
   not fold). Shader size: WGSL of the scene shader variants then and now (`wgsl_precompiled.gen.h`), and pipeline
   count at load (startup_phases).
4. **The ramp benchmark** (`run_ramp.sh`, README table) for the overall number: within noise of the baseline, or the
   difference explained by the sync.
5. Anything above noise gets fixed so the off path skips it (a specialisation constant or define instead of a runtime
   branch, a UBO write only on change, a pass not dispatched), each with before/after numbers.
Deliverable: a table per feature group (CPU ms, GPU ms, calls, bytes, shader size; off vs baseline), fixes, and a
perf_guard budget that would catch a new always-on cost. Effort: ~1-2 days.

### 2.68 An editor update installs its matching export templates `IN PROGRESS` *(user request 2026-11-16; board task 100)*

The update link (§4.45) only opens the release page, and each release ships one 760 MB `.tpz` whose templates install
into a folder named after the version (`4.8.beta`), which every release of the fork shares. An editor updated without
its templates therefore finds a folder of templates from another commit, whose baked shader table matches nothing it
bakes: 60-100 s loads instead of ~4 s. The user chose (hand-off `update-installs-templates`, 2026-12-05) **both** a
guard against any mismatch and a full in-app update. Done so far, on webgpu-4.8:

- **Template download from the editor's own release.** *Manage Export Templates* asks
  `api.github.com/repos/<FORK_RELEASES_REPO>/releases/tags/main-<GODOT_VERSION_HASH>` instead of godotengine.org's
  mirror list (which it never asked for beta builds anyway) and offers that release's
  `godot-webgpu-export-templates-<version>.tpz`. Stock 4.8's downloader then range-fetches single templates out of it
  (central directory from the last 64 KB, then one entry): the web pair is 27 MB and ~4 s, not 760 MB. GitHub's CDN
  answers explicit ranges with 206 but rejects suffix ranges (`bytes=-N`, 501), which the downloader never sends. A
  local build has no release: the mirror list stays empty with a tooltip saying so, no popup. The browser button opens
  the release page, not the archive. `GODOT_UPDATE_CHECK_AS` (dev builds) poses for this lookup too.
- **The guard.** `EditorExportPlatform::get_template_build_match()` reads the binary out of a template archive and looks
  for the editor's 40-character `GODOT_VERSION_HASH`, which every engine binary carries once (cached per path, size,
  mtime; ~42 MB of wasm decompressed once). The web exporter calls it when `shader_baker/enabled` is on: the export
  dialog lists each template "from another build than this editor" and shows the *Manage Export Templates* link
  beside it (r_missing_templates on a valid configuration), and the export log warns too, for command-line exports.
  It never blocks an export. Seen firing on the user's own `4.8.beta` folder (web templates from `ff938177`, 31 Oct).
- **Tests:** `--test --test-case="*EngineUpdateLabel*"` (5 cases, two new: release-to-mirror parsing, and match /
  mismatch / unknown on generated zips). By hand under Xvfb: the mirror list reads "GitHub: Godot WebGPU 4.8.beta"
  posing as `21016864dd`, the Web and Web Single-Threaded pairs downloaded intact (`unzip -t`, release hash inside),
  headless export warns with the stale template and not with a matching one.

- **Since §4.117 the bake key is the shader toolchain, not the commit**, so the guard compares
  `GODOT_SHADER_TOOLCHAIN_ID` (`get_template_bake_match()`), and an update whose shader toolchain did not change needs
  no new templates at all. The updater still installs them, since any other template fix ships only that way.
- **The in-app updater** (`editor/project_manager/engine_update_dialog.{h,cpp}`). Clicking **Update available** in
  the Project Manager opens **Update to <release>?**, which lists the editor's size and the templates installed for
  this version. **Update and Restart** downloads the release's editor zip for this OS (`linux-double` for a
  double-precision Linux editor) and the release's copies of those templates, range-fetched as above, into the
  editor's temp folder. Nothing is replaced until all of it has arrived. Then each new file is unpacked beside the one
  it replaces as `<file>.update-new`, and all of them are renamed into place in one pass: if any rename fails, the
  ones before it are undone and the dialog says nothing was changed. The editor keeps whatever name its user gave it,
  the converter beside it is replaced too, and a template the release doesn't ship (a local build for another
  platform) is left as it is. Old copies (`.update-old`) are deleted at once, or at the next start when still in use
  (`engine_update_leftovers.txt` in the editor data folder; only `.update-old` paths are ever removed from it). The
  Project Manager then restarts with the path taken *before* the swap: on Linux `/proc/self/exe` afterwards names
  `<path>.update-old (deleted)`, so `create_instance()` would start nothing. A release with no editor for this
  platform keeps the old behaviour (the label opens the release page); one with no templates while some are installed
  is refused, with only **Release Page** offered. macOS unpacks with `ditto` beside the `.app` and swaps the whole
  bundle; Windows renames the running `.exe` and DLLs. Neither has been run.
- **Tests:** three more `*EngineUpdateLabel*` cases (8 in all): the editor asset per platform, which zip entry is the
  editor, and staging plus swapping on generated files (all applied, a failed swap undoing the rest, a zip with no
  editor or a `../` path staging nothing). Breaking the undo makes the rollback case fail. By hand under Xvfb: a
  self-contained copy of the dev editor posing as 1.5.4 (`GODOT_UPDATE_CHECK_AS`) with a stale
  `web_nothreads_release.zip` and a template the release does not ship updated itself from the live 4.8.beta release
  in about 8 s (80 MB editor, 13 MB template), restarted as `v4.8.beta.gh.21016864d`, kept the unshipped template, and
  left no `.update-*` files or temp folder behind.

Left: the macOS and Windows install paths need a run on those systems.

### 2.69 Spatial audio: HRTF, dynamic occlusion, path-traced reverb `IN PROGRESS` *(user request 2026-11-10; board task 98)*

The design is `webgpu_site/SPATIAL_AUDIO_DESIGN.md`; this entry keeps the status. Step 1 (Box3D two-sided trimeshes,
§4.114), step 2 (design and measurements, 2026-12-06) and step 3 (HRTF panning, below) are done. The ray costs were measured with `webgpu_tests/audio_rays/run.sh`
(native and web, nothreads and threads, all three engines): `intersect_ray_into()` costs 1.0 µs a ray on Box3D, 0.6 on
Jolt, 3.4–4.0 on GodotPhysics3D natively, 15–35% more in a web export; `intersect_ray()`'s Dictionary adds another
0.35–0.65 µs. Four high-priority pool threads give 2.4–3.5x on the web; natively the gain is flat from 8 to 12
threads and worse past 12 (cause unprofiled). GodotPhysics3D loses hits under concurrent queries. The bench also found
Box3D reporting a ray that starts inside a convex shape as blocked at its origin (§4.118, fixed).

Decided in the design: the tracer is engine C++ (a module), runs between physics steps (Box3D and Jolt refuse queries
mid-step), uses at most `min(pool, 8)` high-priority workers (trap 119), and traces the physics colliders with an
acoustic material per collider. Budget on one web thread: occlusion for 32 sources plus a 10 Hz reverb estimate is
about 0.5 ms a frame.

**Step 3, HRTF panning, done 2026-12-06** (board task 98; the user listened to native and web, off and on, and said it
sounds great: look `hrtf-look-1`). The design is `webgpu_site/SPATIAL_AUDIO_DESIGN.md` §3.6. In short:

- **API.** `AudioServer.hrtf_enabled` and `hrtf_quality` (`HRTF_QUALITY_LOW/MEDIUM/HIGH`), `is_hrtf_supported()`,
  `is_hrtf_active()`; project settings `audio/general/3d_hrtf` (default off) and `audio/general/3d_hrtf_quality`
  (default Medium); `AudioStreamPlayer3D.use_hrtf` (default on, an opt-out per node). It replaces the stereo pan of a 3D
  player on stereo output; surround keeps its own panning. Switching on and off, and changing quality, crossfades over
  one 512 frame mix block.
- **Data.** SADIE II V2-2, subject D1 (Neumann KU100), Apache 2.0, from `D1_48K_24bit_256tap_FIR_SOFA.sofa`. The build
  script `misc/scripts/build_hrtf_table.py` turns the 8802 measurements into 412 directions (10 degree rings) of 128-tap
  minimum-phase filters plus one interaural delay each, written to `thirdparty/sadie_ii/sadie_d1_hrtf.h` (485 KB of
  source, about 215 KB in the binary; the script reproduces the committed file byte for byte from the SHA-256 it names).
  The notice, the licence text and the "data was modified" statement are in `thirdparty/README.md`,
  `COPYRIGHT.txt` and `thirdparty/sadie_ii/`. The interaural delay comes out at 0.70 ms at 90 degrees; the levels are
  scaled so a filter pair averages the energy of a constant-power pan.
- **Code.** `servers/audio/audio_hrtf.{h,cpp}`: `AudioHRTFSet` (the grid at the mix rate, with `create_from_grid()` so a
  later SOFA import can supply its own) and `AudioHRTFVoice` (mono downmix, fractional delay per ear, FIR, crossfade
  between the old and new filters over one block). `AudioServer::_mix_step()` runs it in place before the bus loop; the
  voice lives in the playback list node. `AudioStreamPlayer3D` sends the direction in the listener's frame (the loudest
  listener's) and uses (m, m) for the volume, m being the distance attenuation.
- **Web.** The same voice runs in an `AudioWorklet` that `GodotSampleDriver` loads from a Blob (no extra file in an
  export), made ahead in a pool of 8 because a worklet node is silent until its processor exists. `AudioHRTFSet` ships
  its table to JS once (`godot_audio_sample_hrtf_set_table`), directions cross only when they change
  (`AudioDriverWeb::set_sample_playback_hrtf`). A browser without `AudioWorklet` reports `is_hrtf_supported()` false.
- **Parity.** `webgpu_tests/web_audio/run_tests.mjs` (46 of 46) replays a run of the engine's own C++ voice
  (`hrtf_reference.bin`, written by `hrtf_reference.sh` from the unit test `[AudioHRTF] The reference run for the web
  driver`) in the worklet: the largest difference is 6e-8 at Low and 1.2e-6 at Medium and High, with controls (mirrored
  direction, dry, 0.15 higher) that differ by 0.16 to 0.9. `run_e2e.mjs --only nothreads` passes against an export
  (the HRTF checks in the fixture, and the worklet made 1 table holder and 9 voices); the threaded export was not run.
  Native: `bin/godot... --test --test-case="*AudioHRTF*"` (6 cases) and the fixture with `--audio-driver PulseAudio`
  (all HRTF checks pass; `mp3_loop_position` fails as it always has there).
- **Cost** (`webgpu_tests/web_audio/hrtf_cost.mjs` for the web; native by building `audio_hrtf.cpp` at -O2 against
  libcore, since `[AudioHRTF] Cost of a voice` runs in the dev build; the machine was at load 25 to 30, so read these
  as upper bounds). Native, one voice, per 512 frame block (10.7 ms): Low 8 to 12 us, Medium 12 to 19, High 16 to 22,
  twice that on a block that crossfades (a source moving every block); 0.1 to 0.2% of a core a voice, so 30 voices at
  High cost 3 to 12% of one core. Web worklet: about 0.7 to 1.5% of a core a voice (Low about 0.7, Medium about 1,
  High about 1.2 to 1.5), five to eight times native, on the audio thread, not the wasm thread, so a threadless export
  loses nothing on its main thread; 30 voices at Medium is a third of a core there. Wasm SIMD in the worklet, or
  fewer taps, are the levers if that proves too much (Low halves it). Default Medium.
- **Hand-off clips.** `webgpu_tests/web_audio/hrtf_clips/make_native.sh` (native, Dummy driver capture of the Master
  bus) and `hrtf_clips.mjs` (web, offline render) make the listening clips.

**Step 4, dynamic occlusion, done 2026-12-07** (board task 98; look `occlusion-look-1` waits for the user's ears). The
design is `webgpu_site/SPATIAL_AUDIO_DESIGN.md` §3.7; the user decided the material model on 2026-12-06 (board answer
`acoustic-material-per-collider`): a per physics layer table, plus an optional node that overrides it for one collider.

- **API.** `AudioServer.occlusion_enabled`, `occlusion_quality` (`OCCLUSION_QUALITY_LOW/MEDIUM/HIGH`),
  `is_occlusion_supported()`, `is_occlusion_active()`, `occlusion_default_material`,
  `set_occlusion_layer_material(layer_number, material)` / `get_occlusion_layer_material(layer_number)`,
  `get_occlusion_stats()` (sources, rays and microseconds of the last update); project settings
  `audio/general/3d_occlusion` (default off), `audio/general/3d_occlusion_quality` (Medium),
  `audio/acoustics/default_material`, `audio/acoustics/layer_materials/layer_1` to `layer_32` (paths to
  `AcousticMaterial` resources), `audio/acoustics/collision_mask` (default every layer); `AcousticMaterial`
  (`transmission`, `cutoff_frequency`), `AcousticSurface3D` (`material`, a child of a `CollisionObject3D`),
  `AudioStreamPlayer3D.use_occlusion` (default on, an opt-out per node), `get_occlusion_gain()`,
  `get_occlusion_cutoff_frequency()`. All documented in `doc/classes`.
- **Code.** `servers/audio/audio_occlusion.{h,cpp}` (rounding, ray combining, smoothing, `AudioOcclusionFilter`),
  `servers/audio/acoustic_material.{h,cpp}`, `scene/3d/audio_occlusion_tracer.{h,cpp}`,
  `scene/3d/acoustic_surface_3d.{h,cpp}`, the hooks in `AudioServer` and `AudioStreamPlayer3D`, and on the web
  `AudioDriverWeb::set_sample_playback_occlusion()` and `setOcclusion()` in `library_godot_audio.js`. Not a module (the
  design proposed `modules/acoustics`): the tracer talks to the player nodes both ways, so it sits beside them.
- **Evidence.** `[AudioOcclusion]` unit tests (8 cases; `--test --test-case="*AudioOcclusion*"`). A scratch project
  with a wall, two walls, a half-covered source, a closed trimesh, the layer table, `AcousticSurface3D`, the mask, a
  listener inside a volume and 33 sources, run under Box3D, Jolt and GodotPhysics3D: every check passes on all three
  (two walls of 0.3 give 0.094, a closed trimesh counts once, the layer glass 0.8 and 6000 Hz and the vault 0.05 and
  300 Hz come out as set to within a quantisation step). The web driver against the native filter,
  `webgpu_tests/web_audio/run_tests.mjs --filter occlusion` (5 cases): 7e-5 over a run whose targets change every few
  blocks, 3e-8 where it had settled, a pure gain change identical to the formula, and controls that fail (cutoff x1.3
  0.155, gain x0.8 0.084, no occlusion 0.786). The fixture's `_occlusion()` (wall, quality levels, layer table,
  override node, opt-out, wall removed, switched off) passes natively and in a web export (`run_e2e.mjs --only nothreads`, release template of this tree, headed Chrome on Xvfb): the gain and cutoff the tracer measured are the same numbers on both (0.3 and 1512 Hz for the default wall, 0.8 for the layer glass), and the export made 33 low-pass nodes, so the Sample driver really used them. The threaded export was not built or run.
- **Cost** (the dev build, -O0, on a machine at load 20 or more, so upper bounds; `AudioServer.get_occlusion_stats()`
  over 120 physics frames, 33 sources behind one wall): Box3D Low 8 rays, 58 us a frame; Medium 83 rays, 84 us; High 297
  rays, 152 us. Jolt 133, 654 and 969 us (spikes to 5 ms are the pool waking on a busy machine); GodotPhysics3D
  (main thread only) 99, 290 and 767 us. The filter itself: 12.7 us a block settled, 27 us a block while its cutoff
  moves every block (dev build; 0.12% and 0.25% of a core a voice). In the web export (nothreads release template, so everything on the main thread): 42, 68 and 145 us a frame for the same 33 sources (8, 83 and 297 rays, about 0.5 us a ray), so occlusion at High for 33 sources is under a hundredth of a 60 fps frame; the native e2e run of the same fixture gave 52, 143 and 209 us in the dev build. The web filter's cost is on the audio thread, not measured.
- **Choices worth knowing.** The tracer runs on `SceneTree.physics_frame`, which is between the step and the nodes'
  physics processing; each ray goes through up to 3, 4 or 6 colliders (by quality) and a hit that leaves a collider the
  ray just entered is free, so a closed volume counts once; the nearest body above the source and above the listener
  are left out and rays ignore a start inside a shape, so a camera in a capsule hears the world; the filter's
  parameters settle with a time constant of a quarter of a mix block per sample on both sides, which is what
  `setTargetAtTime()` does, so a transition matches as well as a steady state does.
- **Not done.** No diffraction (a source behind a corner is as muffled as one behind a wall, except through the
  jitter rays); no per-frequency-band absorption (one cutoff, not a curve); no occlusion of the `AudioStreamPlayer2D`;
  Firefox and Safari not run (the filter's Q is chosen so the spec formula and Chrome's agree, but only Chrome ran).

**Step 5, path-traced reverb, done 2026-12-07** (board task 98; look `reverb-look-1` waits for the user's ears). The design document is `webgpu_site/SPATIAL_AUDIO_DESIGN.md` §3.8. The decisions, with the reason for each:

- **An impulse response and a convolution, not a parametric reverb.** The tracer already finds where the energy goes,
  and an impulse response keeps the early reflections, the slap from a far wall and the different decay of the lows and
  the highs, which a parametric model would need a dozen invented numbers to fake. The web side is then one
  `ConvolverNode`, which does the convolution natively in the browser, so the web driver does not need a convolver in
  wasm or in a worklet.
- **The estimate is listener centred.** One impulse response for the room the listener is in, not one per source. Paths
  start at the listener, bounce a few times, and every bounce asks one more ray "can you see the listener from here?".
  A bounce that can adds its energy to a histogram at the time the sound would take to get there (the "diffuse rain"
  estimate). That is twice the rays of a bare path trace, and it is what makes a small number of paths give a smooth
  histogram. The energy is scaled so the histogram is the reverb a source at the listener would have relative to the same
  source heard 1 m away direct (4 e cos / r^2 per capture, derived in the design document), which makes the level
  physical rather than tuned, and is unit tested against Eyring's formula in a closed box.
- **Two bands, and a tail that is extended.** Low (below 2 kHz) and high, because a carpeted room and a tiled one differ
  mostly there, plus a small air absorption on the high band so a hall's tail darkens. A path is only traced for a few
  bounces (3, 6 or 10), and each path that is still alive when it stops adds a decaying tail from there, at the rate the
  later bounces measured (energy lost per metre of path, escapes through openings counted as a loss). So a long hall
  costs as many rays as a small room and still rings for its own time.
- **Time sliced, deterministic.** A fixed set of directions (a Fibonacci sphere) and a hash seeded per path, so a
  still listener gets the same impulse response every time and nothing flickers. An update is spread over the physics
  frames at a ray budget a frame (and over the pool where there are threads), and a result that is within a dB or so of
  the last one is dropped, so a listener standing still costs nearly nothing and never makes the browser re-prepare a
  convolver.
- **Materials.** `AcousticMaterial` gains `absorption` (low and mid frequencies) and `high_frequency_absorption`, the
  fractions of energy a reflection loses. They sit on the same material the occlusion work made (layer table,
  `AcousticSurface3D`, default), so one setup covers both.
- **Where the send comes from.** Each 3D sound sends its signal, after HRTF and occlusion and before its distance
  filter, as a mono mix (0.5 (L + R)) to the reverb at its own volume without the distance attenuation (a diffuse field
  does not depend on distance), faded out towards `max_distance`. The sum is convolved and mixed into the reverb bus
  (Master unless `AudioServer.reverb_bus` says otherwise). A
  sound behind a wall therefore sends less reverb, which is right when the wall separates two rooms.
- **Crossfade.** A new impulse response starts a second convolver that fades in linearly over 0.5 s while the old fades
  out, native and web the same; a result that arrives during a fade waits for it. The impulse response is generated at the
  mix rate (a `ConvolverNode` resamples a buffer of another rate, and so would no longer match).
- **Settings.** `AudioServer.reverb_enabled`, `reverb_quality` (Low, Medium, High), `reverb_level_db`, `reverb_bus`; project
  settings `audio/general/3d_reverb`, `3d_reverb_quality`, `3d_reverb_level_db`, `3d_reverb_bus`;
  `AudioStreamPlayer3D.use_reverb` (an opt-out) and `reverb_send` (0 to 1, default 1). Off by default, like the others.
- **Per-source send and the reverb bus (2026-12-07).** `reverb_send` multiplies the send the player hands over (so
  `volume_db` times the distance fade times `reverb_send`), and both platforms take the send as a number, so there is one
  place that scales it. `AudioServer.reverb_bus` names the bus the wet signal is added to: the mixer looks the name up at
  every block (`thread_find_bus_index()`, Master for a name no bus has) and adds the convolver's output to that bus's first
  channel before the effects run, so the bus's effects, volume, mute and send apply to the reverb alone. The web driver gets
  the bus as an index (`AudioDriver::set_sample_reverb_bus()`, `setReverbBus()` in the JS) and `AudioServer` sends it again
  after every change to the buses (`set_bus_count`, `add_bus`, `remove_bus`, `move_bus`, `set_bus_name`,
  `set_bus_layout`), because an index moves and a name can start or stop matching a bus; the driver reconnects the
  reverb's output gain node to that bus's input. A bus effect does not reach a Sample playback's reverb, as it reaches
  nothing else a Sample playback plays.

- **API.** `AudioServer.reverb_enabled`, `reverb_quality` (`REVERB_QUALITY_LOW/MEDIUM/HIGH`), `reverb_level_db`,
  `is_reverb_supported()`, `is_reverb_active()`, `get_reverb_stats()` (paths, rays, microseconds over the whole update,
  impulse seconds, impulses handed over), `get_reverb_impulse()` (rate, left, right); project settings
  `audio/general/3d_reverb`, `3d_reverb_quality`, `3d_reverb_level_db`; `AudioStreamPlayer3D.use_reverb`;
  `AcousticMaterial.absorption` and `high_frequency_absorption` (defaults 0.2 and 0.3). All documented in `doc/classes`.
- **Code.** `servers/audio/audio_reverb.{h,cpp}` (the estimate, `Synthesizer`, `AudioReverbImpulse`,
  `AudioReverbConvolver`, `AudioReverbSend`), `scene/3d/audio_reverb_tracer.{h,cpp}`, the hooks in `AudioServer` and
  `AudioStreamPlayer3D`, and on the web `AudioDriverWeb::set_sample_reverb_impulse()` / `set_sample_playback_reverb_send()`
  and `setReverbImpulse()` / `setReverbSend()` in `library_godot_audio.js`. The occlusion tracer's material lookup is shared.
- **Evidence.** `[AudioReverb]` unit tests (11 cases): the partitioned convolution against direct convolution (2e-4 or
  better; a control with another impulse response differs by over 0.1), the crossfade and a result that arrives in a fade
  against a direct computation, silence once the response has rung out, the send settling, a closed 6 x 5 x 3 m room of
  0.2 absorption (energy 1.65 against Eyring's 1.79, decay 23 against 26.8 per second), the same room with a doorway
  (15.5 against 11.5 per second), a high band that decays 2.5 times faster with four times the absorption, open ground
  (energy 0.5 (1 - a) / h^2 within 25%, shorter than 0.15 s), determinism, and the synthesis and the spectra in steps equal to
  the whole. `run_tests.mjs` (56 of 56) replays a run of the engine's own send and convolver (`reverb_reference.bin`) through
  `GainNode` and `ConvolverNode`s: the largest difference is 3.8e-6 over a run with a crossfade and a peak of 2.3, and the
  controls differ by 0.46 to 3.3; a result that arrives in a fade waits for it in the driver too. The fixture's `_reverb()`
  (a room at three qualities, an opt-out, open ground, switched off) passes natively and in a nothreads release export
  (`run_e2e.mjs --only nothreads`, headed Chrome on Xvfb): the impulse seconds (0.48, 0.46, 0.45 for the room, 0.14 for the
  ground) and the ray counts (384, 1920, 7680) are the same numbers on both sides, and the export made 4 convolvers.
  Follow-ups (2026-12-07): `run_tests.mjs` 63 of 63 in Chrome (10 new reverb tests: the send scaled by 0.5 and 0.25 and 0
  against the native output times the amount, within 1.9e-6; the reverb bus at half volume, behind a send that goes
  backwards, muted, with a bus added in front of it, removed; a 10 ms delay of 441 frames and a 440 Hz tone in a 44.1 kHz
  context; each with a control that fails by 1.2). Mutating the driver to send 1 for any send above 0 fails 4 of them, and
  to keep the reverb on Master fails the 2 bus tests. The fixture's `_reverb_send_and_bus()` plays a Stream playback on a
  bus at -80 dB and reads a Capture effect on the reverb bus: send 0 is silent (0.0), 1 gives 0.174 and 0.5 gives 0.087
  (ratio 0.4999) natively, 0.330 and 0.165 in the exports (the room's impulse response is noise, and a tone sees a
  different gain in each realisation, so only the ratios are compared); an unknown bus name falls back to Master and
  comes back with the name, and adding a bus in front keeps it.
  `run_e2e.mjs` under `xvfb-run`: the nothreads and the threaded exports (served with COOP/COEP) both end `[AUDIO-CHECK]
  PASS` in headed Chrome, every reverb check agrees with the native run, 5 and 4 convolvers made; what failed were two
  native-side timing checks under a machine at load 20 (`polyphony_all_finished`, `generator_no_skips`, true on the web).
  In Playwright's Firefox (`--browser firefox`) both exports also end `[AUDIO-CHECK] PASS` with every reverb check agreeing;
  the only failures are Firefox's own console warning that float32 blending is unavailable in its WebGPU. Offline,
  `run_tests.mjs --browser firefox` gives 53 of 63 passing, 8 skipped (trap 2.69-p) and 2 occlusion tests failing in the
  moving blocks.
- **Cost** (machine at load 20 or more, so upper bounds). The estimate on an analytic scene: 0.03, 0.09 and 0.37 ms of
  rays at Low, Medium and High; the synthesis 2.0, 3.4 and 5.7 ms and the spectra 1.5, 2.7 and 4.5 ms for a hall's
  impulse response (1.0, 2.0 and 3.5 s), each sliced over the physics frames (16k samples and 24 partitions a frame), so a
  frame spends about 0.4 ms in the trace (320 rays a thread), 0.5 ms in the synthesis or 0.15 ms in the spectra. On the
  physics colliders of the fixture room, whole update on the main thread, trace and synthesis: native 1.0, 0.7 and 1.6 ms
  (Box3D, spin-up of the pool included), nothreads web export 0.1, 0.7 and 2.6 ms (384, 1920 and 7680 rays), at 1, 2 and 4
  updates a second, and an update that sounds like the last costs the trace only. The native convolution per 512 block
  (11.6 ms): 0.09, 0.15 and 0.28 ms for 1, 2 and 3.5 s, which is 0.9, 1.4 and 2.7% of a core (twice that while a crossfade
  runs). The browser: `reverb_cost.mjs` finds `ConvolverNode.buffer =` takes 3.8, 7.7, 16.5 and 25.8 ms on the main thread for
  0.5, 1, 2 and 3.5 s (the browser prepares the partitions there; a hitch, but only when the room changes enough to be
  handed over, and at most every half second), and the audio thread 0.8, 1.3, 2.8 and 5.2% of real time.
- **Hand-off clips.** `webgpu_tests/web_audio/reverb_clips/make_native.sh` (native, Dummy driver capture of the Master bus),
  `reverb_clips.mjs` (web, offline render of the native impulse response and sound) and `reverb_clips/make_video.py`.
- **Not done.** One reverb for the room the listener is in (a sound in the next room gets this room's reverb, less through
  occlusion); no early reflections that depend on the
  source's position; two bands; surround output gets it in the front pair; Safari not run; the browser's `ConvolverNode` setup hitch above has no lever but fewer updates (a
  worklet convolver that prepares in slices would be one).

**Reverb traps (2.69-j to 2.69-q; the coordinator renumbers):**

- **2.69-j. A reverb that waits for a playing sound never finds the room.** The first version found the listener through
  the players that were playing, and a script that started the sound only once the first impulse response had arrived waited
  for ever. The listener comes from any player in the tree.
- **2.69-k. A convolver that is told to fade out needs its own end time.** The slot that becomes the outgoing one carried
  the end of its fade in, so the next housekeeping dropped it half a second early; the test with a delta impulse response
  per delay (which reads the weights of the three) found it.
- **2.69-l. Subtracting a reverb-on clip from a reverb-off clip measures the start time, not the reverb.** The Dummy driver
  starts a sound in a different block each run, so the difference was larger than the reverb outdoors. Use the impulse
  response's own energy (printed by the test) for levels.
- **2.69-m. `head.disconnect()` and `fader.disconnect()` in the web driver drop every output of the node, the reverb send's
  tap included.** The send is reconnected where the occlusion filter and the shelf are made.
- **2.69-n. Clips rendered at the wrong rate play at the wrong pitch.** The first listening clips played 8.8% fast on the
  web (1.47 semitones sharp; the plucked notes measured 240.6, 302.9 and 359.6 Hz against 221.1, 278.2 and 330.4 natively,
  and a clip was 7.35 s instead of 8.00): the sound and the impulse responses came from a native run at its 44.1 kHz mix rate
  and `reverb_clips.mjs` rendered them in a 48 kHz context. The engine was not at fault: on the web the mix rate is the
  context's rate and the impulse response is made at it. Render a clip at the rate its material was made at, and check a
  hand-off by measuring a note, not by ear first. `render()` takes a `rate` now, and two tests run the driver at 44.1 kHz.
- **2.69-o. A `ConvolverNode` refuses an impulse response of another rate than its context's** (`NotSupportedError`), so
  nothing can be quietly resampled there: the engine must keep making them at the mix rate.
- **2.69-p. Firefox has no `OfflineAudioContext.suspend()`**, so a test that changes the driver in the middle of a render
  cannot run there (8 of 63 skip, reported as SKIP; the reverb tests that compare before the impulse response is switched
  still run). Its `BiquadFilterNode` also differs from Chrome's while a parameter automates (the occlusion tests fail by
  0.46 in the moving blocks and match to 5.6e-6 once settled), which trap 2.69-g's model of Chrome does not cover.
- **2.69-q. `AudioEffectCapture` holds 0.1 s by default, and a loop with a click in it makes the level of a short window
  depend on where the window falls.** A level check that waited 1.2 s and read the buffer once read the last 0.1 s and
  varied by 40% between runs. Read it every frame over whole loops (and give it a longer `buffer_length`).

Follow-ups: Box3D rays cost
1.7 to 1.8x Jolt's; profile the threaded contention once the C++ tracer exists (the first numbers above are the C++
tracer's, and show no cliff at 8 threads on Box3D, where GDScript's calls were the contention); a SOFA import for a project's own HRIR
set (`AudioHRTFSet::create_from_grid()` is the hook; the web side takes whatever table C++ gives it); HRTF for the
reverb send and for surround speakers is not done.

**Occlusion traps (2.69-g to 2.69-i; the coordinator renumbers):**

- **2.69-g. `BiquadFilterNode` changes its coefficients every sample while a parameter automates, so a native copy must
  too.** The first native filter recomputed them every 16 frames and differed from Chrome by 3% of every transition
  (the steady state matched to 1e-8, which hid it). A parameter-by-parameter experiment (gain alone matched the formula
  exactly; then the cutoff against a double precision biquad with coefficients per sample, per 8, 16, 32, 64 and 128
  frames, at the start, middle and end of each step) found the per-sample one at 1.6e-7 and every coarser one worse.
- **2.69-h. A lowpass `BiquadFilterNode`'s Q is in dB and the browsers do not all read it alike.** In Chrome (checked
  with `getFrequencyResponse()`) Q = 0 gives a 1.0 gain at the cutoff, so a Butterworth needs -3.0103 dB, which is also
  what the spec's formula asks for. Do not try Q = 0 as a Butterworth.
- **2.69-i. A ray that goes through several colliders must not exclude the ones it has hit.** Excluding a hit
  collider's RID is the obvious way to find the next one, and it counts a level modelled as one trimesh as one wall
  however many the ray crosses. Move the origin past the hit instead, and treat a hit on the back of the collider the
  ray just entered (`normal . direction > 0`, same RID) as the way out, which costs nothing.

**HRTF traps (2.69-a to 2.69-e; the coordinator renumbers):**

- **2.69-a. AudioWorklet needs a secure context, and `about:blank` is not one.** `ctx.audioWorklet` is undefined there,
  so the driver reports no HRTF and every worklet test fails identically (the voice never applies). `harness.mjs` serves
  its page from `http://localhost/` through `page.route`.
- **2.69-b. A worklet node is silent until its processor exists on the worklet's thread.** Making one when a playback
  asks gives the start of the sound a gap. The driver keeps 8 made ahead and waits for each one's `ready` message; the
  ready handler must only serve playbacks that have no node yet, or it re-sends every playback's last direction at the
  current time over what was scheduled (this made a test fail in the blocks before it should).
- **2.69-c. Changes made while an `OfflineAudioContext` is suspended reach the worklet a quantum late, now and then.**
  It depends on a race with the render thread (block 7 of 12 was always late, the rest on time); `suspend()` also rounds
  up a time that is a quantum plus a rounding error. For a test, schedule every `AudioParam` event before
  `startRendering()` (`playback.setHrtf(..., when)`).
- **2.69-d. A generated file named `*.gen.h` is git-ignored.** `thirdparty/sadie_ii/sadie_d1_hrtf.h` is committed
  because it cannot be rebuilt without the 38 MB download.
- **2.69-e. A top-level `const` in `library_godot_audio.js` does not reach the export.** Emscripten copies the library's
  function bodies, not the module scope around them, so `HRTF_WORKLET_SOURCE` was undefined in the page (the test
  harness loads the file whole and passed). It lives inside `GodotSampleDriver()`.
- **2.69-f. Resampling a minimum-phase filter cuts its pre-ringing.** Sampling the band-limited reconstruction from
  t = 0 loses what rings before the first tap (29% of the low frequencies at 96 kHz). The resampled filter starts a few
  samples early (`AudioHRTFSet::get_resample_lead()`).

### 2.70 NVIDIA DLSS on native Vulkan: Super Resolution, Ray Reconstruction (design), Frame Generation (work task 106)

Requested by the racing-game session, approved by the user, 2026-12-06. Native Linux, Vulkan, Forward+, RTX 4080 SUPER
(driver 620.73). Not WebGPU: the web build must keep compiling and baking, and does (nothing here is built without
`dlss=yes`, and `drivers/webgpu` never sees it).

**Licence, and where the code lives (decision).** The SDK is the NGX SDK in `github.com/NVIDIA/DLSS`, under the
"NVIDIA RTX SDKs LICENSE" (v. March 14, 2024; the file is `LICENSE.txt` there, mirrored beside the libraries by
`install_dlss.py`). Clauses the decision rests on:
- 1c: the SDK may be distributed only "as incorporated in object code format into a software application", and 2a says
  that application must have "material additional functionality, beyond the included portions of the SDK". So the
  headers (source) cannot be republished at all, and the libraries only inside an application.
- 4b: "you may not copy, sell, rent, sublicense, transfer, distribute, modify, or create derivative works of any portion
  of the SDK" except as the licence says, and not as a stand-alone product. A vendored `thirdparty/nvidia-ngx/` in this
  public repository would be exactly that.
- 4e: the SDK may not be used "in any manner that would cause it to become subject to an open source software
  license", for example one that makes it "redistributable at no charge". A GitHub release of this fork (MIT) with the
  SDK linked in would have to carry NVIDIA's terms over the whole binary (2c asks terms "at least as protective").
- Supplement 1: for NVIDIA GPUs only. Supplement 4: tell NVIDIA before the commercial release of an application that
  uses it (https://developer.nvidia.com/sw-notification). 8.2: the code that calls it is the user's own.
Consequences: (1) **no NVIDIA file is committed or shipped by the fork, and no GitHub release contains DLSS.** (2) The
integration code is our own (calls into NGX through its public API, no copied sample code) and lives in this repository:
`drivers/vulkan/dlss_vulkan.{h,cpp}`, behind `#ifdef DLSS_ENABLED`. (3) `scons dlss=yes` needs the SDK, fetched from
NVIDIA's own repository by `misc/scripts/install_dlss.py --accept-nvidia-license` into `bin/build_deps/dlss` (same place
as AccessKit; only what is needed, every file against a pinned SHA-256; it refuses to run without the flag, which is the
user accepting NVIDIA's licence). A private overlay repository is therefore **not** needed: the fork carries no
restricted file. (4) Whoever ships a game with DLSS builds an export template with `dlss=yes` themselves, ships
`libnvidia-ngx-dlss.so.<ver>` (the `rel` one, from `bin/build_deps/dlss/lib/rel`) beside the executable, tells NVIDIA, and
puts NVIDIA's terms in their EULA (2c). The public engine side is vendor-neutral and exists without the SDK: the
`Viewport.SCALING_3D_MODE_DLSS` mode, `dlss_quality`, `RenderingServer.is_dlss_supported()` and
`RenderingDevice.SUPPORTS_DLSS`; with no SDK `is_dlss_supported()` is false and a viewport that asks for DLSS renders
with FSR 2 (one warning).
Streamline (`NVIDIAGameWorks/Streamline`, MIT headers) was looked at and is **not** used: it ships Windows binaries only
(its releases and `external/ngx-sdk/lib` hold `Windows_x86_64` and nothing for Linux), so it cannot reach this platform.

**Frame Generation on Linux Vulkan: available, through NGX directly (not Streamline).** Evidence (a standalone probe
against the 620.73 driver, not the engine; the `libnvidia-ngx.so` core ships with the driver, the model libraries come
with the SDK): `NVSDK_NGX_VULKAN_GetFeatureRequirements` answers `FeatureSupported = 0` (supported) with
`MinHWArchitecture` 0x190 (Ada) for `NVSDK_NGX_Feature_FrameGeneration`; the capability map has
`FrameGeneration.Available = 1`, `FrameGeneration.FeatureInitResult = 1`, `DLSSG.MultiFrameCountMax = 1` (2x only: the
4080 SUPER has no multi frame generation, as expected), `SuperSampling.Available = 1`,
`SuperSamplingDenoising.Available = 1` (Ray Reconstruction); and `NGX_VK_CREATE_DLSSG` and `NGX_VULKAN_CREATE_DLSS_EXT1`
both return success on a real command buffer that submits and idles cleanly, and two `NGX_VK_EVALUATE_DLSSG` calls on
real 1920x1080 images (a reset frame, then a normal one) return success and the queue submits and idles with no error.
That shows the call chain runs on this driver; whether the interpolated image is any good is not judged yet. The SDK's own guide still lists
Windows 10 as the OS, and puts the presenting on the application (the SDK does not pace: the game presents the
interpolated frame between two real ones, with consistent spacing). So the plan below is real work, not a switch.

**API (all of it exists in a build without the SDK; only `is_dlss_supported()` changes).**
- `Viewport.SCALING_3D_MODE_DLSS` (= `RenderingServer.VIEWPORT_SCALING_3D_MODE_DLSS`, value 6, after NEAREST so no
  existing value moves; also in `rendering/scaling_3d/mode`, whose editor list shows it only in a `dlss=yes` build).
- `Viewport.dlss_quality` / `RenderingServer.viewport_set_dlss_quality()` and `Viewport.DLSSQuality`
  (`DLSS_QUALITY_DLAA, _QUALITY, _BALANCED, _PERFORMANCE, _ULTRA_PERFORMANCE`; project setting
  `rendering/scaling_3d/dlss_quality`). The level fixes the render scale (1, 1/1.5, 1/1.724, 0.5, 1/3, NVIDIA's table),
  so `scaling_3d_scale` is ignored by DLSS; dynamic 3D resolution still picks the scale when it is on (the context is
  made at the dynamic maximum, as FSR 2's is).
- `RenderingServer.is_dlss_supported()`: build has it, Forward+ on Vulkan, the library was found, NGX reports
  `SuperSampling.Available`. Backed by `RD::SUPPORTS_DLSS` (false on every other driver) through
  `Utilities::has_os_feature("dlss")`.
- `Viewport.reset_temporal_history()` / `RenderingServer.viewport_reset_temporal_history()`: the cut. A camera switch (or
  the first frame) resets by itself, from `RenderSceneDataRD::camera_cut`; a context made new resets too.
- A viewport that asks for DLSS where it is unsupported renders with FSR 2 at the quality's scale, one warning. If NGX
  fails at run time the viewport takes FSR 2 from the next frame. 3D MSAA is switched off, as for MetalFX.

**How it is wired.** `RenderForwardClustered` gets `SCALE_DLSS`, which follows MetalFX's path: `MotionVectorsStore` fills
the velocity buffer for every pixel from depth (FSR 2 derives invalid vectors in its own shader; DLSS needs them
dense), then dynamic objects draw theirs. The frame's graph gets a driver callback (`RD::driver_callback_add`, the
same hook MetalFX uses) that records NGX's evaluate into the Vulkan command buffer, with the resources' barriers
declared (inputs sampled, output storage). Colour is the pre-tonemap `RGBA16F` internal texture, exactly where FSR 2
takes it, so everything after the upscaler (post stack, custom tonemapper, grading, glow, light shafts, motion blur,
Panini) sees the DLSS output as it does FSR 2's. The NGX feature is made inside the first callback (it needs a command
buffer), kept over a reconfigure like FSR 2's context, and released after `vkDeviceWaitIdle`. Instance/device
extensions come from NGX itself (`NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements`: `VK_NVX_binary_import`,
`VK_NVX_image_view_handle`, `VK_KHR_push_descriptor`, and buffer device address, which the driver already enables); the
driver registers them as optional. The DLSS model library is `libnvidia-ngx-dlss.so.<ver>` and is searched in
`GODOT_DLSS_PATH`, the executable's folder, and its `dlss/` folder; the build copies the `dev` one (on-screen indicator,
logs) next to every `dlss=yes` binary (`rel` for template_release).

**Inputs, and what was measured** (scratch scene `dlss-test`: textured ground, thin pickets and wires, a passing car, a
spinning prop; 1280x720, Quality; metric = PSNR/MAE against a 2x supersampled reference, plus a frame-to-frame error
flicker; the camera path is a function of the frame index so every mode renders the same frames):
- **Jitter**: Godot's `taa_jitter` is NDC over the viewport, so pixels = `taa_jitter * render_size / 2` (inside +-0.5),
  y down like the motion vectors. Flipping x, y or both was worse in every case (static scene 27.25 dB as is; 25.5, 24.9,
  24.0 flipped).
- **Motion vectors**: the velocity buffer holds previous minus current in UV; scale `(render_w, render_h)` positive gives
  DLSS's pixels. A negated scale is worse. The store builds them from the *unjittered* cameras, so
  `NVSDK_NGX_DLSS_Feature_Flags_MVJittered` must be **off**: with it on a static frame is visibly soft (25.1 dB, error
  flicker 0.0167) and with it off it is as clean as FSR 2 (27.25 dB, flicker 0.0008, FSR 2's is 0.0012).
- **Depth**: reversed Z, `DepthInverted`. **Exposure**: `AutoExposure` (the model estimates it), not the tonemapper's
  value: the game's custom tonemapper, grading and local exposure make a single exposure number unknowable in the
  renderer, and the colour is linear pre-exposure radiance. A true 1x1 exposure texture is a follow-up (below).
- **Mip bias**: `log2(scale) - 1 + 0.001` for DLSS (NVIDIA's rule), added on top of the viewport's own bias.
- **Reset**: first frame / new context / camera change / `reset_temporal_history()`.

**Results (2026-12-06, after merging webgpu-4.8).** Against the 2x supersampled reference in the scratch scene (Quality,
1280x720, 60 frames each): static camera FSR 2 32.8 dB / DLSS 27.3 dB / DLAA 27.6 dB, mean absolute error 0.0093 / 0.0093 /
0.0070, error flicker 0.0011 / 0.0007 / 0.0005; 8 m/s 29.7 / 25.5 / 25.8 dB; 150 m/s 28.0 / 24.7 / 25.5 dB with error flicker
0.0233 / 0.0219 / 0.0165. So on this scene DLSS is steadier than FSR 2 but scores lower on PSNR, i.e. it resolves the
fine ground grid softer (worth a look at a texture-bias or sharpening setting, not done). In the racing game (full post
stack, 1100 km/h) the difference is the other way and large: FSR 2 Quality smears the roadside and ghosts the craft and
its trails, DLSS Quality and DLAA stay as clean as native TAA (stills and a 15 s video went to the user as look hand-offs
`dlss-vs-fsr-2-at-1100-km-h-in-the-racing-game-gh`, `dlss-vs-fsr-2-vs-taa-over-time-the-first-15-s-of`,
`dlss-quality-levels-on-thin-detail-scratch-fly-o`; the AI craft differ a little between runs, so judge the smear).
GPU time was not measured cleanly: the GPU was shared with other workers (the same shot varied 7 to 49 ms); the lowest of
four samples per mode in the racing scene was TAA 9.3 ms, FSR 2 7.1, DLSS Quality 9.2, Performance 8.9, DLAA 9.1, which
says only that DLSS costs about what native TAA does there. A runtime mix of mode, quality, scale and window size changes
every 20 frames, and a camera cut with `reset_temporal_history()`, run clean. A `dlss=no` build (dev_mode, werror) and a
`dlss=yes webgpu=yes` build (dev_mode, werror) both compile; the former reports `is_dlss_supported() == false` and falls back.

**Super Resolution follow-ups (2026-12-06).** The exposure texture: a context made without auto exposure (the camera does
not use it) gets the environment's exposure as a 1x1 float texture each frame (`EvalParams::exposure`, written by the
CPU, four bytes); a camera with auto exposure keeps NGX's own estimate, because the luminance is metered after the
upscale, from its output, and turning that into a multiplier needs a GPU pass the engine does not have there.
`GODOT_DLSS_AUTO_EXPOSURE=1` forces the estimate, for comparing. Scratch scene, 1280x720, Quality, 60 frames against the
2x supersampled reference: static camera exposure texture 35.36 dB / auto 35.28 dB / FSR 2 33.01 dB / DLAA 38.53 dB;
150 m/s 28.56 / 28.63 / 28.07 dB. So the texture is neutral to a hair better, and **the softness the first worker
measured (27.3 dB static, 24.7 at 150 m/s, worse than FSR 2) was the `dev` library's on-screen indicator in the frame, not
the model**: with the `rel` libraries DLSS Quality beats FSR 2 at every speed tried, and DLAA is 3 dB above Quality. The
texture mip bias was swept with the viewport's own `texture_mipmap_bias` on top of NVIDIA's rule: -1 / -0.5 / +0.5 / +1
give 28.48 / 28.52 / 28.54 / 28.41 dB at speed, all within noise of the default, so the bias stays as it is. There is no
sharpening to tune: the SDK dropped it (`NVSDK_NGX_DLSS_Feature_Flags_DoSharpening` is deprecated). Preset hints are not
set (K is the default for DLAA, Balanced and Quality). Still open: HDR output, XR (falls back to FSR 2), Windows
(`dlss_sdk_path` and its libs are not wired, Linux x86_64 only), auto exposure from the engine's own value.

**Shipping the libraries.** `DLSSExportPlugin` (`editor/export/dlss_export_plugin.*`, built only with `dlss=yes`)
adds the `rel` libraries (`libnvidia-ngx-dlss.so.*`, and `libnvidia-ngx-dlssg.so.*` for Frame Generation) beside a Linux
x86_64 export when the project uses DLSS (`rendering/scaling_3d/mode` is DLSS or frame generation is on; the export option
`dlss/runtime_libraries` is Automatic, Always or Never). They come from `GODOT_DLSS_PATH/rel` or `dlss/rel` beside the
editor (SCons copies them there; `build-linux.sh` installs them beside the app editor), else from the `dev` ones beside
the editor, with a warning that those draw an indicator and a watermark. The export log says the template must be built
with `dlss=yes`, and what NVIDIA asks: tell them before a commercial release (https://developer.nvidia.com/sw-notification)
and carry their terms into your end user licence agreement. Not run end to end here (no export template was built).

**Ray Reconstruction (built 2026-12-07, board task 106).** `NVSDK_NGX_Feature_RayReconstruction` takes the Super Resolution
pass's place and the hardware ray tracing effects' own denoiser's (§2.71). Native Linux Vulkan, Forward+, `dlss=yes`,
needs `libnvidia-ngx-dlssd.so` (`install_dlss.py --accept-nvidia-license --with-rr`) beside the executable or in
`GODOT_DLSS_PATH`.
- **API.** `Viewport.dlss_ray_reconstruction` (bool, `set_dlss_ray_reconstruction()` / `is_dlss_ray_reconstruction_enabled()`),
  `RenderingServer.viewport_set_dlss_ray_reconstruction()`, `RenderingServer.is_dlss_ray_reconstruction_supported()` (DLSS
  supported, `SUPPORTS_RAY_QUERY`, the library found; the `dlss_ray_reconstruction` feature tag), project setting
  `rendering/scaling_3d/dlss_ray_reconstruction`. It does something only with `SCALING_3D_MODE_DLSS`, one view, no VoxelGI and
  at least one ray tracing quality on; otherwise the viewport renders as it does with it off (Super Resolution, our
  denoiser). The editor's 3D view never asks for it. The export plugin ships the dlssd library only when the setting is on.
- **What feeds it** (render size, `RenderForwardClustered`, `render_forward_clustered_raytracing.cpp`, `RaytracingEffects`):
  - *Colour*: the lit, noisy, pre-tonemap image. Each ray tracing pass still traces into its `rt_noisy` texture, but
    `RaytracingEffects::passthrough()` copies it to the texture the scene shader reads in place of `denoise()` (colour
    signals get the same firefly clamp as before, so one stray bright ray does not become a detail the network keeps). Every
    pixel is traced every frame: the interleaved quality levels (a quarter of the pixels per frame, history carries the
    rest) are switched off, because Ray Reconstruction wants independent samples (its guide 3.5). Reflections are the one
    signal that does not go through `passthrough()` unchanged: they are denoised by our filter first, and
    `RaytracingEffects::mix_noisy_by_roughness()` (`MODE_MIX_RAW` in `rt_denoise.glsl`) mixes the noisy trace back in only
    where roughness is under 0.2 (all of it below 0.05), because a rough surface's hit-or-probe reflection biases the network
    (trap 2.70-o). Shadows, ambient occlusion and global illumination still go straight through.
  - *Depth, motion vectors, jitter*: the ones Super Resolution already used. Jitter phases are at least 32 with it on (guide 3.6).
  - *Normals and roughness*: `rt_guides.glsl` turns the depth pass's best-fit view space normals into world space normals
    with the roughness in alpha (`NVSDK_NGX_DLSS_Roughness_Mode_Packed`), sky 0.
  - *Diffuse albedo and specular albedo*: written by the depth pass itself. `MODE_RENDER_RR_GUIDE`
    (`scene_forward_clustered.glsl`) adds two attachments beside normal and roughness: albedo times one minus metallic, and
    the split sum environment term (Karis's analytic fit, with the same f0 as the scene shader). Cleared to 0.5 and 0 for the sky.
    It is the new shader version `SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_RR_GUIDE` in its own group,
    `SHADER_GROUP_RAYTRACING_GUIDES`, with `GROUP_BAKE_REQUIRES_RAY_QUERY`: only enabled when a viewport uses it, never baked
    for WebGPU, and in no precompile table. `SHADER_VERSION_COLOR_PASS` moved from 9 to 10 to make room.
  - *Specular hit distance* plus the world to view and view to clip matrices: `rt_reflections.glsl` (variant
    `WRITE_HIT_DISTANCE`) writes how far each reflection ray went, 65504 for a miss, and the buffer is cleared to 65504
    when reflections are off (probe and sky reflections are at infinity). NGX works the reflection's motion out from it. The
    matrices are row-major as in the frame generation inputs; `GODOT_RR_NO_HIT_DISTANCE=1` leaves the guide out to compare.
- **Frame cost** (RTX 4080 SUPER, scratch scene, 2560x1440 output, DLSS Quality, all four effects at medium; min GPU ms over
  frames 30 to 300, three interleaved rounds, the card shared so only minimums mean anything): raster plus Super Resolution
  1.38, ray tracing plus Super Resolution plus our denoiser 3.12, ray tracing plus Ray Reconstruction 3.14, ray tracing at
  native resolution with our denoiser 5.10. So Ray Reconstruction's network costs about what our filter and the
  interleaving saved did, and it is cheaper than tracing at native resolution. The racing game's frame times were too
  noisy to quote while other workers used the GPU (25 to 90 ms for the same raster frame).
- **Looks.** Stills and a video of ours against Ray Reconstruction, scratch scene and racing game (board look hand-offs
  `rr-look-1` and onward). Reflections hold their detail and sharpness in motion where our filter smears them, and the
  speckles are gone; the hit distance guide made no difference I could see in the orbit video, so the matrix convention
  (view and clip, depth correction as the frame generation inputs) is passed on trust and not proven.
- **Rough reflections darkened or brightened by Ray Reconstruction (board task 125, fixed 2026-12-07).** The racing game's
  road under the craft at the start line came out up to a quarter darker with it on (97k pixels more than 12/255 darker in
  the crop, mean 8.8/255, against 2.9k and 0.5 now); see trap 2.70-o. Shadows, ambient occlusion and global illumination
  at medium measured the same as two runs with it off (within the 1 to 1.6/255 and 2.5 to 6k pixel noise of the race's
  autopilot), so only reflections needed it.
- **Whole-frame flicker with ray traced ambient occlusion and DLSS (board task 125, fixed 2026-12-07).** The user saw a
  flicker in both halves of the Super Resolution against Ray Reconstruction clips (rr-look-4, rr-look-5). The picture's
  mean brightness dipped 2 to 4 levels for three frames in every nine. Bisected per effect: raster, DLSS alone and the
  other three effects with DLSS were steady; ambient occlusion with DLSS dipped 42 times in 130 frames. The ray traced
  passes rebuilt positions from the jittered depth buffer through an unjittered projection; see trap 121.
- **Left:** specular motion vectors for mirrors with a moving reflected object (hit distance only covers the camera's
  motion, plus the object's own through the normal motion vectors); transparent surfaces and particles are not in the
  guides (guide 3.4.10, 3.4.11); the Super Resolution presets stay at the default (preset D, the first transformer model,
  settled the road 3 times faster than the default model in the unfixed state, 5.0 against 1.7/255 over the first 100 frames,
  and has not been looked at for anything else); no XR; Ray Reconstruction with VoxelGI falls back to Super Resolution;
  the global illumination passthrough has the same hit-or-probe shape as reflections had and was not seen to bias (its
  rays do not mix two sources the way a reflection ray and the probe do), but only the race scene was measured; the
  reflection and global illumination rays read last frame's colour, which is the noisy lit image here (a short feedback
  loop the network copes with; switching it off for reflections removed the whole bias in the race, but only because it
  removes the reflections).

**Frame Generation 2x (built 2026-12-06).** The engine renders a frame, NGX invents the one before it, and the Vulkan
driver presents the invented frame at once and the real one half a real frame later. The SDK does not pace, so the work
is in the presenting.
- **API.** `Viewport.dlss_frame_generation` (`Viewport.DLSSFrameGeneration`: `DLSS_FRAME_GENERATION_DISABLED`, `_2X`;
  project setting `rendering/scaling_3d/dlss_frame_generation`), `RenderingServer.viewport_set_dlss_frame_generation()`,
  `RenderingServer.is_dlss_frame_generation_supported()`, `RenderingServer.get_dlss_frame_generation_statistics()`
  (`presented_fps`, `real_fps`, `latency_ms`; empty when it is off). It takes effect on a viewport that is shown on a
  window and renders with DLSS (DLAA for native resolution): the dense motion vectors the interpolation follows come from
  the DLSS path. Unsupported or unable (window size differs from the viewport's, HDR or 10-bit output): nothing happens,
  one warning. `Engine.get_frames_per_second()` and `_process` keep counting real frames.
- **Where the code is.** `RendererRD::DLSSFrameGeneration` (`servers/rendering/renderer_rd/effects/dlss_frame_generation.*`)
  holds the per-viewport textures (two finished-frame copies in a ring, a hudless copy, the interpolated frame) and the
  NGX context; `RenderForwardClustered` hands it depth, dense motion vectors and both cameras after the DLSS upscale and
  asks for the hudless copy once the post stack is done; `RendererViewport::_draw_viewport` draws the canvas a second time
  into its own transparent render target (premultiplied colour and opacity, NGX's `pUI`) and calls `finish_viewport()`
  when 3D and 2D are done. `RenderingDevice::screen_set_generated_frame()` passes the interpolated texture to the swap
  chain (`RDD::swap_chain_set_generated_frame()`, a no-op on every driver but Vulkan). `DLSSVulkan::FGContext` and
  `DLSSVulkan::FramePresenter` (`drivers/vulkan/dlss_vulkan.*`) are the NGX feature and the presenter.
- **Presenting.** In `command_queue_execute_and_present()`, after the frame's commands are submitted: acquire a second
  swap chain image, blit the interpolated texture into it in a small command buffer of the presenter's own, present it;
  the real image's present is handed to the presenter's thread, which waits for the GPU to finish the copy, then until
  half the smoothed real frame interval has passed, then presents it. The main thread never sleeps, so a CPU-bound game
  still gains. A swap chain with frame generation on is made with two extra images; the image count is recreated when
  the setting changes. A frame without a valid interpolated partner (first frame, NGX failure, a window resize) flushes
  the presenter and presents as usual.
- **Interface.** `hudless` (the 3D image after post, before any 2D) and `ui` go to NGX with the feature created for user
  interface recomposition, so the HUD is drawn once per real frame and not smeared by the interpolation. A canvas item
  that reads `SCREEN_TEXTURE` sees an empty target in the second pass.
- **Cameras.** Row-major NGX layout is Godot's column-major `Projection::columns` copied as they are; the depth
  correction is the one FSR 2 uses; matrices are without jitter and the jitter goes in on its own. `reset` comes from the
  same place as DLSS's (first frame, `reset_temporal_history()`, a camera switch, a gap of frames), so a cut does not
  blend. NGX's `mvecScale` is the render size in pixels (the guide's pixel units, not the header comment's normalised
  ones): the interpolated frames follow the motion, which a wrong scale would not.
- **Not done.** Multi frame generation (the 4080 SUPER has 2x only), HDR, a window whose size is not the viewport's, a
  motion blur halved for generated frames (the guide asks it; set the camera's blur lower yourself), Reflex or
  `VK_NV_low_latency2` to claw the extra half frame back, `present_wait` pacing (the pacing is from the GPU finishing
  the copy), VRR-aware pacing.

**How it was measured.** Xvfb cannot present a Vulkan swap chain (no DRI3), so the work runs in a private headless GNOME
Shell (`dlss-fg/wl.sh` in the scratchpad: `gnome-shell --headless --wayland --virtual-monitor 1920x1080` on its own
socket and dbus session, Godot `--display-driver wayland`); the user's desktop is never touched. That compositor offers
FIFO only (`--disable-vsync` falls back to V-Sync enabled), is not locked to a refresh rate, and has no real display
behind it, so frame pacing against a vblank is NOT verified; what is measured is real vs presented frame counts, the GPU
completing each copy, and the engine frame start to the real frame's present call (`GODOT_DLSS_FG_LOG`, below).
Debug switches (all environment variables, none of them needed in use): `GODOT_DLSS_FG_LOG=<file>` writes one line per
frame (`fg|plain frame_start_us gpu_done_us presented_us`), frame generation off included; `GODOT_DLSS_FG_PASSTHROUGH=1`
runs everything but the extra present (the cost of the NGX work alone); `GODOT_DLSS_FG_DUMP=<dir>` with
`GODOT_DLSS_FG_DUMP_RANGE=a-b,c-d` writes the real and the generated frames as PNGs; `GODOT_VULKAN_HEADLESS_SURFACE=1`
presents to `VK_EXT_headless_surface` (X11 build only; it crashed inside the NVIDIA driver at
`vkGetPhysicalDeviceSurfaceSupportKHR`, so it is useless here; the Wayland route works).
**Frame Generation results (2026-12-06, RTX 4080 SUPER, driver 620.73; the GPU was at 100% from other workers the whole
time, so every figure is the best of three runs and the spread is large).**
- Presented frames are 2.0 times the real ones, every second. Racing game, 1280x720, DLSS Quality, best of 3: off 51 fps
  (engine frame start to the GPU finishing it, lowest run 14.5 ms); on 43 real / 86 presented fps (frame start to the real
  frame's present, lowest run 30.9 ms). Light scratch scene, same settings, best of 3: off 329 fps, on 268 real / 611
  presented (the NGX work alone, `GODOT_DLSS_FG_PASSTHROUGH=1`: 352 fps, so the evaluate, copies and the second 2D pass
  are cheap there; the rest is the presenter and the compositor), latency median off 2.4 ms, on 5.5 ms at the best run.
  The extra latency is the half real frame the real image waits, plus a little; it is not hidden by Reflex.
- Image: the scratch scene is deterministic, so a run at 120 fps is the truth for a run at 60 fps with the generated
  frames. Against it the generated frame is 23.4 dB, the previous real frame 20.9, the next 20.9 and a 50/50 blend 22.7:
  NGX beats copying and blending. In the racing game the generated frames at the start straight and in the corkscrew are
  the in-between pictures; the HUD stays sharp (user answered the look hand-off `dlss-fg-look-1`: looks good). A lap
  timer digit that changes between two frames doubles up in the generated one.
- A runtime mix (modes, quality levels, window sizes every 20 frames) with frame generation on, and switching it off and
  on every second with a camera reset in between, ran with no error. V-Sync off could not be tried (the private
  compositor only offers FIFO).

### 2.71 Hardware ray tracing on native Vulkan: shadows, ambient occlusion, reflections, global illumination `IN PROGRESS` *(request from the racing game, approved by the user; board task 107)*

Native Vulkan, Forward+, `VK_KHR_ray_query` (the RTX 4080 SUPER here). Nothing here runs on the web: the web build compiles
the new code but never creates it, and no ray query shader is baked for WebGPU (below).

**What upstream gives us.** `RenderingDevice` has the plumbing since upstream's "Vulkan raytracing plumbing" (#99119):
`blas_create()`/`blas_build()`, `tlas_create()`/`tlas_build()`, `UNIFORM_TYPE_ACCELERATION_STRUCTURE`, raytracing
pipelines and shader binding tables, and `SUPPORTS_RAY_QUERY`. Nothing at the scene level is in flight upstream (#117166
is non-uniform texture indexing for raytracing pipelines; #122999 and #119869 are GI work in screen and SDF space), so this
builds on the RD layer only. One RD change: `tlas_build()` no longer refuses an instance with no hit shader binding table
range, because an instance traced only through ray queries has none (the same idea as the closed #123093).

**How it is built** (`servers/rendering/renderer_rd/`):
- `effects/raytracing_scene.*`: one BLAS per mesh surface (positions and indices copied once, on the GPU, into buffers made
  with the build input usage, so ray tracing is a pure run time switch and costs nothing at mesh creation), one TLAS per
  scenario rebuilt each frame from the instances the scene cull hands over. Instance mask: bit 7 is "visible to every ray",
  bit 6 is "visible, alpha tested" (see below), bits 0 to 5 are the 20+ render layers folded onto 6 bits and only set when
  the instance casts shadows, so a shadow ray uses the light's folded shadow caster mask, ambient occlusion rays use 0xC0
  and the other rays 0x80. Unused structures are freed after 300 frames.
- **MultiMesh** (`RaytracingScene::_update_with_multimeshes()`, `shaders/effects/rt_multimesh.glsl`): a multimesh's
  transforms never leave its GPU buffer. When the scene has multimesh surfaces, the plain instances are written from the
  CPU into a storage buffer (one per frame in flight), one compute dispatch per multimesh surface writes a
  `VkAccelerationStructureInstanceKHR` for each of its transforms (node transform x instance transform x the AABB scale of a
  compressed surface; an instance farther than the quality's distance from the camera gets a null structure reference, so
  it is inactive), and the structure is built from that buffer. New RD calls for it: `tlas_build_from_buffer()`,
  `tlas_instances_write()`, `tlas_instance_size()`, `blas_get_device_address()` (and the driver's
  `acceleration_structure_get_device_address()`, which only Vulkan answers). The highest quality of the four features sets
  the budget: 32768, 98304, 262144 and 524288 instances at low to ultra, 120, 250, 500 and 1000 m, whole multimeshes only,
  nearest first. A scene with no multimesh takes the old CPU path unchanged.
- **Alpha tested surfaces** (`effects/raytracing_alpha.*`, `shaders/effects/rt_alpha_inc.glsl`): a surface whose shader uses
  `ALPHA_SCISSOR_THRESHOLD` or `ALPHA_HASH_SCALE` and a texture named like StandardMaterial3D's albedo goes in with the
  instance flag `FORCE_NO_OPAQUE` and mask bit 6 (`MASK_ALPHA`), so a ray query stops at each of its triangles and the shader
  tests it (`RT_ALPHA_TRACE`, a macro: glslang refuses a ray query as an `inout` parameter, trap 2.71-i). The instance's custom
  index is its entry in a table (one per mesh surface and material): where its indices and first UV set sit in a pool buffer
  (the mesh's index buffer and attribute buffer, copied as they are once), the material's UV scale and offset, the threshold
  (`alpha_scissor_threshold`, 0.5 otherwise) and the albedo alpha, and a layer of a 512x512 R8 mask array holding the albedo
  texture's alpha (resampled by a compute pass once per distinct texture, 63 at most). Only the shadow and ambient occlusion
  passes test alpha (set 1 of their shaders); reflections and global illumination use 0x80 and never see these surfaces.
- **Shaders that cut holes in code** (2026-12-07, for the racing game's foliage): a ray query cannot run a shader's
  `discard`, so such a surface stays out of the scene unless it declares one of two uniforms. `uniform sampler2D
  rt_alpha_mask;` (coverage in alpha, first UV set; optional `rt_alpha_threshold` and `rt_alpha_uv_transform`, UV * xy + zw;
  `repeat_disable` on the mask clamps it half a texel in) makes it alpha tested against that mask while raster keeps its
  `discard`. `uniform bool rt_treat_as_opaque = true;` puts it in as solid, for holes no UV mask holds (3D noise canopies, a
  town shader whose only discard is a fence branch). Unset parameters take the shader's declared default, and an unset mask
  with `hint_default_white` is full coverage. Checked on the foliage scratch scene: the masked shader's RT shadows match
  StandardMaterial3D's except at leaf edges, opaque gives solid cards, neither uniform gives no leaf shadows (`rt-mask-look-1`).
- `renderer_scene_cull.cpp`: `_gather_raytracing_instances()` lists every visible mesh of the scenario (not only the
  culled ones: an off screen caster matters), only when the viewport has a feature on and the renderer says it wants them
  (`RendererSceneRender::raytracing_wants_scene()` / `raytracing_set_scene()`, default no-ops for the other renderers).
- `forward_clustered/render_forward_clustered_raytracing.cpp`: the glue. Which surfaces are traceable (opaque, not alpha
  tested, not skinned), the quality tables, and one small call per effect from `_pre_opaque_render()`.
- `effects/raytracing_effects.*` and `shaders/effects/rt_*.glsl`: the trace passes (`rt_shadows`, `rt_ao`,
  `rt_reflections`, `rt_gi`) and a shared denoiser (`rt_denoise`: temporal accumulation with depth validated
  reprojection, then an edge stopping a trous filter whose signal term tightens as the history grows).
- **Every feature writes the texture its raster twin already writes, so the scene shader needs no new binding**: shadows
  go into the contact shadow texture array (`sscs_buffer`, binding 37: directional lights take the first layers, ray
  traced omni and spot lights the layers after them), ambient occlusion into the SSAO texture, reflections and global
  illumination into their own textures bound in place of the SSR and SSIL ones. Switching a feature off falls straight
  back to the raster effect. WebGPU's 48 sampled textures per stage are not touched.

**API.** `Viewport.set_raytracing_quality(feature, quality)` / `get_raytracing_quality(feature)`, properties
`raytracing_shadows`, `raytracing_ambient_occlusion`, `raytracing_reflections`, `raytracing_global_illumination` (enum
`Viewport.RaytracingQuality`: Off, Low, Medium, High, Ultra), `Viewport.is_raytracing_supported()`,
`RenderingServer.viewport_set_raytracing_quality()` and `RenderingServer.is_raytracing_supported()`, project settings
`rendering/raytracing/<feature>/quality` for the main viewport at startup. Ambient occlusion, reflections and global
illumination replace the backend of SSAO, SSR and SSIL, so the Environment's switch and settings for that effect still
apply (radius, intensity, power; SSIL radius and intensity); shadows need no Environment.

**Bake safety.** The scene shader's two ray tracing blocks sit behind `RT_SHADOWS_SUPPORTED`, a general define set from
`has_feature(SUPPORTS_RAY_QUERY)` and refreshed through `add_general_defines_refresh_callback()`, so the bake answers as
the WebGPU target (no ray queries) and the shipped WGSL is unchanged. The `rt_*` shaders each sit in a group with the new
bake requirement `GROUP_BAKE_REQUIRES_RAY_QUERY` (unmet for WebGPU in `ShaderBakerExportPlugin`), and are listed in no
precompile table. `shader_rd.h` and the baker changed, so the shader toolchain id changed: refresh
`webgpu_tests/bake_key/reference.txt` (`WRITE_REFERENCE=1`) with the web templates built, which this branch did not do.

**Denoiser hand-off for DLSS Ray Reconstruction (task 106).** Each feature keeps a context in the render buffers
(`rb_rt_shadows`, `rb_rt_ao`, `rb_rt_reflections`, `rb_rt_gi`) whose `rt_noisy` texture (RGBA16F, one layer per light for
shadows) is the unfiltered signal, written by the trace pass and read by `RaytracingEffects::denoise()`; to bypass our
filter, skip that call and read `rt_noisy`. Its channels: shadows r = visibility, g = mean occluder distance;
ambient occlusion r = ambient light, g = mean hit distance; reflections rgb = premultiplied colour, a = coverage;
global illumination rgb = bounce light, a = ambient replaced. The guide buffers are the renderer's own: depth
(`RenderSceneBuffersRD::get_depth_texture()`), view space normal and roughness (`RenderBufferDataForwardClustered::
get_normal_roughness()`, roughness decoded as `rt_decode_roughness()` in `rt_common_inc.glsl`), and the camera matrices
(`RTSceneData`, current and previous frame). Motion vectors are not used by our filter (it reprojects from depth), so
task 106 would turn them on for the viewport itself.

**Frame cost** (RTX 4080 SUPER, 2560x1440, a dev build editor, GPU time as the viewport reports it; the card was shared with
other workers throughout, so read these as best cases, +/- a few ms, and see trap 2.71-c). Quality levels: low and
medium trace ambient occlusion, reflections and global illumination for a quarter or half of the pixels per frame (the
denoiser carries the rest), low and medium take any hit along a ray for reflections and global illumination, high and
ultra the nearest.
- Scratch scene (10 meshes, sun and one omni light), raster 1.1 ms: shadows +1.3 (low), ambient occlusion +0.7
  (medium), reflections +0.5 (low), global illumination +0.6 (low); everything on at ultra about +4.
- The racing game (`ar-wing-racing`, 806k triangles over 589 surfaces, raster 7 to 10 ms): ambient occlusion low about +2,
  shadows medium about +4, reflections medium (any hit) about +2, global illumination medium (any hit) about +5.
  **That +80 ms for reflections and global illumination at high was a bug, not the nearest hit** (follow-up, see trap
  2.71-f): meshes imported with compressed attributes were built into the scene from the wrong data, so the structure held
  giant random triangles and a nearest hit had to test all of them. With the fix (min GPU ms over 12 frames at 1440p,
  interleaved runs, the card shared): raster 8.5, reflections medium 8.3, reflections high 9.1 to 10, global illumination
  medium 8.1 to 9.3, global illumination high 9.9 to 10.5, so high now costs about +1 to +2 ms in the game.

- Foliage (follow-up 2, measured one mode per process, minimum over 120+ frames or 40 held shots, trap 2.71-j). Scratch scene
  at 1600x900, high quality, 20000 alpha tested leaf cards in a MultiMesh: raster 0.66 ms, ray traced shadows 1.68 against
  1.38 with the foliage left out (about +0.3), ambient occlusion 1.32 against 1.03 (about +0.3); the structure for 100000
  instances costs about 1 ms (2.05 against 1.1) and 250000 about 1.9 ms. The racing game (the copy with `--hold`, a view
  of the esplanade palms, 2560x1440, medium): raster 4.37 to 4.69, shadows 6.02, ambient occlusion 5.71 to 5.84; its 2235
  multimesh instances (10 surfaces) cost nothing the noise shows (6.12 without them). Every alpha tested leaf in the scratch
  scene passes through the alpha test; the game's palms are opaque, so only the multimesh path is in that number.

**Known limits, in the order they should be closed:**
1. Particles are not in the scene (MultiMesh is, see above; skinned and blend shape meshes are, since the follow-up). GPU
   particles keep their instances in a buffer of the same layout as a multimesh with colour and custom data (stride 5 vec4s,
   zero transforms for the dead ones), so the compute pass would take them as they are; what is missing is the draw passes
   (each has its own mesh, and a surface cache does not say which) and trails. Most particles are translucent quads, which
   stay out anyway. MultiMeshes with an indirect command buffer count all their instances. A multimesh over its budget is left
   out whole, and one more than 524288 instances never gets in at any quality.
2. Alpha testing covers shaders that cut with `ALPHA_SCISSOR_THRESHOLD` or `ALPHA_HASH_SCALE` (StandardMaterial3D's scissor and
   hash) and name their albedo texture like it (`texture_albedo`, anything with "albedo", or their one source colour texture).
   Hash is tested as a threshold of 0.5, vertex colour alpha and triplanar mapping are ignored, a texture whose content changes
   after the first frame keeps its first mask, and `discard`, depth prepass alpha and translucent surfaces are left out. Only
   shadows and ambient occlusion see these surfaces; making reflections and global illumination test alpha is the same macro
   in their shaders plus mask 0xC0, left out because a reflected leaf card needs its hit colour right, which is limit 3.
3. Reflections and global illumination take their colour from the last frame where the hit is on screen. A surface the
   camera cannot see (behind the camera, or hidden) falls back to the probe or sky for reflections and adds nothing for
   global illumination. **Decision (follow-up): kept as it is.** Shading an off-screen hit from the surface's average
   albedo and a flat sun term would be a guess without the triangle's normal or its texture, and it would disagree with the
   lit picture the rest of the frame shows, which reads worse than the probe. The way to do it properly: enable
   `VK_KHR_ray_tracing_position_fetch` (a geometric normal at the hit, with a BLAS flag `ALLOW_DATA_ACCESS` that
   `RD::AccelerationStructureFlagBits` does not have yet), a per instance table of albedo, emission and a texture handle
   filled each frame beside the instance list, one shadow ray to the sun, and the same probe fallback for the ambient
   term. Or a world space radiance cache fed by the last frame, which also catches what is behind the camera.
4. Shadow maps still render for ray traced lights (volumetric fog, light shafts and transparent surfaces read them).
5. A mesh surface edited in place (`surface_update_vertex_region`) bumps a counter (`Mesh::Surface::geometry_version`) and its
   structure is copied and rebuilt on the next frame (done in the follow-up). Edits that bypass that call do not show.
6. XR (multiview) is skipped with a warning.

### 2.72 Virtualized geometry (a Nanite-style cluster DAG) on native Vulkan Forward+ `PHASE 2 DONE 2026-12-07` *(user request, lowest priority of three; work task 108)*

Very high-poly meshes drawn with a triangle count that follows the screen, not the mesh. Opt-in per mesh, switchable
per viewport at run time, and the normal mesh path is the fallback whenever it is off or the GPU can't do it. Native
Vulkan Forward+ only: WebGPU never sees any of it (the RD side is created only when the driver reports
`SUPPORTS_VIRTUAL_GEOMETRY`, which only the Vulkan driver does; the shader is not in `wgsl_precompile.py`'s list).

**Design (phase 1, as built).**

- **The data is a cluster DAG, stored beside the surface.** At import, the surface's triangles are cut into clusters of
  up to 128 triangles (`meshopt_buildMeshlets`). Then, level by level, the clusters are grouped four at a time
  (`meshopt_partitionClusters`), each group is merged, simplified to half (`meshopt_simplifyWithAttributes`, vertices
  shared with other groups locked so the groups' borders never move, which is what keeps the cut crack-free) and cut into
  new clusters, until one is left. Every cluster keeps: its own bounding sphere (frustum and occlusion tests), the
  **LOD sphere and error** of the group that made it (`self`) and of the group that consumed it (`parent`), both
  monotonic up the DAG, plus its triangle range. A cluster is drawn when its projected `self` error is under the
  threshold and its `parent`'s is not, so every cluster of a group decides the same way and the drawn set is always a
  consistent cut. Simplification only ever picks existing vertices, so **every level indexes the surface's own vertex
  buffer**: nothing is duplicated except an index buffer (32-bit, all levels, all clusters) and a 64-byte record per
  cluster. Format: `servers/rendering/virtual_geometry_data.h` (a header, the cluster array, the index array, in one
  `PackedByteArray`, stored in the surface under `virtual_geometry`, so it survives save/load and import like LODs do).
- **Where it is built.** `modules/meshoptimizer/virtual_geometry_builder.cpp` (the module that already links the
  library; the vendored meshoptimizer is 1.3 and has everything needed, so no update). Entry points: the scene
  import option **Generate > Virtual Geometry** on a mesh (per mesh, default off, in Advanced Import), and
  `ArrayMesh.generate_virtual_geometry()` for scripts and procedural meshes. Only static triangle surfaces are
  eligible (no skin, no blend shapes, no custom primitive types).
- **Where it draws.** A separate path in new files (`servers/rendering/renderer_rd/virtual_geometry/`,
  `shaders/virtual_geometry/`). The surface stays in the scene as an ordinary element of the opaque render list, so its
  material, shader variants, lighting and the depth prepass all work unchanged. `RenderForwardClustered` makes three
  small edits: before the depth prepass it asks `VirtualGeometryRD` to cull the opaque list's VG elements; the render
  list parameters carry the result; and in the draw loop a VG element binds the cluster index buffer and issues
  `draw_list_draw_indexed_indirect_count` (new in `RenderingDevice`, with a graph instruction, behind
  `SUPPORTS_DRAW_INDIRECT_COUNT`, which Vulkan answers from `VK_KHR_draw_indirect_count`) instead of its normal draw.
  The scene shader isn't touched. The element's instance-data index reaches it the way it does for any element: in the
  push constant on Vulkan (the `firstInstance` trick is WebGPU-only, see trap 2.72-a), in each command's `firstInstance`
  where that path is on. VG elements are never batched with their neighbors (`cant_repeat`), as each is culled
  on its own.
- **Culling.** One compute pass per VG surface, over every (element x cluster) pair, no tree walk (phase 1 pays for
  the whole DAG per instance; a cluster BVH is the next step for very large DAGs). Per pair: the LOD test above (a
  pixel error from the instance scale, the camera distance to the LOD sphere and the projection; orthographic uses a
  fixed pixels-per-unit), a frustum test on the cluster sphere, and a hierarchical-Z test against the **previous
  frame's depth**: at the start of the frame the depth buffer still holds the last frame's depth, so a compute pass
  turns it into a power-of-two min-reduced pyramid (R32F, one per viewport, a named texture of its render buffers) and
  the cull projects each cluster's bounding box through last frame's matrices into it. It is skipped (no test, so
  never wrong) on the first frame, after a resize, with MSAA, in multiview, or when the viewport did not render
  last frame. Fast motion can therefore pop a cluster in a frame late; the test is conservative otherwise (identical
  pixels with and without it on a static camera, 0.04% RMSE while the camera sweeps).
  Survivors append an indexed-indirect command to the element's own region of one shared buffer
  (`atomicAdd` on that element's count); the draw reads the count from the count buffer. The region size is a
  per-element cap (project setting, default 4096 clusters) because an indirect draw's offset must be known on the CPU.
- **API.** `Viewport.virtual_geometry_enabled`, `Viewport.virtual_geometry_error_threshold` (pixels, default 1;
  larger is coarser and faster), `RenderingServer.viewport_set_virtual_geometry()`,
  `RenderingServer.is_virtual_geometry_supported()`, `RenderingServer.mesh_surface_set/get_virtual_geometry()`,
  `ArrayMesh.generate_virtual_geometry()` / `clear_virtual_geometry()` / `surface_has_virtual_geometry()` /
  `surface_get_virtual_geometry_info()`, `ImporterMesh.set/get_virtual_geometry()`, the scene import option
  **Generate > Virtual Geometry** (per mesh, default off), two `Viewport.DebugDraw` values
  (`DEBUG_DRAW_VIRTUAL_GEOMETRY_CLUSTERS`, `_LEVELS`, also in the editor's 3D viewport Display menu), project settings
  `rendering/virtual_geometry/enabled`, `error_threshold`, `max_clusters_per_instance`.
- **What draws through the cull, and what does not.** The camera's opaque list, the **motion list** (the moving surfaces
  FSR 2 and DLSS draw in a pass of their own, with motion vectors from the element's previous transform as for any
  element), **reflection probes**, and since phase 2 the **shadow maps** of directional lights (every cascade), omni
  lights in cube mode (every face) and spot lights. Transparent and alpha-blended surfaces, skinned or blend-shaped
  meshes (not built), multimesh, particles, XR (multiview) and shadow maps made with dual paraboloid projection (omni
  lights in that mode, area lights) draw the normal full mesh.
- **Shadows (phase 2).** Each shadow view is one more entry in the array of views the cull reads (`views[]`, a storage
  buffer; each cull instance names its view), so every shadow view of a batch (`_render_shadow_begin()` to
  `_render_shadow_end()`: the sun's cascades and the spot lights together, one omni cube light on its own) goes through a
  single `VirtualGeometryRD::cull()` in `_render_shadow_process()`, before the passes draw. Frustum planes and camera are
  the light's (a directional light's near plane is dropped: casters between it and the map still shade what is in it);
  the pixel scale is the shadow map's, so the LOD cut follows the **shadow map's texels** (`Viewport.virtual_geometry_shadow_error_threshold`,
  default 1 texel; project setting `rendering/virtual_geometry/shadow_error_threshold`), not what the camera sees. No
  depth pyramid. The shadow pass draws the surface's full vertex buffers (the shadow variant's positions-only buffer has
  other indices), as the depth pass already did. The camera, shadow and motion culls keep their own buffers
  (`VirtualGeometryRD::Context`), because the shadow passes draw between the camera's cull and the camera's draws. A shadow
  view gives an instance a region sized from its size on the map (the many small ones cost little), capped by
  `rendering/virtual_geometry/max_clusters_per_shadow_view` (default 2048); clusters that do not fit are counted by the
  cull and warned about once, so a hole is not silent.
- **Fewer clusters tested.** The clusters of a level sit together in the array, so for an instance in a view the cull can
  tell from each level's smallest own error and largest parent error which levels could hold a drawn cluster, and tests
  only that run of levels (`_cluster_range()`); the region of commands is never bigger than the run. In the 20 x 20 field
  with the sun's shadows the shadow cull tests 4.6 M of 7.8 M clusters. A workgroup adds to the instance's count and to
  the statistics once, through shared counters, not once per cluster.
- **The rendering info says what the GPU drew.** The cull counts clusters and triangles into a small buffer, read back
  asynchronously (`RD::buffer_get_data_async`), and `RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME` (visible and shadow) takes
  the GPU's figure, as of a few frames ago, in place of what the CPU counted for the same elements. Keyed by the viewport's
  render info. A surface that draws at a coarser mesh LOD is left as the CPU counted it.
- **Debug views.** Cluster colour and LOD-level colour, through a small dedicated pipeline: in the debug modes the
  opaque passes skip VG elements, the cull writes each cluster's index as the draw's `firstInstance`, and one extra
  draw list on the colour-only framebuffer (the pattern the VoxelGI debug view uses) draws them flat-shaded.
- **Keeping WebGPU out.** The `VirtualGeometryRD` object, its three shaders and its pipelines exist only when the
  device answers `SUPPORTS_DRAW_INDIRECT_COUNT` (never on WebGPU); the shaders carry the new bake requirement
  `GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT`, which the export baker marks unmet for a target without it, so a web export
  from a Vulkan editor does not bake them; they are not in `wgsl_precompile.py`'s list either. A mesh carrying VG data
  loaded on the web draws normally (the data just rides along in the surface; leave the import option off for web-only
  projects).
- **Later phases (written down, not built).** Cluster BVH so culling is O(visible) (see the limits below). Phase 3:
  streaming: pages of clusters (a group and its parents together) loaded on demand by a feedback buffer of requested
  pages, with the coarsest levels resident, so a mesh needs only its screen-visible detail in VRAM; the index data
  moves to 8-bit meshlet-local triangles plus a vertex table, which also shrinks the blob about 3x. Phase 4: a compute
  software rasteriser for clusters whose triangles are under about 8 pixels, writing a visibility buffer, because a
  hardware raster is wasteful on pixel-sized triangles.

**Status 2026-12-06 (phase 1, native Vulkan, RTX 4080 SUPER).**

Built and working: the builder (`modules/meshoptimizer/virtual_geometry_builder.cpp`, meshoptimizer 1.3 as vendored:
`meshopt_buildMeshlets`, `meshopt_partitionClusters`, `meshopt_simplifyWithAttributes` with locked group borders; a
361,000-triangle surface takes 1.3 s and becomes 9,735 clusters over 13 levels, 9.3 MB), the data in the surface (saves,
loads and imports like LODs; import option and `ArrayMesh.generate_virtual_geometry()` both tested), the GPU cull and
the indirect draw through the ordinary material and lighting path, the previous-frame depth pyramid culling, both debug
views, the viewport API and the class reference. Files: `servers/rendering/virtual_geometry_data.h`,
`modules/meshoptimizer/virtual_geometry_builder.*`, `servers/rendering/renderer_rd/virtual_geometry/`,
`servers/rendering/renderer_rd/shaders/virtual_geometry/` (`_cull`, `_hzb`, `_debug`), and small edits in
`render_forward_clustered.*`, `mesh_storage.*`, `rendering_device.*`/`_graph.*`, `rendering_device_driver_vulkan.*`,
`viewport.*`, `renderer_viewport.*`, `importer_mesh.*`, `resource_importer_scene.cpp`.

Scratch project (rocks of 361,000 triangles, 1280x720, forward+, one directional light, no shadows, best of three
because the GPU was shared; GPU ms is the viewport's measured render time, which includes the cull and pyramid
passes; frame time is not quoted as the hidden Xvfb display caps presentation at about 20 ms):

| Grid | Instances | Triangles, normal path | Triangles drawn, VG | GPU ms, normal | GPU ms, VG |
|---|---|---|---|---|---|
| 10 x 10 | 100 | 36.1 M | 1.43 M | 3.76 | 0.71 |
| 20 x 20 | 380 in view | 137.3 M | 3.59 M | 16.6 | 1.67 |
| 30 x 30 | 817 in view | 295.1 M | 5.97 M | 27.7 | 5.96 |
| 20 x 20, shadows on | 380 in view | 137.3 M + shadow maps | 3.59 M + the full mesh in the shadow maps | 26.3 | 15.4 |

(The "triangles drawn" column for VG is the GPU's own count of what the cull chose, read back with `GODOT_VG_STATS=1`;
the engine's `RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME` still reports the normal path's number for these surfaces, as
the CPU cannot know the cut.) Picture check: the same frame with the occlusion test off and on is identical (RMSE 0);
virtual geometry at 1 pixel against the normal path differs by about 2 to 4% RMSE, fine shading noise spread over the
rocks, no silhouette change; at 24 pixels (very coarse) there are no cracks between clusters of different detail.
The look hand-off `vg-look-1` has stills and clips of each variant.

**Status 2026-12-07 (phase 2, same machine).** Built: the shadow cull above, the motion list and reflection probes
through the cull, the level run, the GPU triangle count in the rendering info, the builder on `LocalVector` (its output
is byte for byte the same: the md5 of the saved resource matches before and after on a 16,000 and a 361,000 triangle
mesh). The scratch project is `webgpu_tests/virtual_geometry` (`light=omni|spot`, `animate=1`, `closeup=1`, `fsr2=1`,
`spin=1`, `probe=1`, `thrs=<texels>`); best of three, GPU ms of the viewport's measured render time, 1280x720, one
directional light:

| Scene | Triangles reported, normal path | Triangles reported, VG | GPU ms, normal | GPU ms, VG |
|---|---|---|---|---|
| 20 x 20 rocks, sun shadows on (380 in view) | 428 M | 12.2 M (3.6 M visible + 8.6 M shadow) | 26.3 | 4.3 |
| the same, shadow error 3 texels | 428 M | 6.6 M | 26.3 | 2.2 |
| 20 x 20, no shadows | 137 M | 3.6 M | 12.6 | 2.0 |
| 10 x 10, omni light shadow (cube) | 92 M | 3.1 M | 8.5 | 0.9 |
| 10 x 10, spot light shadow | 72 M | 3.0 M | 7.0 | 2.1 |

The "20 x 20, shadows on" row of phase 1 read 26.3 ms normal and 15.4 ms VG, mostly the full mesh in every cascade; it is
now 4.3. The GPU was shared, so the no-shadow normal figure moves between runs (16.6 in phase 1, 12.6 now): compare
within a table, not across. Picture checks (RMSE against the normal path, 6% allowed): sun 3.1%, omni 3.2%, spot 3.4%,
FSR 2 with spinning rocks (the motion pass) 2.6%, a reflection probe 2.7%; the close-up stills show no wobble or acne that I could see at the default threshold. The look hand-off `vg-shadow-look-1` has stills of each and clips of the camera sweeping.
Of the 4.3 ms, the shadow cull itself is about 1 ms (GPU stamps "Virtual Geometry Shadow Cull" in `--gpu-profile`; it is
not the thread count that costs, so the level run saved little time, only room), which is the argument for the BVH below.

Known limits (each a deliberate cut, listed so the next phase starts from them):
- Transparent, alpha-blended, skinned and blend-shaped surfaces, MultiMesh, particles, XR, and shadow maps made with dual
  paraboloid projection (omni lights in that mode, area lights) draw the full mesh.
- **No cluster BVH yet.** An instance still tests every cluster of its level run (the cull is O(clusters of the DAG), not
  O(visible)); a level's smallest and largest error span too much geometry for the run to be tight (about 60% of all clusters
  are tested in the field above). A BVH over the DAG (nodes carrying the smallest self error and largest parent error of
  what is below, a traversal that stops at a node the view or the error test rejects) is the next step, and is a format
  change (rebuild existing data). Worth doing when a mesh passes some tens of thousands of clusters, or shadow views multiply.
- Shadow detail follows the shadow map, so a shadow can sit up to the threshold in texels off the surface it shades;
  at 1 texel the usual shadow bias covers it, a coarse value can show as self-shadowing (see the property's description).
- The draw's buffer region has a fixed ceiling: `max_clusters_per_instance` (default 4096) for the camera and the motion list,
  `max_clusters_per_shadow_view` (default 2048) for a shadow view. A mesh close up at a tiny threshold can want more:
  clusters past the room are not drawn and a warning says so once.
- The rendering info's GPU count lags a few frames and leaves a surface at a coarser mesh LOD as the CPU counted it.
- The index data is 32-bit global indices for every level (about 2x the source indices, 20 bytes a draw command): phase 3
  compresses it. No streaming yet: the whole DAG is resident.
- Occlusion is against last frame's depth, no second pass to repair what it culled wrongly, so disocclusion can lag a
  frame. No cone (backface cluster) culling yet; the cluster cones are not stored.
- Precision: single-precision scenes only (`precision=double` is not handled), and LOD error ignores vertex shader
  displacement (wind, displacement maps) and non-uniform scale beyond its largest axis.
Tested by `webgpu_tests/virtual_geometry/run.sh` (the importer path; the rock field drawn normal, virtual geometry, and
virtual geometry without the occlusion test; the same with the sun, an omni light and a spot light casting shadows,
checking that the shadow cull drew something, the picture and that the reported triangles are the GPU's; FSR 2 with
spinning rocks; a reflection probe; all pass on the 4080 under Xvfb) and by a `dev_mode=yes` native editor build
(`warnings=extra werror=yes`).

- The bake-key and web templates were not rebuilt for this change (the shader baker only gained the one requirement
  bit); run `webgpu_tests/bake_key/run.sh` and a web template build before merging to `webgpu-4.8`.

**Traps found in 2.72 (numbered inside the section; the coordinator renumbers on merge).**

- **Trap 2.72-a: Vulkan does not use the firstInstance path.** `API_TRAIT_FIRST_INSTANCE_INDEX` is 0 in the base
  driver and only the WebGPU driver sets it, so on Vulkan the scene shader gets its instance index from the push constant,
  and an indirect command that puts it in `firstInstance` draws the wrong instance data. The cull writes `firstInstance`
  only when the path is on (and the cluster's index in the debug view, which needs `drawIndirectFirstInstance`, enabled
  on the device already). Found by "virtual geometry supported: false" after gating on the trait.
- **Trap 2.72-b: a default sampler has no mips.** `sampler_rd_get_default(NEAREST, ...)` has `maxLod` 0, so
  `textureLod(hzb, uv, 4.0)` quietly reads level 0, the four-corner depth test sees only the corners of a box, and
  visible clusters are culled as occluded (rock silhouettes lost chunks, and stayed lost, because the hole then shows
  nothing nearer). Use `CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS`. Check a culling change by comparing the frame
  with the test off and on: they must be identical on a static camera.
- **Trap 2.72-c: a depth pyramid of a non-power-of-two size drifts.** Halving and rounding 1280x720 down to 1x1 makes a
  texel of a high mip cover a different part of the screen than a normalized coordinate says, so a lookup is not
  conservative. The pyramid is sized to powers of two and mip 0 takes the farthest depth of every depth texel it touches.
- **Trap 2.72-d: measuring on a shared GPU.** Other work on the machine made one run of a pair ten times slower than the
  next (GPU 126 ms against 16 ms for the same frame). Quote best of several runs, GPU time rather than frame time, and look
  at `nvidia-smi` first. Frame time on the hidden Xvfb display is about 20 ms whatever the scene.
- **Trap 2.72-e: `has_environment()` counts an empty variable.** `GODOT_VG_NO_HZB=` with nothing after the `=` still turns
  the pyramid off, so an A/B loop over `1 ""` ran two identical arms.
- **Trap 2.72-f: a positional light draws its shadow map again only when something changed.** A static scene with an
  omni or spot light renders that shadow in the first frames and never again, so a measurement (or the primitives count)
  sees no shadow cost at all and looks as if the shadow cull did nothing. The sun re-renders every frame. Nudge the light
  or a caster each frame (`animate=1` in the scratch project) before timing a positional shadow.
- **Trap 2.72-g: a script that fails to parse leaves the engine running an empty scene for ever.** `var x := args.get(...)`
  on an untyped dictionary is a parse error ("cannot infer the type"); run.sh then waited 18 minutes on a run that was
  never going to quit. Type the variable (`var shadows: bool = ...`), and read the first lines of a hung run's log.
- **Trap 2.72-h: a moving surface is in two render lists and was counted twice.** With FSR 2 or DLSS a surface that moved
  is in the opaque list (depth pre-pass) and the motion list (colour), so the cull of both lists chose its clusters; the
  rendering info had counted it once. Correcting the count for both lists subtracted its normal triangles twice and
  clamped the frame at 0. Only the opaque list's cull corrects the count.
- **Trap 2.72-i: GPU stamps (`--gpu-profile`) are the way to cost one pass.** A timer on the viewport includes everything.
  `RENDER_TIMESTAMP("...")` around a pass, with `godot --gpu-profile`, shows its time; skipping only the dispatch (a
  temporary environment variable) showed the shadow cull's 1 ms is the dispatch, not the buffer updates around it.


### 2.73 AAA gap list for native Vulkan Forward+ `OPEN` *(agreed with the user 2026-12-06; board tasks 109-122, tag `aaa`)*

What a visually spectacular racer that runs well still needs from the engine, in the agreed order (the board tasks
hold the briefs). The racing game (`ar-wing-racing`, 100-250 m/s) is the proving ground. Each item starts by confirming
the gap in the 4.8 tree and checking upstream, then gets its own §2 section with the design.

1. Hitch-free world streaming: sections and texture mips (109). 2. Shader and pipeline stutter: the baker removes the
GLSL compile, not the driver's pipeline compile; 4.4's ubershaders may already hide that, so measure first (110).
3. GPU-driven culling and indirect draws for all meshes (111). 4. Physically based atmosphere with aerial perspective
(112). 5. Ocean and water (113). 6. A deeper GPU VFX system (114). 7. Low latency and frame pacing, NVIDIA Reflex (115).
8. Volumetric clouds (116). 9. Terrain and foliage at scale (117). 10. Async compute (118). 11. FSR 3 and XeSS (119).
12. Weather and wet surfaces (120). 13. Long-distance shadows (121). 14. HDR output on Linux (122).

### 2.74 Hitch-free world streaming: section loading and upload pacing on native Vulkan `BUILT 2026-12-07, release-build numbers still to take` *(AAA item 1, board task 109)*

The brief was "Godot loads a scene whole and keeps every texture resident". Checked against this tree (4.8 base), that
is half out of date, so the section is mostly about what is *still* missing.

**What upstream already has (confirmed in the tree and with `gh search`, 2026-12-07).**

| Piece | State |
|---|---|
| Texture mip streaming: `modules/texture_streaming` (`TextureStreaming` singleton), `StreamedTexture2D`, the "Texture2D Streamed" importer, shader feedback buffers in Forward+ and Mobile, `rendering/textures/streaming/*` (enabled, budget, min/max LOD, ops per second), `flush_texture_streaming()` | merged, godot#113429 (2026-08-27), fixes in #123656, #123662, #125910; experimental, off by default, turning it on needs a restart |
| Async `ResourceLoader` (`load_threaded_request/get`), textures and meshes created from loader threads through `RenderingDevice` transfer workers (`RendererRD::can_create_resources_async()`) | in the engine; open follow-ups #109036 (non-blocking `load_threaded`), #120336 (loader deadlock), #104008 (token leak) |
| Mesh streaming (godot-proposals#6109), level/world streaming (#1197, #2889, #7144, #11728 world partition), virtual/sparse textures (#1834) | proposals only, nothing merged |

So there is no gap in texture mip streaming itself, and the first attempt at the brief's numbers showed the same for
loading: a section loaded with `load_threaded_request` is already close to hitch-free. The work below is what the
measurements still found.

**Test rig** (scratchpad `stream/`, not in the repo): 24 generated sections of 250 m, each six DXT 4096 textures with
mips (67 MB), a 20k triangle ground mesh and trimesh body, props and three lights, flown at 250 m/s through a 1920x1080
SubViewport inside a 160x90 window on Xvfb, RTX 4080 SUPER, **dev build** (no optimisation, so absolute times are
several times a release build's; the shape is what counts). The "light" set has 85 nodes a section, the "heavy" one 500
(400 props, 100 box bodies). Per-frame times come from `GODOT_HITCH_LOG=0` (below), five or more interleaved runs per
configuration, medians quoted.

Two things about the rig cost most of the time, and are worth knowing before reading any number:

- **Xvfb has no DRI3**, so `vkQueuePresentKHR` blocks until the GPU has finished the frame and copied it to the X
  server: 1 to 10 ms of every section frame, on the main thread, that a real display does not charge. It is the
  `vk_present` slot in the log, and the first tables here were wrong until it was split out (the 3 to 5 ms "submit
  the uploads" spike was this).
- **The machine was busy** (load average 25 to 35, other workers' builds), which moves wall-clock percentiles by
  2x between identical runs. The main thread's own CPU time per frame (`cpu` in the log, `CLOCK_THREAD_CPUTIME_ID`)
  does not care who else is running, so that is the number used. Blocking waits then show up only in the wall columns.

**Where a frame spike came from, stock threaded loading** (the `[hitch]` line shows the main thread's time in each
piece):

| Cause | Where | Size (dev build) |
|---|---|---|
| `PackedScene.instantiate()` + `add_child()` of the section in one frame | script process phase | 1.1 to 2.5 ms (85 nodes), 2.5 to 4 ms (500) |
| Freeing a section's textures and buffers in one go | `RenderingDevice::_free_pending_resources` in `_begin_frame` | 2.5 to 6 ms |
| First draw of the new instances: instance updates | `RendererSceneCull::update` (`rs_scene_update`) | about 2.5 ms (500 nodes) |
| First draw of the new instances: render lists, draw lists | `RendererViewport::draw_viewports` (`rs_viewports`) | 4 to 8 ms (500 nodes) on top of the steady 3 ms |
| Anything first used: pipelines, shaders | `render_pipeline_create` | 14 pipelines = 10.7 ms in the first frame only (item 2 of §2.73) |
| Naive synchronous `load()` | main thread | 16 ms (17 MB) to 130 ms (67 MB) a section |

**Result** (heavy set, main thread CPU ms per frame, medians of five runs; the graph is the hand-off `hitch_graph.png`):

| | p50 | p99 | p99.9 | max | frames over 8.3 ms (120 Hz), per 1000 |
|---|---|---|---|---|---|
| `load()` on the main thread (naive, one run) | 2.6 | 4.8 | 49.6 | 56.4 | 3.6 |
| `load_threaded_request` (stock best practice) | 3.05 | 8.2 | 17.1 | 19.6 | 9.5 |
| + upload pacing (`quality = Balanced`) | 2.9 | 7.1 | 20.0 | 22.0 | 9.1 |
| `SectionStreamer`, no budgets | 3.7 | 10.5 | 15.5 | 17.0 | 15.7 |
| `SectionStreamer` + `quality = Balanced` | 3.2 | 7.2 | 9.7 | 11.3 | 5.3 |

The same configurations by wall time minus the present call (so including waits): stock p99.9 14.0 ms, max 22.8 ms,
6.8 frames per 1000 over 8.3 ms; `SectionStreamer` + Balanced 8.1 ms, 9.5 ms, 0.8 per 1000. On the light set (before
the pacing flag was fixed, so `SectionStreamer` with its attach budget only) the stock loader was at p99.9 8.6 ms,
max 9.6 ms, 1.6 frames per 1000 over 8.3 ms, and `SectionStreamer` at 6.0 to 6.7 ms, max 7.3 to 7.9 ms, none over
8.3 ms.

What that says, honestly:

- Each piece alone does little; **together they take about 40% off the worst frames** (p99.9 and max, CPU and wall)
  and nearly all of the frames over a 120 Hz budget, in the dev build. Pacing alone does not help the CPU number
  (it moves GPU copies off the main thread's submit, which this rig mostly hides); the attach budget alone spreads
  the instance work but lets the uploads land together.
- What is left (about 10 ms at the worst, 5 to 8 of it the renderer's own first-draw work for 500 new instances) is not
  spread by the attach budget: it happens when the instances are first drawn, not when they are added, and
  `attach_budget_ms` 0.2, 0.5 and 1.0 measure the same. Closing it needs the renderer to amortise its instance
  set-up, which is not in this change. It is also where a release build will show the least, so the release-template
  numbers are the open item.
- The racing game builds its whole track at start, so it has no streaming spikes to attribute apart from that
  start-up; the numbers are from the synthetic section track, which is what its streamed worlds will look like.
- Texture mip streaming (upstream's) checked separately: six distant 4096 textures held 69.0 MB resident without it
  and 6.0 MB with it, in the same project with `rendering/textures/streaming/enabled` flipped.

**What was built.** Three small, separable pieces, each with a switch, a supported query and a fallback to the stock
path:

1. **Upload pacing** (`RenderingDevice`, `servers/rendering/rendering_streaming_budget.{h,cpp}`). Textures and buffers
   (16 KB and up) created from a loader thread wait for a per-frame byte allowance and are then finished *on the
   loader thread*: the transfer worker is submitted straight away and fenced there, so by the time the main thread
   first draws the resource its copy is long done and `_submit_transfer_workers()` has nothing to wait for. The wait is
   bounded (30 ms, so a loader the main thread is blocking on cannot deadlock) and one resource bigger than the budget
   still passes once per frame. At Balanced the loader threads held 138 uploads (1.5 GB) to at most 11.2 MB a frame
   and waited 1.7 s in total over a 22 s flight. Not used on the web: `RenderingDevice::supports_streaming_pacing()`
   is false where `buffer_map()` is a shadow copy.
2. **Budgeted resource frees** (`RenderingDevice::_free_pending_resources(frame, force)`): stops after a time budget and
   goes on the next time the frame slot comes round; the teardown in `finalize()` forces it. Safe because anything left
   is only freed later than strictly needed. In the runs above it never had to defer at 1 ms (`frees_deferred` 0): the
   2.5 to 6 ms frees were the dev build under load; the code is there for sections with more resources.
3. **`SectionStreamer`** (`scene/main/section_streamer.{h,cpp}`, a `Node`): loads with the threaded loader,
   instantiates on a worker thread, adds the root empty and then the children a few at a time within the per-frame
   budget; unloading removes and frees them the same way. A script on the root that wants its children in `_ready()`
   gets them from `_section_ready()` instead (called once all are in).

Texture mip streaming stays upstream's. What this adds to it is the surface a graphics menu needs:
`TextureStreaming.is_supported()` (not the Compatibility renderer) and `is_enabled()`; a runtime "off" is
`min_lod_override = max_lod_override = 0` plus `flush_texture_streaming()`, documented on `is_enabled()`. Turning it on
stays a restart, because the shaders are built with the feedback writes at start.

**API (house style: runtime switch, project settings, supported query).**

- `RenderingServer.streaming_is_supported() -> bool`, `streaming_set_quality(StreamingQuality)`,
  `streaming_get_quality()`, `streaming_set_upload_budget_mb(float)`, `streaming_get_upload_budget_mb()`,
  `streaming_set_free_budget_ms(float)`, `streaming_get_free_budget_ms()`, `streaming_set_attach_budget_ms(float)`,
  `streaming_get_attach_budget_ms()`, `streaming_get_stats() -> Dictionary`. `StreamingQuality`:
  `STREAMING_QUALITY_OFF` (stock), `_RELAXED` (32 MB, 2 ms), `_BALANCED` (12 MB, 1 ms), `_STRICT` (4 MB, 0.5 ms),
  `_CUSTOM` (what the setters leave behind). Off is the default.
- Project settings `rendering/streaming/quality`, `upload_budget_mb`, `free_budget_ms`, `section_attach_budget_ms`
  (the last three apply with quality Custom).
- `SectionStreamer`: `load_section(path, parent = null, transform = Transform3D()) -> int`, `unload_section(id)`,
  `has_section(id)`, `is_section_ready(id)`, `get_section_state(id)`, `get_section_node(id)`, `get_pending_count()`,
  `get_section_ids()`, `attach_budget_ms` (negative follows the engine setting), signals `section_ready(id, node)`,
  `section_unloaded(id)`, `section_failed(id, path)`, `static is_supported()`; docs in `doc/classes/SectionStreamer.xml`.
- **Virtual geometry phase 3 hook (§2.72):** its page loader calls
  `RenderingStreamingBudget::get_singleton()->try_consume_upload(bytes)` before it uploads a page (false means try next
  frame), so geometry pages share the per-frame byte budget with textures and meshes and show in
  `streaming_get_stats()` as `page_uploads` and `page_upload_bytes`. Nothing calls it yet.
- `GODOT_HITCH_LOG=<ms>` (environment): prints `[hitch]` lines for frames over the threshold (0 = every frame) with
  the physics, process, sync and draw split, the main thread's own CPU time, and its time in each call that can stall
  (`servers/rendering/rd_hitch_stats.h`: RenderingDevice, Vulkan submit and present, the renderer's scene update and
  viewport draws), plus `[gap]` lines for time spent outside `Main::iteration()`. This is how the tables above were made.

**Not done, and why.** Release-template numbers (a long build, and the dev numbers are inflated); the renderer's own
first-draw cost for a section's instances (above); a pop-in measure (how late a section arrives with pacing on: the
bounded 30 ms wait means it never deadlocks, but a Strict budget on a slow disk can arrive after the camera); a
`SectionStreamer` that decides which sections to load from a position (the game does that, with `load_section`); web
(unsupported by design, and the web build was not rebuilt: `drivers/webgpu` sees none of it, but `rendering_device.cpp`
is shared, so a web compile is the check to run before merging).

### 2.75 Shader and pipeline stutter: measured, and the one hitch left is fixed `DONE` *(board task 110; native Vulkan Forward+)*

**Verdict.** The ubershaders and Godot's pipeline cache already cover gameplay: flying the racing game for 90 s (TAA) and for
a whole three-lap race with the finish screen (FSR 2, 200 s), on caches that were empty, never once made the thread that draws
the frame compile a pipeline. What was left was two things, both the first time on a machine: a long first frame when a scene
loads, and a 3 to 5 s freeze the first time the player turns a feature on mid-race (TAA, SDFGI) plus about half a second for
FSR 2 and motion blur. The freeze is gone with `RenderingServer.precompile_pipelines()`; the load cost is what it was, and
now a game can put it behind a loading screen on purpose.

**How it was measured.** `GODOT_PIPELINE_LOG=<file>` (`servers/rendering/pipeline_compile_log.{h,cpp}`, a branch when off)
times every `render_pipeline_create`, `compute_pipeline_create` and every wait for a background compile, says whether it ran
on the thread that draws (`fg`, a hitch) or on a worker (`bg`, hidden), and writes every frame's duration. The harness is
`webgpu_tests/pipeline_stutter/` (`run.sh` redirects Godot's pipeline cache and NVIDIA's `__GL_SHADER_DISK_CACHE_PATH` into a
scratch folder, so the user's own caches are never touched; `analyze.py`, `toggles_report.py`, `plot.py`). Three cache states:
**cold** (GLSL to SPIR-V, Godot's cache and NVIDIA's all empty), **pcold** (SPIR-V kept, both pipeline caches empty: a shipped
game with baked shaders on its first launch) and **warm**. The game was the racing game (a scratch copy; braced GDScript),
autopilot, 1920x1080, with a script that flips graphics settings every 12 s.

| run | first frame (load) | foreground compiles/waits after it |
|---|---|---|
| TAA, cold, 90 s | 34.8 s; 79 foreground waits and compiles, 13.5 s of it | none |
| FSR 2, cold, whole race and finish, 200 s | 25.8 s; 83, 9.2 s | none |
| TAA, pcold | 16.9 s | none |
| TAA, warm | 5.3 s; 53 (10 ms in total) | none |

Gameplay is clean because the loader waits for every material's ubershader, and a specialised pipeline then compiles in the
background while the ubershader draws (only 4 to 16 background compiles, 60 to 900 ms each, in the first minute after load).
The cold load stall is mostly `wait_for_pipeline` (32 waits, 11.2 s): the first frame cannot draw a material without its
ubershader, and the driver's compile of a Forward+ scene shader is 0.6 to 1.4 s each. Nothing but a warm cache shortens
that, so the answer for it is to spend it where the player expects a wait.

**The hitch that was left: first use of a feature.** `RenderForwardClustered` finds out which features are in use while it
renders (`GlobalPipelineData`: motion vectors, normal and roughness, SDFGI, VoxelGI, lightmaps, separate specular,
reflection probes). The first frame that needs one recompiles every surface's pipelines for it and waits for the ubershaders.
Settings toggled mid-race, pcold, before the change:

| toggle | foreground cost | worst frame |
|---|---|---|
| TAA on | 2 waits, 3.7 s (the `SceneForwardClusteredShaderRD:35` variant, 16 of them) | 4,987 ms |
| SDFGI on | 2 waits, 253 ms | 589 ms |
| motion blur on | 5 compute compiles, 54 ms | 502 ms |
| FSR 2 on | 9 compute compiles, 485 ms (largest 136 ms) | 687 ms |
| SSR, SSAO, volumetric fog, light shafts, grain | none | none |

Warm, the same toggles cost 3.5, 1.1, 0.3 and 1.5 ms: the cache holds everything, so this is a first-run problem.

**What was built.** `RenderingServer.precompile_pipelines(features)` names the features a game can turn on; the renderer sets
the same flags it would have set on first use and compiles every existing and future surface's pipelines for them on worker
threads. `RenderingServer.is_pipeline_precompile_supported()` is the query (Forward+ on a driver that compiles on workers; false
on WebGPU, where a compile stalls the calling frame, and on Mobile and Compatibility). `get_rendering_info(RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING)`
counts compiles still running, so a loading screen can wait for `0`. Flags (`PipelineFeature`, a bit field):
`PIPELINE_FEATURE_MOTION_VECTORS`, `_NORMAL_ROUGHNESS`, `_SEPARATE_SPECULAR`, `_LIGHTMAPS`, `_VOXELGI`, `_SDFGI`,
`_REFLECTION_PROBES`, and two that create their compute passes inside the call: `_FSR2` (a throwaway 64x64 context) and
`_MOTION_BLUR`. The counter is `RenderingDevice::get_pipeline_compilations_pending()`, kept by `PipelineHashMapRD`'s task
wrapper (a failed creation never reaches `add_compiled_pipeline()`, so counting there would leak).

Same toggles, pcold, `precompile_pipelines(MOTION_VECTORS | NORMAL_ROUGHNESS | SDFGI | FSR2 | MOTION_BLUR)` at the start of
the race scene (`webgpu_tests/pipeline_stutter/`, images in the board hand-off):

| toggle | foreground cost before | after |
|---|---|---|
| TAA on | 3.7 s, frame 4,987 ms | 13 ms (a 2D blit pipeline), worst frame 304 ms |
| SDFGI on | 253 ms | 0 |
| motion blur on | 54 ms | 0 |
| FSR 2 on | 485 ms | 0 |

Pending drops to `0` about 10 s after the call on this loaded machine; the first frame is 12.8 s without the call and 16.2 and
19.7 s with it (another run with no call measured 16.9 s, so that is inside the noise); warm it is 4.6 s against 5.3 s. The
call costs a few seconds of background compile once per machine and nothing after.

**Limits of the numbers.** The machine ran at a load average near 25 (the other AAA workers' builds), and Xvfb presents
at 8 to 12 fps, so absolute frame times and compile times are about double what an idle machine gives. Which pipelines were
compiled in the foreground, and how many, do not depend on that. DLSS, ray tracing and virtual geometry were measured
afterwards (board task 124, next section).
**Not built:** a recorded playthrough replayed at load (a PSO precache file). The driver's cache already is that for a
machine that has run the game once; replaying would only help the first run, which `precompile_pipelines()` already
moves behind a loading screen without a file to gather, ship and keep in step with the shaders.

**DLSS, hardware ray tracing and virtual geometry (board task 124, 2026-12-07).** Same harness, on the racing game with
`--do=<seconds>:<expression>` added to the scratch copy's `race.gdb` (it runs `Expression` on the root viewport `vp` and logs
a `TOGGLE` line, so `toggles_report.py` reads it): DLSS SR (`vp.set_scaling_3d_mode(6)`), frame generation, then each ray traced
feature at medium (`vp.set_raytracing_quality(0..3, 2)`), then Ray Reconstruction, 12 s apart, from `aa=off` so no motion
vector variant is compiled yet, SSR, SSAO, GI and fog off. `GODOT_PIPELINE_LOG` gained a fifth line kind, `setup`
(`PipelineCompileLog::Scope`): first-use work that is not a pipeline (shader modules, NGX features, a constructor). It is
listed beside the pipelines and not added to them, because it often encloses some. Machine as above (shared GPU, a frame is 80
to 150 ms here), so read the foreground compile column, not the frame times. Before the flags, foreground cost per toggle:

| toggle | pcold: foreground compile, worst frame | cold: foreground compile, worst frame |
|---|---|---|
| DLSS SR (no TAA before) | 3,387 ms (3 waits, largest 3,145), 4,402 ms | 2,489 ms (6 waits, largest 1,669), 9,047 ms |
| DLSS frame generation | none, NGX feature 29 ms | none, NGX feature 26 ms |
| ray tracing, first of the four on | 298 ms of pipelines (14 compute), inside a 321 ms constructor, frame 499 ms | 293 ms inside a 604 ms constructor (the shadows shader module alone 313 ms), 741 to 876 ms |
| ray traced AO, reflections, GI after that | none | none |
| DLSS Ray Reconstruction | 83 ms wait on 35 background compiles, NGX feature 49 ms, 332 ms | 172 ms, NGX 41 ms, 575 ms |
| virtual geometry on (25 sphere instances, 65k triangles each) | none (the cull and depth pyramid pipelines are made at start-up, 22 and 10 ms), flat 19 to 21 ms frames | same |

What that says. **Ray tracing is one cost, not four**: `RaytracingEffects` makes the shadows, ambient occlusion, reflections,
global illumination, denoiser and guide pipelines in one constructor, on the first frame any of them is on; the other three
features then cost nothing (the pipelines exist, only textures are made), so there is one flag, `PIPELINE_FEATURE_RAYTRACING`,
not four. **Super Resolution costs what motion vectors cost**: its 2.5 to 3.4 s are the motion vector variants of every
material (the same ones TAA needs; measured from TAA it is 0, which is why a baseline with TAA on hides it), plus a 38 to 48
ms NGX feature. **Frame generation compiles nothing.** **Virtual geometry compiles nothing on enable**: it needs a draw count
read from a buffer, so its constructor (at start-up) is the only place pipelines are made, and the debug view's pipeline is
the one lazy one. **Ray Reconstruction** adds its own scene shader group (the depth pass with the albedo guides,
`SHADER_GROUP_RAYTRACING_GUIDES`, compiled when enabled) and 35 pipelines per toggle.

New flags (`PipelineFeature`): `PIPELINE_FEATURE_DLSS` = 512 (the motion vector variants, only where DLSS can run),
`PIPELINE_FEATURE_DLSS_RAY_RECONSTRUCTION` = 1024 (enables the guide shader group, compiles the guide, normal and roughness and
motion vector variants, and makes the ray tracing passes; only where Ray Reconstruction can run) and `PIPELINE_FEATURE_RAYTRACING`
= 2048 (the ray tracing constructor, in the call, on the calling thread: about 0.3 s, 0.6 s when the shaders were never compiled on the machine). A flag for a
feature the GPU lacks is ignored without a message. There is no flag for frame generation or virtual geometry, because there
is nothing to compile. The NGX features are not made ahead: a feature belongs to a viewport's render and display size and NGX
makes it inside the first evaluate, with a command buffer, so a throwaway one would warm nothing a real one needs, for 30 to 50 ms.
With `precompile_pipelines(DLSS | DLSS_RAY_RECONSTRUCTION | RAYTRACING)` (3584) at the start of the race scene, same toggles:

| toggle | pcold before | pcold after | cold before | cold after |
|---|---|---|---|---|
| DLSS SR | 3,387 ms, frame 4,402 ms | 8.6 ms (a 2D blit), 153 ms | 2,489 ms, 9,047 ms | 8 ms, 150 ms |
| ray tracing on | 298 ms in a 321 ms constructor, frame 499 ms | 0, 220 ms | 293 ms in 604 ms, 741 ms | 0, 401 ms (noisy) |
| Ray Reconstruction | 83 ms, frame 332 ms | 0, 255 ms (the NGX feature is left) | 172 ms, 575 ms | 0, 571 ms |
| frame generation, AO, reflections, GI | 0 | 0 | 0 | 0 |

The cost moves to the call: the loading frame is 10.4 s with it against 8.4 s without (pcold), of which the ray tracing
constructor is 0.39 s. The cold Ray Reconstruction frame did not improve although its compiles did: that frame also pays for
NVIDIA's own first-run kernels and the run is noisy (another job shared the GPU), so treat that cell as unresolved.
The device lost once, 20 s after Ray Reconstruction came on with frame generation also on, under Xvfb on the shared GPU
(`VK_ERROR_DEVICE_LOST`); a second identical run did not repeat it, and it is not related to compiles.

### 2.76 GPU-driven culling and indirect draws for all meshes `PHASE 1 DONE 2026-12-07, TWO-PHASE OCCLUSION DONE 2026-12-07` *(AAA gap 3; work task 111)*

Godot builds its draw lists on the CPU: a cull walks the scene, every surviving instance becomes a list element, the lists are
sorted, and the draws are recorded. That is the usual limit with thousands of objects. This section extends what virtual
geometry (§2.72) does for clusters, GPU culling and indirect draws, to ordinary mesh instances and MultiMesh instances,
in the camera's passes and the shadow passes. Native Vulkan Forward+ only; it is off by default, per viewport, and the
CPU path is the fallback whenever it is off or the GPU cannot do it.

**The gap, measured (2026-12-07, 4080 SUPER, 1920 x 1080).** A city of 8,100 `MeshInstance3D` (8 meshes from 24 to 9,000
triangles, 8 materials, buildings 3 to 30 m tall on a 6 m grid with streets every seventh row) plus 50,000 tree
instances in four `MultiMesh`es, a sun with four cascades casting shadows. Scratch project
`webgpu_tests/gpu_driven` (arguments in `main.gd`). Times are the viewport's measured CPU time (cull included) and GPU time,
the best of three runs' medians, normal path against `gpu_driven_enabled`:

| Scene and view | CPU ms, normal | CPU ms, GPU driven | GPU ms, normal | GPU ms, GPU driven |
|---|---|---|---|---|
| 8,100 nodes + 50,000 tree instances, from a street, shadows | 6.4 | 7.4 | 6.5 | 2.3 |
| the same, no shadows | 2.6 | 3.1 | 2.6 | 0.32 |
| the same, from above (most of it in view) | 8.4 | 7.7 | 6.6 | 4.7 |
| the same, flying down a street at 72 m/s | 3.6 | 2.7 | 5.3 | 2.1 |
| the same from a street, every building its own material (5,362 draws) | 8.4 | 9.4 | 14.5 | 10.6 |
| the 8,100 buildings as 64 MultiMeshes (125 draws), street | 0.58 | 0.86 | 4.0 | 1.55 |
| the same, from above | 0.54 | 0.81 | 3.9 | 3.0 |
| the same, flying | 0.57 | 0.85 | 3.8 | 1.55 |

(The 10th percentile of 300 frames, best over three runs of each arm run in turn, because the 4080 was shared with other
sessions and the machine's load average sat near 30: the medians of the same runs were up to three times higher for both
arms, 15.3 against 11.2 ms of GPU in the street. Compare within a row. The CPU column is the viewport's measured render
time, cull and recording included, not the frame.) The picture is identical to the normal path's pixel for pixel in the
street, from above, and with the MultiMesh city (RMSE 0), and 0.4% RMSE flying down a street at 72 m/s (49 of 90 frames differ at all, on average 0.05% of the pixels, the worst frame
2.4%), which is the occlusion test's one frame of lag (trap 2.76-a).


Where the CPU goes in the normal path (stage timers behind `GODOT_GPU_DRIVEN_PROFILE=1`, ms a frame, street view with shadows):
scene cull 1.4, building and sorting the camera's lists 2.8, building the four cascades' lists 2.6, recording every pass
0.3 (275 draws: the engine already batches equal elements into one instanced draw). Give every building its own material
(5,300 draws) and recording grows to 6.4, the lists stay about the same. So **the CPU cost is per instance, in the cull
and the list building, and per draw in the recording; it is not in the GPU command stream**.

**What it does not do, and why that is the honest result.** The GPU culling here chooses which instances of a draw
reach the GPU; it does not take the per-instance work off the CPU, because the CPU still culls the scene, builds the
elements and fills the instance data before the GPU can be asked anything. A `MeshInstance3D` scene therefore
spends the same CPU with it on (the stage timers add 0.2 to 1 ms for gathering the bounds), and wins on the GPU: occluded
instances are never shaded, and `MultiMesh` instances are culled one by one for the first time (the engine tests a whole
`MultiMesh` by one AABB). The CPU gain is for scenes made of `MultiMesh`es: the 8,100 buildings as 64 `MultiMesh`es
(one per mesh and material) cost 0.6 ms of CPU against 6.4 ms as nodes, with the GPU doing the per-instance work.
Taking the per-instance CPU work away for plain nodes needs a GPU-resident scene (see "Next").

**Upstream status** (looked up 2026-12-07 through the Gemini Neon research model; the numbers are its and unchecked
by me beyond the engine's own source). Godot 4.4 added `RenderingDevice.draw_list_draw_indirect()` (PR 97247) and
`multimesh_allocate_data(use_indirect)` with `multimesh_get_command_buffer_rd_rid()` (PR 99455), the building blocks for a
user's own compute culling of a `MultiMesh`. There is no GPU frustum or HZB culling of `MeshInstance3D` or `MultiMesh`
in 4.5 to 4.7, `MultiMesh` is tested as one AABB (proposal 10669 asks for per-instance culling), and the indirect
draw with a GPU-written count is an open proposal (13652; this fork added `draw_list_draw_indexed_indirect_count` for §2.72).
Virtualised geometry is proposal 2793, mesh shaders 6822, sub-pixel culling 4799, occlusion by proxy meshes 3914.
Nothing here is upstream; the changes are in new files plus small edits to `render_forward_clustered.*`.

**Design (as built).**
- **What the CPU still does, and what moved.** The scene cull, the render lists and their sort are untouched, so every draw
  keeps its material, its pipeline, its place in the batching order and its depth pre-pass. What the GPU now decides,
  per instance, is whether the instance is drawn: a compute pass runs before the depth pre-pass and writes what to draw
  into buffers the CPU never reads, and the draws read their instance counts from them (`RenderingDevice`'s multi draw
  indirect with a count, §2.72, and a plain indirect draw). When it is off, or the GPU lacks the feature, nothing of
  this runs and the lists draw as before.
- **A run of mesh instances.** The renderer already draws a run of equal elements (same mesh, material and pipeline,
  consecutive in the sorted list) as one instanced draw, element `i + k` reading instance data `base + k`. A thread per
  element tests its world bounds (which `_fill_instance_data()` keeps while the feature is on, since it has the instance
  in hand) against the camera's frustum, last frame's depth and a smallest size; a second pass turns every streak of
  drawn neighbours into one indexed indirect command (`instanceCount` = the streak, `firstInstance` = its start, which
  the scene shader adds to the push constant's base index). A run drawn whole is still one instanced draw; a run half
  hidden is a few. The commands are one multi draw indirect with the count in a buffer (`draw_list_draw_indexed_indirect_count`).
  Instance data is not moved: the scene's instance buffer is a persistent upload buffer the GPU should not write, and
  streaks are what keep instancing without that.
- **A MultiMesh.** One thread per instance, working the world bounds out from the transform in the MultiMesh's own
  buffer (owner transform times instance transform, the mesh surface's AABB). Survivors are packed to the front of a
  buffer of their own (colour, custom data and the previous frame's copy of an interpolated MultiMesh included), the draw's
  `instanceCount` is the survivor count (an atomic on the draw's command), and the element binds a uniform set over the packed
  buffer in place of the MultiMesh's (`transforms_uniform_set` is per element, so nothing in the scene shader changes). One
  instanced draw however many survive. A shader that reads `INSTANCE_ID` keeps its MultiMesh out of this (packing renumbers
  the instances; `ShaderData::uses_instance_id`), as do 2D transforms, indirect MultiMeshes, particles and fewer than 16
  instances; `rendering/gpu_driven/max_instances_per_draw` (default 262,144) caps the packed copy (a buffer the size of
  the MultiMesh per draw per view).
- **Passes.** The opaque list's depth pre-pass and colour pass share one cull; the motion list (what FSR 2 and DLSS draw
  moving surfaces in) has its own; every shadow pass of a batch of lights (cascades, spot lights, cube faces) goes
  through one `_gpu_driven_shadow_cull()` like virtual geometry's. The depth pre-pass of a GPU-driven draw uses the
  surface's full vertex buffers, not the shadow variant's position-only ones (the commands carry one index count), as
  virtual geometry's draws do. Shadow passes cull `MultiMesh` casters against the light's frustum (a directional light's
  near plane dropped, so casters between it and the map stay) and nothing else; mesh instance casters in a shadow
  pass are culled against the shadow map's own depth (see "Mesh instance shadow casters" below), not the camera's, which
  would be wrong for a shadow caster, and not against the frustum, which the CPU's cull has done exactly.
- **Quality.** `Viewport.gpu_driven_quality`: `GPU_DRIVEN_QUALITY_FRUSTUM` (the camera's frustum, and the frustum of each
  shadow map for a MultiMesh), `GPU_DRIVEN_QUALITY_OCCLUSION` (default; also a depth pyramid, in two phases around the depth
  pre-pass, see "Two-phase occlusion"; where that cannot be done, the previous frame's depth, built once per frame by
  `VirtualGeometryRD::build_depth_pyramid()` and shared with virtual geometry), and
  `GPU_DRIVEN_QUALITY_MAX_CULLING` (also nothing under about three quarters of a pixel). The occlusion test looks up
  the box's screen rectangle, grown by how far its centre moved since last frame, in the pyramid's farthest depth.
- **Off, unsupported, excluded.** Off by default. `RenderingServer.is_gpu_driven_supported()` is true where the device
  reads a draw count from a buffer (`SUPPORTS_DRAW_INDIRECT_COUNT`: native Vulkan); the object and the shader exist
  only then, and the shader carries `GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT`, so a web export never bakes or
  converts it. It does not touch transparent or alpha-blended surfaces, skinned and blend-shaped meshes, particles,
  virtualised geometry (its own cull), emulated point size, reflection probes, XR, the firstInstance path of the web
  drivers, or the debug views of virtual geometry; those draw as they always did.
- **API.** `Viewport.gpu_driven_enabled`, `Viewport.gpu_driven_quality` (`Viewport.GPUDrivenQuality`),
  `RenderingServer.viewport_set_gpu_driven()`, `RenderingServer.is_gpu_driven_supported()`
  (`RenderingServer.ViewportGPUDrivenQuality`), project settings `rendering/gpu_driven/enabled`, `.../quality` and
  `.../max_instances_per_draw`. Debug: `GODOT_GPU_DRIVEN_STATS=1` prints what the cull tested, removed and drew every
  120 frames (read back asynchronously); `GODOT_GPU_DRIVEN_PROFILE=1` prints the CPU time of each stage
  (`servers/rendering/gpu_driven_profile.h`).
- **Where.** `servers/rendering/renderer_rd/gpu_driven/gpu_driven_rd.*`, `shaders/gpu_driven/gpu_driven_cull.glsl`
  (three kernels), `forward_clustered/render_forward_clustered_gpu_driven.cpp`, and small edits in
  `render_forward_clustered.*` (the draw loop, `_fill_instance_data()`, the shadow batch hooks), `mesh_storage.*`
  (index count at a LOD, MultiMesh stride), `virtual_geometry_rd.*` (the shared pyramid), the viewport plumbing.

**Status 2026-12-07 (phase 1, native Vulkan, RTX 4080 SUPER).** Built and working: the three kernels, both draw kinds,
the camera passes (depth pre-pass, colour pass, the motion list) and the shadow passes (MultiMesh casters), the
quality levels, the API, the class reference, a `dev_mode=yes` editor build (`werror`). `webgpu_tests/gpu_driven/run.sh`
(a small city under Xvfb: frustum culling is pixel for pixel the normal frame, the depth pyramid changes nothing from
the street or above, the cull really culls, the MultiMesh city matches, the shadow passes cull MultiMesh casters) passes.
The look hand-off is `gpu-driven-look-1`. The GPU time falls wherever something is hidden (the street, a fly-through) or
a MultiMesh sheds instances; with most of the scene in view (from above) it is the depth pyramid alone that wins, a
quarter to a third. Costs: the CPU gathers bounds and sets the cull up, 0.2 to 0.6 ms in the stage timers for 6,000
elements; the GPU spends 0.1 to 0.5 ms in the cull (the depth pyramid and the three kernels, a stamp of `--gpu-profile`).

**Two-phase occlusion (board task 126, 2026-12-07; native Vulkan, 4080 SUPER).** Phase 1 tested against the previous frame's
depth and so showed anything a moving camera uncovered a frame late; a camera that went through a wall blanked the frame for
two. The racing game flies at 300 m/s, so `OCCLUSION` is now a two-phase cull, and it draws what the normal path draws, frame
for frame.
- **Flow** (`RenderForwardClustered::render_scene()`, the opaque list, when there is a depth pre-pass and no 3D MSAA):
  1. `GpuDrivenRD::cull_begin()` (phase 1): per instance, the frustum and the smallest-size test only, and the instance is
     drawn when a persistent flag says it was drawn the last time this viewport rendered. The depth pre-pass draws those.
  2. `cull_finish()` builds the depth pyramid from the depth that drew (`VirtualGeometryRD::build_current_depth_pyramid()`,
     the same texture and kernel as the last-frame pyramid, no matrix movement to allow for) and runs phase 2: every
     instance, against that pyramid; those that pass and were not drawn in phase 1 get their commands, and the flag of every
     instance is rewritten to "passed" for next frame. A second depth pre-pass (`gpu_driven_phases = 2`, `gpu_driven_only`)
     draws them into the same depth buffer, loaded, not cleared.
  3. The colour pass draws both sets (`gpu_driven_phases = 3`). An instance that phase 1 drew and the pyramid then hides is
     wasted work for one frame (its flag drops, so it is not drawn in phase 1 next frame).
  What is drawn is exactly the set the pyramid does not hide, so no stale flag can drop something visible: with every flag
  zero (first frame, a teleport, a camera through a wall) phase 2 simply draws all the survivors, which is what the CPU path
  does too. A bad flag costs a draw, never a pixel.
- **The flag.** One `uint` per mesh instance surface, by a stable id the surface cache carries (`gpu_driven_id`, from
  `GpuDrivenRD::acquire_id()`, released in the cache's destructor; a rebuilt surface gets a new id and is drawn by phase 2
  once), in one persistent buffer per viewport (by `RenderSceneBuffersRD`), and one buffer per MultiMesh draw (by the same id,
  one `uint` per instance, freed after 120 unused frames). The buffers of a viewport that has not rendered for 600 frames go once more than eight viewports have been seen.
- **MultiMesh.** One packed buffer as before: phase 1's survivors first, phase 2's after them. Three indirect commands per
  draw: phase 1's (`firstInstance` 0), phase 2's (`firstInstance` = phase 1's count, which the scene shader adds to the
  instance index as it does for a MultiMesh's own buffer) and the sum for the colour pass, which therefore draws one command
  as before. A mesh instance run has two regions of streak commands and two counts; the colour pass issues two multi draws
  (about 2 x 96 draws on the city).
- **Motion list.** Not in the depth pre-pass (the motion pass draws it after the opaque colour pass), so it needs no flags:
  one cull after the pre-pass, against the pyramid built between the two phases. That pyramid lacks phase 2's depth, which
  only means a few more motion instances survive than need to. No lag at all.
- **Shadow passes.** Unchanged here (see "Mesh instance shadow casters" below for what they got later):
  an occlusion test against the camera's depth is wrong for a caster.
- **Falls back** to testing the previous frame's depth, as phase 1 did, when there is no depth pre-pass
  (`rendering/driver/depth_prepass/enable` off and nothing forcing one), and with 3D MSAA (the pyramid needs a plain depth
  texture; before, MSAA had no occlusion at all, and still has none there). No XR.
- **One-phase mode.** Not a quality level. Phase 2 costs 0.0 to 0.1 ms of GPU and 0.04 to 0.06 ms of CPU on the city (below);
  there is nothing worth that saves, and a setting that trades the picture for it would only be picked wrongly.
  `GODOT_GPU_DRIVEN_ONE_PHASE=1` runs the old one-phase cull, to compare. `GODOT_GPU_DRIVEN_STATS=1` now also prints how many
  instances each phase drew and how many of phase 1's were then found hidden.
- **Evidence** (`webgpu_tests/gpu_driven/run.sh`, 1280x720, 90 frames each, RMSE against the normal path frame by frame):

| Flight | one-phase: frames differing, worst frame | two-phase: frames differing |
|---|---|---|
| 300 m/s down a street (5 m a frame at 60 fps) | 57 of 90, 3.1% RMSE | 0 of 90 |
| the same through a wall across the street | 60 of 90, 6.8% RMSE | 0 of 90 |
| the same, the city as MultiMeshes | 57 of 90, 3.1% RMSE | 0 of 90 |

  The street, aerial and 72 m/s flights are RMSE 0 too (phase 1's 0.4% at 72 m/s is gone). GPU time, the city of §2.76's
  table at 1920 x 1080 with shadows, the 10th percentile of 300 frames, best of three runs of each arm in turn
  (the 4080 shared, load average 25):

| View | GPU ms normal | one-phase | two-phase | CPU ms one-phase | two-phase |
|---|---|---|---|---|---|
| street | 5.25 | 1.89 | 1.95 | 1.59 | 1.63 |
| flying 72 m/s | 4.15 | 1.57 | 1.55 | 0.85 | 0.89 |
| flying 300 m/s | 4.13 | 1.67 | 1.78 | 0.85 | 0.91 |
| through a wall at 300 m/s | 4.26 | 1.62 | 1.70 | 1.06 | 0.89 |
| from above | 5.36 | 3.96 | 3.99 | 1.76 | 1.81 |
| street, city as MultiMeshes | 7.13 | 2.54 | 2.52 | 0.34 | 0.37 |

  At 300 m/s the median is 2.9 ms against 1.95: two-phase draws what is uncovered each frame, which one-phase drew a frame
  late (and wrongly absent for that frame), so that difference is real work and not overhead.

**What is left (written down, not built).**
- **Take the per-instance CPU work away for plain nodes.** The CPU cull and the list fill are 80% of the CPU in the
  normal path and run for every instance whatever the GPU later decides. A GPU-resident scene would do: static
  instances registered once into persistent buffers grouped by mesh and material (the renderer already hears of each
  instance's transform and surface changes), culled on the GPU in cells, and drawn as a few elements per cell instead of
  one per instance. It means skipping them in `RendererSceneCull`, which every other consumer of that list (probes,
  voxel GI, SDFGI, lightmaps, the shadow caster lists) has to keep seeing, and a place for the per-instance fade, GI
  and lightmap data the element fill computes each frame. Until then, 10,000+ identical-material props want to be
  `MultiMesh`es, where the CPU cost is per MultiMesh.
- **Two-phase occlusion** is built, see "Two-phase occlusion" below (board task 126).
- A size test against the shadow map's texels for mesh instance casters, and **transparent surfaces**, are not done on the
  GPU (a light's own pyramid is, see "Mesh instance shadow casters").
- Ordinary-run streaks fragment when visibility is random inside a run (worst case a command per two elements);
  sorting a run's elements spatially would keep them long. The rendering info's primitive counts are what the CPU counted.

**Mesh instance shadow casters, culled against the shadow map itself (board task 130, 2026-12-07).** The CPU's cull is already
exact for a mesh instance in a light's frustum (with `rendering/lights_and_shadows/tighter_shadow_caster_culling`, on by default, a directional light's casters are also tested against the camera's frustum swept along the light), so a
frustum test on the GPU, which is all a `MultiMesh` caster gets, would draw exactly what the CPU lists hold. What the CPU
cannot know is what the map already holds, so a shadow pass of the directional light's cascades or of a spot light is culled
the way the camera is, in two phases of its own: the casters that cast into this map last time (a bit per surface id, kept per
pass key, the atlas framebuffer and the map's rectangle) are drawn first; a depth pyramid is built from the region of the atlas
they drew (`gpu_driven_hzb.glsl`, at most 512 texels a side, so the chain is short); and the casters not drawn yet that the
pyramid does not hide are drawn on top, in a second render pass that loads the depth instead of clearing it
(`GpuDrivenRD::shadow_cull_begin()`, `shadow_cull_finish()`; `_gpu_driven_add_shadow_view()`, `_gpu_driven_shadow_finish()`).
A caster that lies wholly behind what the map holds changes no texel (the depth test fails whatever order they are drawn in),
so the maps are the CPU's, texel for texel. The `MultiMesh` casters of such a pass go through the same two phases. Nothing new
in the settings: it is `gpu_driven_enabled` at `GPU_DRIVEN_QUALITY_OCCLUSION` and above. Two traps, both seen: props inside the
buildings (4 a building, `props=4`) were hidden in only 28 of 2,748 casters, so a building does not hide what it holds from
the sun (the map presumably keeps its far side, which the props are in front of; not checked), only what is behind a deck or a
wall is hidden; and a map that hides next to nothing pays for the pyramid and the
second pass for no gain. **So a pass keeps the pyramid only while it hides at least 15% of its casters and at least 256 of
them** (per-view counters in the stats buffer, read back asynchronously, a few frames late), and otherwise goes back to the CPU's
cull, with two frames in every 24 spent looking whether that changed (`shadow_occlusion_wanted()`). The 8,100 building city
from a street hides 0 of 6,900 casters under the 50 degree sun and sits out; with a 440 m deck over its middle (`shield=1`) it
hides 3,019 of 6,927 (44%) and stays in. A town of 441 nodes under the same deck hides 194 of 634 and sits out, because the
pyramid costs about 0.08 ms on the 4080 for four cascades, which 194 small casters do not repay. Measured at 1920 x 1080 on the
optimised editor, `webgpu_tests/gpu_driven/bench_shadows.sh`, the 10th percentile of 300 frames, best of five rounds with the three
arms run in turn (the GPU was shared; the medians were up to five times higher): city with the deck, from a street, GPU 0.955
ms without this change (gpu driven on, mesh instance casters left to the CPU) against 0.840 ms with it, the render thread
1.683 against 1.670 ms (the normal path: 1.751 ms of GPU, 1.461 of CPU); from above, 1.146 against 0.997 ms of GPU and 1.599 against 1.781 of CPU; city without the deck 1.059 against 1.076 ms GPU,
1.405 against 1.444 ms CPU (it sits out; the probes are the difference); the small town under the deck 0.300 against 0.309 ms
GPU, 0.234 against 0.247 ms CPU (it sits out). `run.sh` checks the maps against the CPU's, frame by frame (0 of 90 differ) in a
town of 441 separate `MeshInstance3D` casters flown round at 300 m/s, with and without the deck (where the shadow passes draw 440
of 634), and in the city flown through at 300 m/s with `GODOT_GPU_DRIVEN_SHADOW_ALWAYS=1`, which keeps the pyramid in every map;
and `GODOT_GPU_DRIVEN_FAULT=shadow`, which drops every third caster wrongly, makes all 90 frames differ, so the check can fail.
`GODOT_GPU_DRIVEN_NO_SHADOW_OCCLUSION=1` leaves mesh instance casters to the CPU (for the benchmark). Limits: only the two shadow
atlases (not a cube map's faces, not dual paraboloid maps, which cannot be tested against a pyramid of this kind); 32 views a batch
of lights keep a hidden count, the rest stay in unconditionally; the decision is per map and lags three frames; a map that hides
many casters but cheap ones can still cost more than it saves (the threshold counts casters, not triangles).

**Measured in a real game, 2026-12-07,** by the racing game (`ar-wing-racing-26`, engine d8d55769a3, RTX 4080 SUPER at full clock, 3D at 1920 x 1080 shown in a quarter-size window under Xvfb so the copy to Xvfb does not idle the card (§3 trap 126), the mean of `viewport_get_measured_render_time_gpu` over about 10 s of every frame, DLSS Quality, six craft racing; Goldie Coaster / Granite Belt; repeats agree within about 0.05 ms), `rendering/gpu_driven` modes: off 4.71 / 4.25 ms, frustum
4.75 / 4.22, occlusion 4.91 / 4.36, max 4.88 / 4.34. No gain on these open tracks, where little hides anything; occlusion and
max cost about 0.1 to 0.2 ms. GPU culling pays in dense scenes (the city above), not on an open racing circuit, so a game like
this one should leave it off or at frustum.

**The city figures above are unconfirmed (2026-12-07).** `bench_shadows.sh` re-run with the 3D at 1080p in a quarter-size
window (trap 126) on a busy machine: city with the deck from a street, `mm=0`, GPU p10 best of three 1.980 ms (normal
path), 1.914 (gpu driven, casters left to the CPU) and 1.940 (this change), so no gain; with the default 50,000 multimesh
instances all three arms were 6.22 ms. The same run in a full-size window read 38 ms. Re-take on an idle machine.

**Traps found in 2.76 (numbered inside the section; the coordinator renumbers on merge).**

- **Trap 2.76-g: the two-phase cull has to know about the depth pre-pass before it begins.** `depth_pre_pass` is only known
  late in `render_scene()` (after the SSAO, SSR and stencil flags and the framebuffer), well after where phase 1 ran its cull,
  so the opaque cull moved to just before the pre-pass block. The motion list is culled after the pre-pass, against that
  frame's pyramid. A test that did not use a depth pre-pass would have gone through the last-frame fallback unnoticed: the
  statistics line shows "(N in phase 1, N in phase 2, ...)" only when both phases ran.
- **Trap 2.76-h: `dev_mode=yes` builds `godot.linuxbsd.editor.x86_64`, not `.dev.`.** `webgpu_tests/gpu_driven/run.sh` takes
  the editor as its first argument and falls back to the plain name.

- **Trap 2.76-a: occlusion against last frame's depth lags a frame at speed (fixed by the two-phase cull, which is why it exists).** An instance that is just uncovered by the
  camera moving past an occluder was hidden in last frame's depth, so it is culled and appears a frame late (the fly-through's
  0.1% of pixels). Growing the looked-up rectangle by how far the instance's own centre moved helps little, since it is the
  occluder's parallax that opens the gap, not the instance's. The fix is the two-phase test above, not a margin. The worst case
  is a camera that passes through a wall: the wall filled last frame's depth, so the whole frame behind it is culled (my
  first fly path went through buildings and lost 70% of the picture in two frames; the shipped one stays in the street).
- **Trap 2.76-b: one indirect command per surviving instance is slower than the instanced draw it replaces.** The first
  version wrote one command of one instance for every survivor (the instance number in `firstInstance`, which keeps
  `INSTANCE_ID` stable). On the MultiMesh city from above the GPU went from 4.6 to 15.8 ms: 8,100 + 4 x 8,000 shadow draws at
  about 0.25 us each. Streaks of neighbours for a run, and packing the survivors for a MultiMesh, brought it to 3.0.
- **Trap 2.76-c: the scene's instance buffer cannot be compacted by the GPU.** It is a dynamic persistent upload buffer
  (`BUFFER_CREATION_DYNAMIC_PERSISTENT_BIT`, bound as `UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC`), written by the CPU through a
  mapped pointer; packing survivors into it from a compute pass would fight that. Hence streaks for runs, and a separate
  packed buffer plus a transform set swap for MultiMeshes.
- **Trap 2.76-d: packing a MultiMesh renumbers its instances.** `INSTANCE_ID` is `gl_InstanceIndex`; a shader that reads it
  (per-instance colour variation, say) would flicker as neighbours come and go. `ShaderData::uses_instance_id` keeps such a
  MultiMesh out. The depth pre-pass of a GPU-driven draw also binds the full surface, not the shadow variant, because the
  commands carry one index count.
- **Trap 2.76-e: `perf` is not allowed here, and a shared GPU hides small wins.** `perf_event_paranoid` forbids it, so
  `GODOT_GPU_DRIVEN_PROFILE=1` times the stages itself. With the load average near 30 and other sessions on the 4080, the
  median of a run was often twice the clean figure for both arms; take the 10th percentile of many frames, run the arms
  in turn, and wait for `nvidia-smi` to show the GPU quiet (`waitgpu.sh` in the scratch folder did).
- **Trap 2.76-f: the three kernels share one source and one set of bindings.** A buffer a kernel does not touch might drop
  out of its reflection, and a uniform set that still lists it could be refused; I did not test whether glslang does that,
  and each kernel references every binding in a branch that never runs, as a precaution.

### 2.77 A physically based atmosphere with aerial perspective on native Vulkan Forward+ `DONE 2026-12-07 (native Forward+; phase 1, shape pass and art controls)` *(AAA list item 4, board task 112, tag `aaa`)*

Distant terrain and towers should haze and tint with distance and sun angle, and the sky, the sun's colour and the haze
should come from one model, so a time-of-day sweep changes all three together. Native Vulkan Forward+ only; the web
build keeps compiling and never sees any of it.

**The gap in the 4.8 tree, confirmed 2026-12-07.**

- `PhysicalSkyMaterial` (`scene/resources/3d/sky_material.cpp`) is a `shader_type sky` shader: an analytic Rayleigh and
  Mie sky, evaluated per sky pixel. It knows nothing about geometry, so it adds no haze to anything drawn in front of it,
  has no multiple scattering and no ground, and its sun is not what lights the scene.
- `Environment.fog_*` (depth and height fog) is a distance fog with a flat colour. `fog_aerial_perspective` mixes in
  the sky's blurred radiance cubemap, which is a tint, not a scattering integral: it has no sun-angle dependence beyond
  what the cubemap already has, no in-scatter that grows with distance in the right way, and no transmittance.
- Volumetric fog (`environment/fog.cpp`) is a local froxel volume, tens to hundreds of metres deep, for participating
  media you author. It does not model the air itself and does not reach the kilometres a racer sees.
- The sun's colour: a `DirectionalLight3D` keeps its authored colour and energy at every elevation. Nothing reddens it at
  sunset or darkens it when the planet is in the way.
- Upstream, searched with `gh search issues` on 2026-12-07: no pull request or proposal for a LUT-based atmosphere or Hillaire's
  method (no hit for "Hillaire" in either repo). What exists is the symptom list: godot-proposals #999 (closed, became
  `fog_aerial_perspective`), #5535 (open, improve `PhysicalSkyMaterial`), #13189 (open, let fog fade into the sky),
  #15052 (open, consistent aerial perspective fog at large scales) and godot #97803 (open, fog aerial perspective does not
  blend into the sky). None of them has code.

**Model (Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique", EGSR).** Four
look-up textures, all computed on the GPU in compute passes, in `servers/rendering/renderer_rd/shaders/environment/atmosphere.glsl`:

1. **Transmittance LUT** (256 x 64 RGBA16F): the fraction of light that survives a straight path to the top of the
   atmosphere, indexed by height and the cosine of the zenith angle (Bruneton's parametrisation). Depends on the
   planet and the medium only.
2. **Multiple scattering LUT** (32 x 32): the second and higher orders of scattering, as an isotropic source found from
   64 directions and summed as a geometric series. Same dependence, so these two recompute only when a medium
   property changes.
3. **Sky-view LUT** (192 x 108 at Medium): the sky as seen from the camera's height, in latitude and longitude about
   the camera with a non-linear mapping that is dense at the horizon and in azimuth around the sun. It depends on the
   sun and the camera's altitude, so it is redone when either moves; the sun's colour and energy are multiplied in
   at lookup, so they never trigger it. The alpha is how much of space shows through.
4. **Aerial perspective volume** (48 x 48 x 32 at Medium, RGBA16F): in-scattering and transmittance from the camera to
   each froxel along the view ray, marched cumulatively down each column. Slices are planes at a view depth, spaced
   `depth = length * w^2` so detail is near the camera, and the scene shaders read it at `-vertex.z` just as they read
   the volumetric fog.

Units are kilometres inside the passes and the planet is round: the camera sits at `planet_radius + altitude` on the
world's +Y, the world is a flat patch above it. Hillaire's Earth is the default (radius 6360 km, 100 km of air, Rayleigh
scale height 8 km, Mie 1.2 km, ozone 10 to 40 km).

**What it drives.**

- **The sky.** `sky.glsl` (under `ATMOSPHERE_ENABLED`) reads the sky-view LUT for a direction, adds it to whatever the
  sky shader drew attenuated by the LUT's alpha (so a stars shader can sit behind it, and an empty Sky draws black space),
  and adds the sun's disc, already reddened. The radiance cubemap is drawn by the same shader, so reflections and
  ambient follow the time of day with no extra work; the sky redraws its radiance map when the sun has moved
  0.6 degrees or the camera 50 m of altitude.
- **The sun reaching the scene.** `LightStorage::update_light_buffers` multiplies every directional light's colour by
  the atmosphere's transmittance along the light's direction, computed on the CPU (64 steps, the same medium), with the
  planet's shadow as a soft edge as wide as the sun's disc. The volumetric fog reads the same buffer, so its light is
  attenuated too.
- **Distance haze.** `scene_forward_clustered.glsl` composes the aerial perspective volume as the outermost medium after
  the depth and height fog and the volumetric fog: `fog.rgb = fog.rgb * T + L; fog.a *= T`. Opaque and transparent
  surfaces get it by the same code path. Screen-space light shafts (`light_shafts`) run on the colour afterwards and
  compose without any change; the volumetric fog keeps its own shafts.

**The switches.** Per Environment: `Environment.atmosphere_enabled`, `atmosphere_intensity`,
`atmosphere_sun_disc_intensity`, `atmosphere_planet_radius`, `atmosphere_height`, `atmosphere_ground_altitude`,
`atmosphere_ground_albedo`, `atmosphere_rayleigh_scattering`, `atmosphere_rayleigh_density`, `atmosphere_mie_density`,
`atmosphere_mie_anisotropy`, `atmosphere_ozone_density`, `atmosphere_aerial_perspective`,
`atmosphere_aerial_distance_scale`; the same through `RenderingServer.environment_set_atmosphere()` and
`environment_set_atmosphere_scattering()`. Global quality: `RenderingServer.environment_set_atmosphere_quality()` with
`ENV_ATMOSPHERE_QUALITY_LOW/MEDIUM/HIGH/ULTRA`, default from the project setting
`rendering/environment/atmosphere/quality` (Medium). Query: `RenderingServer.is_atmosphere_supported()`. When the query
is false (Mobile, Compatibility, the web) or the Environment has it off, the sky and fog the Environment already has
are used unchanged. The sun is the brightest `DirectionalLight3D` whose sky mode is not Light Only.

**Reflection probes** draw the atmosphere's sky (so they do not see black space) and get no aerial perspective.

**Keeping the web build alone.** The atmosphere class is created only where `Atmosphere::device_supported()` is true,
which is `has_feature(SUPPORTS_TEXTURE_ARRAY_BINDINGS)`: every native driver reports it and WebGPU does not, and the
shader baker's web target answers false for every feature. The scene and sky shaders declare their extra binding and code
under a general define that is empty on the web (`ATMOSPHERE_ENABLED`, refreshed for the baker through
`add_general_defines_refresh_callback`), so the web shader interfaces are byte for byte what they were; the atmosphere's own
shader group carries a new bake requirement, `GROUP_BAKE_REQUIRES_ATMOSPHERE` (`1 << 11`), which the baker sets as unmet when
the target lacks that feature. The new GLSL is not in `wgsl_precompile.py`'s list.

**What was measured (RTX 4080 SUPER, driver 620.73, 2026-12-07).**

- **The passes.** `GODOT_ATMOSPHERE_BENCH_REPEAT=N` (a developer aid in `Atmosphere::dispatch`) repeats the sky-view and
  aerial perspective passes N times a frame; the cost of one run is (frame GPU time at N=21 minus at N=1) / 20, the median
  of 600 frames each, in a 640 x 360 scratch scene with the sun and the camera moving every frame (the worst case: nothing is
  cached). Both passes together: **Low 0.023 ms, Medium 0.025 ms, High 0.042 ms, Ultra 0.080 ms**, noise about 0.01 ms.
  The transmittance and multiple scattering LUTs run only when a medium property changes. In a still scene the sky-view
  pass is skipped too (compared against last frame's parameters), and the aerial perspective pass reruns only when the
  camera or the sun moves.
- **The frame.** The scene-side cost (one 3D texture fetch per fragment, in the fog block of the opaque and transparent
  passes) is not measurable in a light scene: the frame time of the 1080p scratch scene swung between 0.3 and 2.4 ms from
  run to run whatever was on, and the game copy's single frames (5.8 to 40 ms) are under the same noise. Treat it as
  one filtered texel per pixel until a real frame can be timed with the GPU clocks locked.

**Custom sky shaders (added 2026-12-07 for the racing game).** By default the sky pass treats a `shader_type sky`
shader's output as what lies beyond the air (dimmed by transmittance, inscatter and a sun disc added), and the radiance
map follows. `Environment.atmosphere_affects_sky = false` leaves the sky and its radiance map exactly as the shader draws
them; only the geometry haze and the sun's colour through the air remain. The haze then fades towards the physical
atmosphere's blue, not the art-directed horizon, so `atmosphere_aerial_color` + `atmosphere_aerial_color_mix` pull the
inscatter's hue towards a colour while keeping its brightness (the colour is stored linear and scaled to luminance 1).
RS: `environment_set_atmosphere_look(env, affects_sky, aerial_color, aerial_color_mix)`. Look: `atmos-look-customsky`.

**Evidence.** Scratch scene (`/tmp/.../atmos/scene`, a 60 km plane and 140 towers from 300 m to 24 km) and a scratch copy of the
racing game, at noon, golden hour and sunset with and without the atmosphere, plus a sun sweep video, as hand-offs
`atmos-look-scratch` and `atmos-look-game`.

**Shape pass (2026-12-07, follow-up to the first look: "very flat and rectangular").** The first density was one slab:
every cloud had the same top height, a plateau profile and a weather map whose Perlin lattice showed through. What changed
in `clouds.glsl`:

- *A height of its own for each cloud.* The weather map's alpha is new (a cloud's height noise); the top of a cloud is the
  type's top (stratus 0.3 of the layer, cumulus about 0.6, cumulonimbus the whole layer) scaled by that noise and by how far
  inside its coverage the sample is, so a cloud is a dome and its edges are low. The profile is a flat base (soft only in a
  stratus), a quarter ellipse for the top and, for a cumulonimbus, a flat roof with the coverage spreading under it (the
  anvil).
- *No lattice.* The weather map is baked from a domain-warped lookup (a periodic warp, so it still tiles) and the shape
  lookup is pushed along a curl noise. The curl is baked into the detail volume, whose G, B and A were free once the three
  Worley octaves became one summed R (the only way they were ever read): a vector potential of three Perlin fields, curled
  by central differences. One lookup of it at 1/12 of the weather tile moves the shape lookup by up to about 280 m
  horizontally and the erosion lookup by up to 0.07 of its tile; it fades out beyond about 20 km, where the weather map's own
  warp is all an edge needs.
- *Detail kept further out.* The erosion now runs to 26 km (was 22) and the fine octaves of the shape to 32 km (was 30), and
  the resolve's 3 x 3 blur, which took the grain out of the far slabs, is faded in from 4 km to 16 km instead of applying
  everywhere, so a near cloud keeps its sharpness.
- *Cost.* The first version of all this doubled the trace (+75 to +100 % at every level). What brought it back: the march
  toward the sun takes a `lite` density (no curl), a sample that adds under 4 % to its pixel reuses the previous sample's sun
  energy (an edge has many such samples), the curl lookup is skipped far away, vertical steps 24, 32 and 48 became 22, 30
  and 42 (their caps 64, 96 and 128 became 56, 84 and 108) and the High and Ultra light steps 6 and 8 became 5 and 6. The
  shadow pass uses the full density, so the shadows on the ground line up with the clouds you see.

Cost (RTX 4080 SUPER, 1080p, scratch scene, GPU frame time, lowest values of three interleaved rounds against the previous
shape, the GPU shared with builds so only minimums and low percentiles are trusted): the cloud passes cost 1.12, 1.05, 1.08
and 1.11 times what they did at Low, Medium, High and Ultra by the minimum frame (Medium 0.27 ms against 0.26 ms; p10 at
Medium 0.28 ms against 0.25 ms, 1.13 times). Ultra's p10 was lost to another process on the GPU; its minimum is the number.

**Art direction controls (2026-12-07, from the racing game, which keeps its own sky shaders and got grey slabs and brown
blobs).** The clouds' light came only from the atmosphere (sky-view LUT for the ambient, transmittance for the sun, the
aerial volume read straight, ignoring `atmosphere_aerial_color` and stretched by `aerial_distance_scale`). Now, per
Environment and through `RenderingServer.environment_set_volumetric_clouds_light()`:

| Property | Default | What it does |
|---|---|---|
| `volumetric_clouds_albedo` | white | multiplies all the light the clouds scatter |
| `volumetric_clouds_sun_energy` | 1.0 | multiplies the sun's light on them only (not the ambient, not the shadows) |
| `volumetric_clouds_ambient_source` | `CLOUDS_AMBIENT_SOURCE_ATMOSPHERE` | or `_COLOR`, a flat ambient from the two below |
| `volumetric_clouds_ambient_color`, `_ambient_energy` | white, 0.5 | the flat ambient (a little dimmer at the base), on the scale of a sun of 1.0 |
| `volumetric_clouds_aerial_perspective` | 1.0 | how much of the atmosphere's haze the clouds take (0 to 1), whatever `atmosphere_aerial_distance_scale` is; when `atmosphere_aerial_color_mix` is above 0 the haze is tinted by `atmosphere_aerial_color` with the scene shaders' own mix |

The RenderingServer enum is `EnvironmentVolumetricCloudsAmbientSource` (`ENV_VOLUMETRIC_CLOUDS_AMBIENT_ATMOSPHERE`,
`_COLOR`); the Environment's is `CloudsAmbientSource`. The defaults reproduce the earlier look: six stills with the new
build at its defaults, against the build before the controls with the same density, differ by no more than two runs of one
build differ from each other (mean difference 0.004 to 0.17 grey levels in both comparisons; the clouds' time is wall
clock, so no two runs are identical). The game's case (affects_sky off, a gradient sky shader, `aerial_distance_scale` 12,
sun energy 1) at the defaults is a dark blue-grey slab; with a flat ambient of (0.82, 0.9, 1.0) at 0.55, a sun energy of 3.2,
aerial perspective 0.12 and `atmosphere_aerial_color` set to the horizon colour at mix 1 it is bright white cumulus with grey
bases (board look `clouds-shape-look-1`).

**Not done, and why.**

- **Forward Mobile, Compatibility and the web.** Out of scope by decision; `is_atmosphere_supported()` is false and the
  Environment's own sky and fog are used.
- **XR (multiview) and orthogonal cameras.** One perspective view only; they fall back to the Environment's own sky and fog.
- **Shadowed light shafts in the aerial perspective volume.** Hillaire samples the sun's shadow map per froxel; this does
  not. The haze is the same inside a shadow as outside it. The volumetric fog and the screen-space light shafts give the
  shafts today.
- **More than one sun.** The LUTs use the brightest directional light; the others only have their colour attenuated.
- **Clouds** are item 8 of §2.73 and will need the same LUTs.
- **A `PIPELINE_FEATURE_` flag for §2.75.** The scene shaders gained no variant (one general define, no new specialisation
  constant, no extra pipeline), so `precompile_pipelines()` needs nothing for the atmosphere.
- **The Sky resource.** An Environment still needs a `Sky` to draw the background; an empty one is black space.
  Making `BG_SKY` without a Sky draw the atmosphere is a small follow-up.
- **Frame time A/B** with the GPU clocks locked (see above).

**Files.** `servers/rendering/renderer_rd/environment/atmosphere.{h,cpp}`, `atmosphere_sun.h`,
`shaders/environment/atmosphere.glsl`; hooks in `sky.{h,cpp}`, `sky.glsl`, `render_forward_clustered.{h,cpp}`,
`scene_forward_clustered{,_inc}.glsl`, `scene_shader_forward_clustered.cpp`, `light_storage.cpp`, `render_data_rd.h`;
plumbing in `environment_storage.*`, `renderer_scene_render.*`, `renderer_scene_cull.h`, `rendering_method.h`,
`rendering_server*.{h,cpp}`, `scene/resources/environment.*`; docs in `Environment.xml`, `RenderingServer.xml`,
`ProjectSettings.xml`.

### 2.78 A deeper GPU VFX system on native Vulkan Forward+: particle lights, motion-interpolated emission `DONE 2026-12-07 (native Forward+; phase 1, shape pass and art controls)` *(AAA list item 6, board task 114, tag `aaa`)*

Boost exhaust, sparks on scrapes, water spray and crowds of effects around a craft doing 100 to 250 m/s. Native Vulkan
Forward+ only; the web build keeps compiling and never sees the lights (the new compute shader is a plain RD shader
that the WebGPU driver would only meet if the Forward+ renderer asked for it, and `is_particle_lights_supported()` is false there).

**What the 4.8 tree already does, surveyed 2026-12-07** (`servers/rendering/renderer_rd/storage_rd/particles_storage.*`,
`shaders/particles.glsl`, `scene/3d/gpu_particles_3d.cpp`, `scene/resources/particle_process_material.cpp`):

- **Simulation.** One compute dispatch per emitter per step, 64 threads a group, `amount` up to 1,000,000. Steps run at
  `fixed_fps` (default 30) with `interpolate` between them. Particle state is a mat4, velocity, flags, colour, custom
  and up to six `USERDATA` vec4s. Custom `shader_type particles` code can run `start()` and `process()`.
- **Collision.** `GPUParticlesCollision3D` sphere, box, SDF and heightfield, plus the 2D SDF, at most 32 at once, tested
  as a point (plus `collision_base_size`) against the collider's *current* state. No swept test: a particle moving more
  than a collider's thickness in one step tunnels (a 40 m/s spark at 30 fps moves 1.3 m a step). Attractors: sphere, box
  and vector field, at most 32.
- **Sub-emitters.** `GPUParticles3D.sub_emitter` plus `ParticleProcessMaterial.sub_emitter_mode` (constant, at end, at
  collision, at start). The parent's shader calls `emit_subparticle()`, which appends to the *child's* GPU emission
  buffer with an atomic counter, so events are already GPU side and the child's own `amount` is the cap (the buffer is
  sized from it). One child per parent, and events past the child's free particles are dropped silently. The child must
  have `emitting` off and is driven only by events.
- **Trails.** `trail_enabled`, `trail_lifetime`, drawn with `RibbonTrailMesh` or `TubeTrailMesh`. Each particle keeps a
  history of `trail_lifetime * fixed_fps` steps; a second dispatch (`trail_pass`) re-runs the whole process shader for
  every history step of every particle, so the cost is `amount * trail_size` shader runs. The vertex shader
  (`scene_forward_clustered.glsl`, `USE_PARTICLE_TRAILS`) blends two adjacent history transforms *linearly*.
- **Emission.** `EMISSION_TRANSFORM` is the emitter's transform at the step's end. With `fractional_delta` a particle
  born part way through a step is advanced by the time since its birth, but it starts from the emitter's *final*
  position. An emitter moving at 250 m/s, stepped at 120 Hz, therefore spawns every particle of a step at one point and
  places them 2 m ahead of where they should be (8 m at 30 fps), a comb pattern along the path. `inherit_emitter_velocity_ratio`
  and `EMITTER_VELOCITY` exist, but nothing moves the *start* back along the path.
- **Lights.** None. A particle is a mesh instance; nothing it draws lights anything else. `Light3D` nodes are CPU
  objects sorted and uploaded by `LightStorage::update_light_buffers()`, then rasterised into the cluster grid by
  `ClusterBuilderRD`, one draw per element.
- **Authoring.** No graph editor; `ParticleProcessMaterial` and a text shader. Out of scope.

**Upstream, searched with `gh search` on 2026-12-07.**

| Gap | Upstream | Verdict |
|---|---|---|
| Lights from particles | godot-proposals #7606 "Implement particle-based lighting" (open since 2023-09, nine comments, no PR) | Nobody is building it. |
| Child count independent of the parent | #5985 (open since 2022-12) | Already true in this tree: the child's `amount` is the pool. The proposal is about the editor workflow. |
| Sub-emitter fixes | PR #111915 (`request_particles_process`), #118729 (AT_START after inactivity), both open; #100050 (AT_START) merged | Small fixes, independent of this work. |
| Trails | PR #110139 "Local particle trails" (open), #7082 Trail3D (closed), #6151 Line3D (open) | Local-space trails, nothing about spline smoothing or fast emitters. |
| Moving-emitter start position, swept collision | No proposal or PR found for either | Ours to do if they rank. |

**Ranking for a 100 to 250 m/s racing game** (value to the game, then cost; "cost" is engineering plus GPU):

1. **Particle lights.** Sparks on a scrape, a boost's glow on the track and the wall, a burning wreck: the single most
   visible thing particles cannot do, and in a racer the lit track is the proof of speed. Cost: a compute pass and a
   cluster-builder hook, a few microseconds a frame for tens of lights. **Build.**
2. **Motion-interpolated emission.** At speed an unadjusted emitter leaves a comb of clumps behind it: exhaust looks
   like dashes, a ribbon starts with a staircase. Cost: a four-line shader change and one FrameParams field, no extra
   GPU work. **Build.**
3. **Smooth trails.** The ribbon kinks where the path bends, because history points are one step (8 m at 250 m/s and
   30 fps) apart and blended linearly. A Catmull-Rom blend in the vertex shader fixes the kink for free in simulation
   cost; raising `fixed_fps` is the existing and 4x costlier workaround. Cost: a vertex shader change in the Forward+
   scene shader (shared with other workers' edits). **Not built in phase 1, see "Left".**
4. **Sub-emitter at scale.** Already GPU-driven; the cost is the child's pool and one atomic per event. Measured, and
   the draw of the live children is the cost, not the events (below). **Left as it is.**
5. **Swept collision for fast particles.** Sparks bouncing off a track that a craft's own speed carries them through.
   Worth it, moderate cost (a ray test against the SDF/heightfield per step), touches the shared collision loop. Later.
6. **A second sub-emitter per parent, event streams, simulation stages.** Value is real for crowds of effects but each
   is a redesign of the emission buffer. Later.
7. **Graph authoring.** Out of scope, as agreed.

**Built 2026-12-07 (phase 1): the two top gaps.**

*Particle lights.* `GPUParticles3D.particle_lights_enabled` makes some of an emitter's particles light the scene.
`ParticleLightsRD` (`servers/rendering/renderer_rd/particle_lights_rd.{h,cpp}`, `shaders/particle_lights.glsl`) runs once
a frame, after `LightStorage::update_light_buffers()` and before `ClusterBuilderRD::bake_cluster()`:

- `ParticlesStorage::get_light_emitters()` lists the emitters with lights on that were stepped this or last frame
  (an emitter nothing draws keeps a stale buffer), inside the quality's distance limit, nearest the camera first.
- Each gets a slice of the quality's per-frame cap (`particle_lights_get_max_lights()`: 16, 48, 96, 192).
  `ClusterBuilderRD::reserve_gpu_omni_lights()` takes the next omni light indices and the end of the element list for
  them, so the cluster's lights stay in one list and the forward shaders need no change at all.
- One compute thread a light. The emitter's particles are split into that many windows; the thread scans its window
  (at most 192 particles, strided beyond that), takes the live particle with the largest alpha and writes the light's
  `LightData` into the omni light buffer and the cluster builder's `RenderElementData` into its element buffer.
  Colour is the emitter's colour times the particle's, energy is the emitter's times the particle's alpha, so a colour
  ramp that fades a spark fades its light. A window with nothing alive writes an empty slot (zero energy, zero-sized
  element, so rasterising it marks no cluster).
- The CPU never learns how many particles are alive; no readback, no sync. `bake_cluster()` uploads only the CPU's
  elements (`render_element_count - gpu_element_count`) and still draws all of them.
- No shadows, no volumetric fog, no GI contribution (they are not in the fog or SDFGI light lists). They count against
  `rendering/limits/cluster_builder/max_clustered_elements` like any light.
- Native Forward+ only: `ParticleLightsRD::device_supported()` is the same test as the atmosphere's
  (`SUPPORTS_TEXTURE_ARRAY_BINDINGS`, which WebGPU does not report), `RenderForwardClustered` creates it only there, and
  the shader group carries `ShaderRD::GROUP_BAKE_REQUIRES_PARTICLE_LIGHTS` (`1 << 13`), left unmet by the shader baker
  for a web target (`shader_baker_export_plugin.cpp`). Forward Mobile and Compatibility ignore the properties.

*Motion-interpolated emission.* `GPUParticles3D.interpolate_emission`. `ParticlesStorage::_particles_process()` keeps the
emitter's origin from the last step and passes the velocity over the step in `FrameParams::emission_motion`
(`FLAG_INTERPOLATE_EMISSION` in the new `flags`); after the process material's `start()` code, `particles.glsl` moves a
particle born part way through the step back along that path by `local_delta`, the time since its birth. It only applies
with fractional delta, in world coordinates, not in a trail replay, and a move of more than 256 m in one step counts as
a teleport. The shader change is plain GLSL, so the web template still converts it (checked through `wgsl_convert_cli`);
the flag is never set there.

**API (names as the game should call them).**

- `GPUParticles3D`: `particle_lights_enabled` (bool, default false), `particle_lights_count` (1 to 256, default 8),
  `particle_lights_range` (m, default 3), `particle_lights_energy` (default 4), `particle_lights_color` (default white);
  `interpolate_emission` (bool, default false). Each has the usual `set_`/`get_`/`is_` pair.
- `RenderingServer.is_particle_lights_supported()`, `particle_lights_set_quality(quality)`,
  `particle_lights_get_quality()`, enum `RenderingServer.ParticleLightsQuality`
  (`PARTICLE_LIGHTS_QUALITY_OFF`, `_LOW`, `_MEDIUM`, `_HIGH`, `_ULTRA`); low-level
  `particles_set_lights(particles, count, range, energy, color)` and `particles_set_emission_interpolation(particles, enabled)`.
- Project setting `rendering/lights_and_shadows/particle_lights/quality` (default 3, High).
- Off, or unsupported, is exactly the old behaviour: no pass runs, no element is reserved.

**Evidence (RTX 4080 SUPER, driver 620.73, native Vulkan Forward+, other sessions on the GPU).** Scratch project
`vfx_test` (a craft at 60 m/s, a 4,000 m track, 2,000-particle spark emitter whose lights cover the floor near the camera,
which is the dense worst case), `--gpu-profile`, 450 frames, the viewport's measured GPU time, 10th percentile of the
frames of a run, best of 3 runs, arms interleaved so a clock change hits all of them:

| 2560x1440, range 6 m | whole frame GPU | pass `Particle Lights` | cluster render + pack | opaque pass |
|---|---|---|---|---|
| lights off | 0.339 ms | none | none | 0.096 ms |
| 16 lights | 0.472 ms | 0.021 ms | 0.010 ms | 0.182 ms |
| 48 lights | 0.574 ms | 0.011 ms | 0.017 ms | 0.269 ms |
| 96 lights | 0.689 ms | below 0.01 ms | 0.043 ms | 0.469 ms |

So the lights themselves cost about 0.01 to 0.02 ms and the rest is the opaque pass shading pixels they cover, about
3.5 microseconds a light at 1440p here. Range, not count, is what a game should budget: keep spark lights to a few
metres. Trap for anyone repeating it: at a few hundred microseconds a frame the GPU's clocks decide the answer (the
same arm read 0.14 to 0.40 ms in successive runs at 720p); use a high resolution and interleave.

*Interpolated emission, measured the same way* (2560x1440, `emission` arm, 200 m/s, stepped at 30 Hz): off 0.249 ms a
frame, on 0.245 ms, the simulation pass 0.036 against 0.040 ms, so no measurable cost. The still pair is the proof it
works: with it off the trail is six clumps with 6.7 m gaps (200 m/s over one 30 Hz step), with it on one even line
(`look-interpolated-emission` on the board, stills and 4 s clips).

*Sub-emitters at scale, measured, nothing changed.* A 2,000-particle parent that bursts 8 or 32 children when each
particle dies, into a child pool of 100,000 or 1,000,000 (a 64-triangle sphere each): the update pass is 0.85 ms and
0.74 ms (it only runs the live particles), the draw is what costs: 2.3 ms and 12.9 ms in the transparent pass, 0.34 ms
with no children. So the GPU-side event path is not the limit; the pool's size and what each particle draws are.
A game wanting thousands of sub-sparks should draw them as quads or tiny billboards, not meshes.

**Left, and why.**

- *Smooth trails* (rank 3). The ribbon blend is linear between history points; a Catmull-Rom blend in the vertex
  shader would round corners for free, but it means a per-instance flag in `scene_forward_clustered.glsl` and the
  ribbon's bind-pose maths, in a file the other AAA workers are editing this week. At 250 m/s and 30 Hz the points are
  8 m apart and a track's corners are gentle, so interpolated emission, which this phase did, removes the visible
  artefact first. Next if a ribbon still looks polygonal on a real corner.
- *Swept collision* (rank 5) and a second sub-emitter per parent (rank 6): not started.
- Particle lights have no shadows and no fog scatter; a spark light inside volumetric fog will not scatter.
- The shader bake key reference (`webgpu_tests/bake_key/reference.txt`) needs a refresh on the merged tree: this branch
  changes `shader_rd.h`, which is a toolchain input, and the check needs a release editor plus a web template.

### 2.79 An ocean and water system on native Vulkan Forward+ `PHASE 1 DONE 2026-12-07 (native Forward+)` *(AAA list item 5, board task 113, tag `aaa`)*

The racing game's sea is a spatial shader on a 24 km plane (`src/env/shaders/water.gdshader`): five summed sines for the
normals, a colour picked from the distance to the coast, hand-placed foam. It has no real waves to ride, no depth, no
refraction and nothing a craft can read a height from. This is the engine's answer: a `WaterSurface3D` node with a
simulated sea and a height query that matches it. Native Vulkan Forward+ only; the web build keeps compiling and never
sees the simulation.

**The gap in the 4.8 tree, confirmed 2026-12-07.** There is no water node, no FFT or Gerstner ocean and no height
query anywhere in the engine (`grep` for ocean, water and Gerstner finds only docs and the navigation area names).
Upstream, searched with `gh search` on 2026-12-07 in godotengine/godot and godot-proposals: no pull request for an
ocean or water system; the nearest proposals are #2094 (real-time fluid simulation, open, a different problem) and
#15705 (a downsampled depth buffer readable from shaders, open, which would make a cheaper reflection search). Nothing
to build on, nothing to collide with.

**Where it lives.** A module, `modules/water/`, not renderer code: the sea needs no change to the scene shaders, so
none of the Forward+ files other work is editing are touched.

- `ocean_spectrum.{h,cpp}`: the statistics of the sea. A JONSWAP wind sea plus a narrow swell (wind speed, fetch,
  directions), split into up to four cascades (tile 400 m, 100 m, 25 m, 6.25 m by default) that hold the wave numbers
  in turn without overlapping, so each cascade's grid resolves what it carries. Every mode's random numbers come from
  a hash of (seed, cascade, lattice index), not a stream, so the long waves are the same on every quality.
- `ocean_fft.glsl`, `ocean_gpu.{h,cpp}`: the simulation. Two compute passes per frame over all cascades: rows (evolve
  the spectrum to the current time, derive the eight real fields, transform each row in shared memory) and columns
  (transform, write displacement and slopes, accumulate foam from the Jacobian). Eight real fields are packed two to a
  complex transform, so four transforms do the work of eight. Output is two RGBA16F texture arrays, one layer per
  cascade, handed to the surface shader as `Texture2DArrayRD`.
- `water_surface_3d.{h,cpp}`, `water_shaders.cpp`: the node. A top-level `MeshInstance3D` carries a geometry clipmap of
  nested rings (each twice as coarse as the one inside), snapped per ring to its own grid by the vertex shader from the
  camera position it reads itself (`INV_VIEW_MATRIX`), so the editor's viewports, split screen and cameras need nothing
  from the node. The surface shader is a spatial shader built from a string; the node owns the material.
- The shader: displacement from the cascades (each fades out with the local vertex spacing, so no ring edge has a
  crack to speak of), per pixel normals from the cascades the pixel can resolve (the rest roughens the surface),
  depth colour (the screen's depth buffer gives the water's thickness; red is absorbed first), refraction through the
  screen texture, a short reflection search through the depth buffer with the engine's own sky and light specular
  faded out where it finds something, foam from the stored Jacobian plus a shore line where the thickness goes to
  zero, and an alpha that melts the edge into the ground.

**The CPU query.** `get_height_at(Vector3)` and friends do not read the GPU back. The spectrum is made on the CPU (the
GPU is handed the same h0 texture), so the CPU sums the strongest modes of the two long cascades (as many as carry
99.9% of their energy, at most 4000) directly: every mode sits on an integer lattice, so its phasor at a point is a
product of two precomputed powers and a query is one complex multiply per mode (a few microseconds). The sideways push
of the crests is undone by three fixed point iterations, so the height is the height of the surface you see above that
point. The waves repeat every 512 s (wave speeds are rounded to a multiple of 2 pi / 512, which keeps the phase of
every wave exact however long a race has run).

**The switches.** `RenderingServer.water_set_enabled()`, `water_is_enabled()`, `water_set_quality()`,
`water_get_quality()` (`WATER_QUALITY_LOW/MEDIUM/HIGH/ULTRA`), `is_water_supported()`; project settings
`rendering/water/enabled` and `rendering/water/quality`. A quality change rebuilds the ocean (a shader and texture
creation, a few frames of the fallback plane). Off, or where `is_water_supported()` is false (Mobile, Compatibility, the
web), the node draws a flat plane with a three sine ripple shader and no compute at all, and the height queries still
work, so gameplay does not change with the graphics menu.

| Quality | cascades x texels | mesh cells per ring (spacing) | reflection steps |
| --- | --- | --- | --- |
| Low | 2 x 128 | 64 (1 m) | 8 |
| Medium | 3 x 256 | 96 (0.75 m) | 16 |
| High | 4 x 256 | 128 (0.5 m) | 24 |
| Ultra | 4 x 512 | 192 (0.35 m) | 32 |

**The node.** `WaterSurface3D` (Node3D): waves `sea_state` (`SEA_STATE_CALM/CHOPPY/STORM/CUSTOM`), `wind_speed`,
`wind_direction`, `fetch`, `swell`, `swell_direction`, `wave_height`, `choppiness`, `tile_size`, `random_seed`,
`time_scale`, `wave_time`; look `shallow_color`, `deep_color`, `absorption`, `scatter_rate`, `ambient_glow`,
`reflection_strength`, `refraction_strength`, `normal_strength`, `receive_fog`, `foam_color`, `foam_amount`,
`foam_persistence`, `shore_foam`, `shore_foam_distance`, `view_distance`. Queries `get_height_at(Vector3)`,
`get_heights_at(PackedVector3Array)`, `get_normal_at()`, `get_surface_position_at()`, `is_underwater()`,
`get_water_level()`, `get_query_accuracy()`; state `is_simulation_active()`, `get_displacement_texture()`,
`get_normal_texture()`.

**Keeping the web build alone.** `OceanGPU::device_supported()` is the atmosphere's test (`SUPPORTS_TEXTURE_ARRAY_BINDINGS`,
which every native driver reports and WebGPU does not) plus compute limits for the transform's shared memory; the
`ShaderRD` for the simulation is only created where it holds. Its group carries `GROUP_BAKE_REQUIRES_WATER` (`1 << 12`),
which the shader baker sets as unmet for a target that reports no optional feature, so a web export never bakes it.
The module compiles in the web template (so a scene with a `WaterSurface3D` loads there and shows the flat plane); its
GLSL is not in `wgsl_precompile.py`'s list.

**What was measured** (RTX 4080 SUPER, driver 620.73, 1920x1080, a horizon view that is half water, the GPU shared with
other sessions; best of three runs by 10th percentile of 300 frames):

- **The surface and the mesh** (water drawn minus the flat fallback plane, the same view). On the idle card (clocks
  low, which is the worst case): **Low 0.25 ms, Medium 0.38, High 0.49, Ultra 0.66**. With 1500 layers of overdraw in
  front of the camera so the clocks stay up (the fixed load makes frames 22 ms, and the ocean's work then hides in it):
  -0.09, 0.11, 0.20, 0.32 ms, noise about 0.3. Read it as under a millisecond at every quality.
- **The simulation passes.** The viewport's GPU timer does not see them (they run between frames, from the render
  thread), so `GODOT_WATER_BENCH_REPEAT=N` (a developer aid in `OceanGPU::update`) runs them N times a frame and the
  frame's wall time at N=401 against N=1 gives the cost of one run, 720p, idle clocks: **Low 0.01 ms, Medium 0.03,
  High 0.05, Ultra 0.12** (noise about 0.02).
- **The query.** `get_height_at()` 2.5 us a call from GDScript on a storm sea (it includes the script call),
  `get_heights_at()` 2.6 us a point; the CPU modes are 4000 at most and are summed three times for the sideways push
  of the crests.

**Verified.** The CPU height against what the GPU wrote (`texture_get_data` of the two long cascades at a frozen wave
time, 400 random points over a 1 km square, medium quality): Choppy sea, choppiness 0: the GPU's height has an RMS of 1.01 m; the CPU's differs by 0.053 m RMS, 0.18 m at worst
(the modes it leaves out are 0.26% of the energy: 0.053^2 / 1.01^2 = 0.28%, as it should be). Storm sea with
choppiness 1.0, compared as surface points (the GPU lattice point moved by its displacement): GPU RMS 4.26 m, CPU
error 0.138 m RMS (3%), 0.45 m at worst, 99.9% of the energy carried; at choppiness 1.4 the same 0.141 m, so the
inversion of the sideways push holds. The test is the `--verify` mode of the scratch scene's `main.gd`, which reads
the displacement texture back with `texture_get_data()`.

**Evidence.** Scratch scene (`/tmp/.../water/proj`: a beach, rocks, a pier, a tower and a buoy riding `get_height_at`)
at calm, choppy and storm, and a scratch copy of the racing game with the stand-in shader replaced: hand-offs
`water-look-scratch` (with a video of the waves moving) and `water-look-game`.

**In the racing game.** The stand-in's palette goes in as `shallow_color` and `deep_color`. Three things the scratch
copy showed: the game's depth fog takes its colour from the sky below the horizon (a mauve) and washes the far sea
out, so set `receive_fog = false` or give the sky a ground colour that is sea; the sandbars of `height_at()` stand
0.5 m above y = 0, which the stand-in hides with its own swell, so put the node at about 0.6 m; and `ambient_glow`
keeps the hue under the game's bright sun.

**Not done in phase 1, and why.**

- **Wakes and spray from craft.** Needs a dynamic displacement and foam texture a craft writes into; the cascades are
  read-only to the scene today. The query and the foam texture (`get_normal_texture()`, `.z`) are the seams for it.
- **Caustics and underwater.** The surface is culled from below and there is no underwater fog or caustic projection.
  (Caustics seen from above: done in 2.83. The view from below: 2.85.)
- **Shoreline breakers.** The foam line at zero thickness is there; waves that rise and break on a slope are not.
  (Done in 2.83, with a captured ground map.)
- **Reflections from ray tracing.** The surface is drawn with the transparent objects, after the opaque pass where
  SSR and the ray traced reflections of 2.71 are resolved, so it cannot read them. It does its own short screen space
  search and falls back to the sky and reflection probes. Joining the ray traced reflection buffer is the follow-up.
  (2.83 says why it does not fit and what was done to the search instead.)
- **Mip maps of the cascades.** There are none: a cascade fades out of the normal by pixel footprint instead. Fast
  fly-bys over the finest cascade will sparkle a little at the fade.
- **Several seas at once** each run their own simulation; sharing one between nodes of the same settings is easy but
  not done.
- **Pipeline warm-up.** The surface shader and the compute pipelines compile on first use (a few hundred ms on the
  render thread when a `WaterSurface3D` first appears); `precompile_pipelines()` of 2.75 does not know about them.
- **Rotation and scale of the node** are ignored; only its height matters.

**Files.** `modules/water/*`; `servers/rendering/rendering_server{.h,.cpp}`, `rendering_server_enums.h` (the switch);
`servers/rendering/renderer_rd/shader_rd.h` and `editor/export/shader_baker/shader_baker_export_plugin.cpp` (the bake
bit); docs in `modules/water/doc_classes/WaterSurface3D.xml`, `RenderingServer.xml`, `ProjectSettings.xml`.

### 2.80 Volumetric clouds on native Vulkan Forward+ `DONE 2026-12-07 (native Forward+; phase 1, shape pass and art controls)` *(AAA list item 8, board task 116, tag `aaa`)*

A raymarched cloud layer with a weather map, lit by the sun and the physical atmosphere (§2.77), that shadows the world,
costs a fraction of a millisecond and does not smear at 250 m/s. Native Vulkan Forward+ only; the web build keeps
compiling and never sees any of it.

**The gap in the 4.8 tree, confirmed 2026-12-07.** The sky has no clouds that live in the world: `PhysicalSkyMaterial`
and `ProceduralSkyMaterial` draw a gradient, a sky shader can paint a flat 2D cloud texture on the dome, and the volumetric
fog is a froxel volume tens to hundreds of metres deep. A sky-shader cloud has no depth (mountains and towers cannot
stand in front of or inside it), no shadow on the ground, no parallax when the camera moves 200 m, and nothing takes
the atmosphere's sunset colour. Upstream, searched with `gh search` on 2026-12-07: godot-proposals #11781 (open, procedural
clouds in `ProceduralSkyMaterial`), #835 (open, texture inputs for clouds on `PhysicalSkyMaterial`) and #8580 (open,
ray marched volumetric fog). No pull request, no code.

**Model.** One spherical shell above the planet the atmosphere already describes (base altitude and thickness in
metres, curved with the planet so the layer meets the horizon and does not run off to infinity), filled with a density
field from three tileable noise textures that a compute pass bakes once at start up:

- a **weather map** (2D, 512 x 512, tile 48 km times the scale): R coverage noise, G cloud type noise, B wetness (kept for
  the weather task, §2.73 item 12);
- a **shape volume** (3D 128^3 RGBA8, tile 12 km times the scale): Perlin-Worley in R and three Worley octaves in GBA, the
  usual base shape of a cumulus;
- a **detail volume** (3D 32^3 RGBA8, tile 1.2 km times the scale): three Worley octaves that erode the edges.

Density is the shape remapped by the Environment's coverage and the weather map, times a height gradient that moves
from a flat stratus to a towering cumulus with `volumetric_clouds_type`, eroded by the detail volume where the density is
low. Wind scrolls all three textures (the offsets are kept as fractions of each tile in double precision on the CPU, so a
camera a thousand kilometres from the origin still samples cleanly).

**Lighting, from the atmosphere.** The march reads the atmosphere's own LUTs: the sun's colour at each sample comes from the
transmittance LUT at that sample's height and the sun's angle there (so a cloud 100 km away at sunset is redder than the one
overhead, and the planet's shadow puts the sun out), the ambient from the sky-view LUT (the sky above, a ground bounce
below), and the aerial perspective volume hazes the cloud by the distance of its densest part (`L = L_cloud * Tair + Lair *
(1 - T_cloud)`: the in-scatter the cloud's own opacity would otherwise have hidden). The sun's light through a cloud is
Beer's law over six steps toward the sun, with four octaves of multiple scattering (Wrenninge: attenuation, contribution and
eccentricity scaled per octave) and a dual lobe Henyey-Greenstein phase for the silver lining. The clouds need the
atmosphere on; without it nothing is drawn (the sun and the ambient have nowhere to come from).

**Cost: trace small, resolve in time, composite by depth.**

1. *Trace* (compute, every frame): a quarter to all of the pixels per axis, depending on the quality level (0.25, 0.5, 0.65,
   1.0), one ray per pixel with a sub-pixel jitter that changes every frame and a per-pixel start dither. The shell's
   segment is found analytically; the step count follows its length. Out comes premultiplied light, the transmittance and the
   opacity-weighted distance of the cloud (km) in a second texture.
2. *Resolve* (compute): reprojects last frame's result with the camera's motion and the stored distance (a cloud is a
   point at that distance, so rotation and the 200 m of travel both land right), clamps the history to the 3 x 3 neighbourhood
   of this frame's trace (variance clipping) and blends. History that falls off screen is dropped.
3. *Compose* (a full-screen draw with blending into a colour-only framebuffer of the frame's colour texture, after the sky and
   before the transparent pass, so it works with MSAA as well): bilaterally upsamples the resolved clouds to the full-resolution depth. A pixel whose scene depth is nearer than the
   cloud's stored distance gets none of it (geometry in front of the cloud), a sky pixel gets all.

**Shadows on the world.** A compute pass writes a 2D map of the sun's transmittance through the layer, in a frame
perpendicular to the sun (so every point along a sun ray lands in the same texel, whatever its height), centred on the camera
and snapped to its texel grid so it does not shimmer. The scene shader multiplies the sun's shadow term by it for the
directional light that points at the sun, fading it out as the surface rises through the layer. 256 to 1536 texels over
`volumetric_clouds_shadow_distance` (16 km by default). The volumetric fog does not take it yet.

**The switches.** Per Environment: `volumetric_clouds_enabled`, `volumetric_clouds_coverage`, `volumetric_clouds_density`,
`volumetric_clouds_altitude`, `volumetric_clouds_thickness`, `volumetric_clouds_scale`, `volumetric_clouds_type`,
`volumetric_clouds_brightness`, `volumetric_clouds_wind_direction`, `volumetric_clouds_wind_speed`,
`volumetric_clouds_shadow_strength`, `volumetric_clouds_shadow_distance`, `volumetric_clouds_max_distance`; the same through
`RenderingServer.environment_set_volumetric_clouds()` and `environment_set_volumetric_clouds_look()`. Global quality:
`RenderingServer.environment_set_volumetric_clouds_quality()` with `ENV_VOLUMETRIC_CLOUDS_QUALITY_OFF/LOW/MEDIUM/HIGH/ULTRA`,
default from the project setting `rendering/environment/volumetric_clouds/quality` (Medium). Query:
`RenderingServer.is_volumetric_clouds_supported()`. When the query is false, the quality is Off or the Environment has them
off, the sky is exactly what it was.

**Keeping the web build alone.** Same as the atmosphere (§3 trap 2.77-a): the scene shader's extra binding and code are under
`ATMOSPHERE_ENABLED`, which is empty on the web; the clouds' own shader groups carry a new bake requirement,
`GROUP_BAKE_REQUIRES_VOLUMETRIC_CLOUDS` (`1 << 14`), unmet for any target without `SUPPORTS_TEXTURE_ARRAY_BINDINGS`.

**What was built (2026-12-07).**

- `servers/rendering/renderer_rd/environment/clouds.{h,cpp}` (the `Clouds` class, one per Forward+ renderer, created next to
  the atmosphere under the same `device_supported()`), `shaders/environment/clouds.glsl` (compute: three noise bakes, trace,
  resolve, shadow) and `clouds_compose.glsl` (the blended full-screen draw). Per render buffer, `RenderBuffersClouds` holds the
  trace, the two halves of the history (colour and opacity-weighted distance, RGBA16F) and the shadow map; a resize or a
  quality change reallocates and starts the history again. `RenderForwardClustered::_render_scene` calls `prepare()` and
  `dispatch()` right after the atmosphere's, and `compose()` after the sky and the post-sky compositor effects.
- The scene shader: `ImplementationData` gained the shadow map's frame (right, up, offsets, sun, base and top height), set 1
  binding 41 is the map (white where there is none), and `cloud_shadow_process()` multiplies the sun's `shadow` term, for the
  directional light that points where the map was made, just before it is packed. All of it is under `ATMOSPHERE_ENABLED`, so
  the web shaders did not change. `GROUP_BAKE_REQUIRES_VOLUMETRIC_CLOUDS` (`1 << 14`) keeps the clouds' two shader groups out of
  a web bake; `webgpu_tests/bake_key/reference.txt` was refreshed for `shader_rd.h` and the scene shader.
- API, exact names. `Environment`: `volumetric_clouds_enabled`, `_coverage`, `_density`, `_altitude`, `_thickness`, `_scale`,
  `_type`, `_brightness`, `_wind_direction`, `_wind_speed`, `_shadow_strength`, `_shadow_distance`, `_max_distance`.
  `RenderingServer`: `environment_set_volumetric_clouds()`, `environment_set_volumetric_clouds_look()`,
  `environment_set_volumetric_clouds_quality()` with `ENV_VOLUMETRIC_CLOUDS_QUALITY_OFF/LOW/MEDIUM/HIGH/ULTRA`,
  `is_volumetric_clouds_supported()`; project setting `rendering/environment/volumetric_clouds/quality` (default Medium).
  Class reference in `doc/classes/Environment.xml`, `RenderingServer.xml` and `ProjectSettings.xml`.
- A developer aid: `GODOT_CLOUDS_BENCH_REPEAT=N` runs the trace N times a frame and `GODOT_CLOUDS_BENCH_SHADOW_REPEAT=N` the
  shadow pass, so a pass's cost is (frame time at N minus at 1) / (N - 1) however small the scene is.

**What was measured (RTX 4080 SUPER, 1080p, Medium unless stated, 2026-12-07).** The scene is nearly empty (the frame is
0.2 ms without clouds), the camera and the sun move every frame, the 10th percentile of 500 frames, best of three rounds run
interleaved (trap 2.78-a: other trees were building and using the GPU, so medians and 90th percentiles are useless here and
the lows are the number). Clouds on, over the same frame without:

| Quality | Trace size | Frame GPU p10 | Added |
|---|---|---|---|
| Off | | 0.245 ms | 0 |
| Low | 1/4 | 0.360 ms | +0.11 ms |
| Medium | 1/2 | 0.522 ms | +0.28 ms |
| High | 2/3 | 0.785 ms | +0.54 ms |
| Ultra | full | 1.503 ms | +1.26 ms |

By pass, the repeat method (minimum of 300 frames, taken with an earlier set of quality levels: trace sizes 0.25, 0.4, 0.5
and 0.75, shadow maps 256, 512, 1024 and 2048): trace 0.07, 0.17, 0.27 and 0.53 ms; shadow 0.01, 0.03, 0.13 and 0.68 ms. The
2048 map at 40 steps was the Ultra surprise, so Ultra now uses 1536 at 32 steps (about 0.3 ms) and the trace at full size.
The resolve and the compose are the rest, under 0.05 ms each at 1080p.

Temporal stability, at 250 m/s with a 95 to 100 degree field of view and the camera yawing, rolling and bobbing, and at a
spin of 150 degrees a second: no smearing, trails or ghosts on the cloud edges or at the horizon in the frames looked at,
because the history is reprojected by each pixel's own cloud distance, not by a depth. Wind at 160 m/s on a still camera
drifts the clouds with no shimmer. From inside the layer the view is a uniform grey fog (right for a cloud), from above it
is a sea of cloud with the ground through the gaps. Evidence: board looks `clouds-look-stills` and `clouds-look-video`.

**Not done, and why.**

- **Forward Mobile, Compatibility and the web.** Out of scope by decision; `is_volumetric_clouds_supported()` is false there.
- **Clouds without the atmosphere.** Nothing is drawn: the sun's colour, the ambient and the haze come from its tables.
- **XR (multiview) and orthogonal cameras.** One perspective view only, as the atmosphere.
- **Clouds in reflections and ambient.** The sky's radiance map, reflection probes and SDFGI see the clear sky, so under an
  overcast the ambient light is still the blue of a clear sky; only the sun is shadowed.
- **The volumetric fog and the aerial perspective take no cloud shadow**, so a light shaft shows where a cloud shadows the
  ground. The shadow map is there to be read by the fog's light pass.
- **Geometry inside the layer.** The compose pass decides per pixel whether the surface is in front of the cloud's
  (opacity-weighted) distance: a tower that stands in the layer gets the clouds in front of it and none behind, and thin
  wisps leave a faint outline on it.
- **A second, high, thin cirrus layer** and **weather** (rain, lightning, wet surfaces; the weather map's third channel is
  baked and unused for it, item 12 of section 2.73).
- **More than one sun.** The brightest directional light that shows in the sky, as the atmosphere.
- **The compose pass sits before the transparent pass but after the sky's own volumetric fog**, so the fog on a sky pixel is
  drawn under the cloud and not over it.

### 2.81 Low latency: NVIDIA Reflex and a vendor-neutral limiter on native Vulkan `BUILT 2026-12-07; no gain measurable on the one test setup` *(AAA list item 7, board task 115)*

Native Linux, Vulkan, Forward+, RTX 4080 SUPER (driver 620.73.04). Nothing here is built for the web: `drivers/webgpu`
never sees it, and `RenderingDevice` answers "not supported" on every driver but Vulkan.

**Facts, with where they came from.**
- **Reflex on Linux Vulkan is `VK_NV_low_latency2`, and the installed driver has it.** `vulkaninfo` lists
  `VK_NV_low_latency2` revision 3 (and `VK_NV_low_latency` revision 2) on 620.73.04. The extension is in the Khronos
  registry (https://registry.khronos.org/vulkan/specs/latest/man/html/VK_NV_low_latency2.html), so its types are already in
  `thirdparty/vulkan` and volk; **no NVIDIA SDK is needed and nothing proprietary comes into the tree**: no fetch script, no
  build flag, no overlay. It needs `VK_KHR_present_id` (feature `presentId`) and a timeline semaphore (Vulkan 1.2 core).
- **The Reflex SDK (`NvLowLatencyVk`) and Streamline are not usable here, and not needed.** Research through Antigravity
  (not checked by me against the repositories): `NvLowLatencyVk` is a Windows DLL under the NVIDIA RTX SDK licence
  (https://github.com/NVIDIA-RTX/REFLEX), so it could not be bundled in an open-source engine anyway; Streamline is Windows
  only; on Linux native apps call the Vulkan extension directly, which is what DXVK-NVAPI and vkd3d-proton do under Proton.
  The same research says driver 615.71.09 fixed `VK_NV_low_latency2` on Wayland swap chains; 620.73 is newer.
- **The shape of the API** (read from the registry text and the headers, confirmed by running it): the swap chain is
  created with `VkSwapchainLatencyCreateInfoNV{latencyModeEnable}` in its `pNext`; `vkSetLatencySleepModeNV` turns the
  mode (and Boost, and a minimum interval) on; `vkLatencySleepNV` **returns at once** and signals a timeline semaphore when
  input should be sampled, so the app waits on it with `vkWaitSemaphores`; `vkSetLatencyMarkerNV` stamps simulation,
  render submit, present and input sample against a present id; `VkLatencySubmissionPresentIdNV` on the submit and
  `VkPresentIdKHR` on the present tie the GPU work to that id; `vkGetLatencyTimingsNV` hands back the stamps.
- **Frame generation and Reflex.** NVIDIA's DLSS-FG programming guide (`DLSS-FG Programming Guide.pdf`, in the SDK
  `doc/` folder `install_dlss.py` fetches) says the real frame is held back to make room for the generated one, which adds
  latency, and that "DLSS-FG works with NVIDIA Reflex" to keep the game responsive. **The NGX API itself takes no latency
  markers**: no header in `include/` mentions Reflex, latency or present ids. So FG needs nothing from Reflex to run; Reflex
  is the app's way to claw the delay back. Our FG presenter is the app, so it carries the frame's present id and the present
  markers on the real frame's present (on its own thread); the generated frame is presented without an id.

**API (all of it exists on every driver; only the answers change).**
- `RenderingServer.set_low_latency_mode(mode)`, `get_low_latency_mode()`, enum `LowLatencyMode`: `LOW_LATENCY_DISABLED`,
  `LOW_LATENCY_ON`, `LOW_LATENCY_ON_BOOST`. Project setting `rendering/low_latency/mode` (default off).
- `RenderingServer.is_low_latency_supported()` (a rendering device is there, so at least the limiter works),
  `is_reflex_supported()` (`VK_NV_low_latency2` is), `get_low_latency_backend()`, enum `LowLatencyBackend`:
  `LOW_LATENCY_BACKEND_NONE`, `_LIMITER`, `_NVIDIA_REFLEX`.
- `RenderingServer.get_low_latency_statistics()`: the last 240 frames' interval, its standard deviation and maximum, CPU
  work, time blocked, time slept, frame start to present; with Reflex also the driver's `reflex_*` stamps.
- Project setting `rendering/low_latency/use_vendor_path` (default true): false keeps the limiter on NVIDIA, to compare.
- Global, not per viewport: the sleep belongs to a swap chain, so it applies to the main window.

**Where the code is.** `servers/rendering/rendering_low_latency.{h,cpp}` (`RenderingLowLatency`, owned by
`RenderingServer`), called from `Main::iteration()`: `frame_begin()` first (input sample and simulation-start markers),
`simulation_end()`, `render_submit_begin()/end()` around the draw, then `work_end()` and `frame_wait()` after
`OS::add_frame_delay()`, i.e. right before the next frame's input is polled. `RenderingDevice::screen_low_latency_*` and
`take_blocked_usec()` (fence waits, swap chain acquire, plus the driver's time inside the present call) reach the Vulkan
driver (`swap_chain_low_latency_*`, `low_latency` struct, present ids on `command_queue_execute_and_present()`). The sleep
wait happens outside the device lock. `DLSSVulkan::PresentRequest` carries the id and marker function for the real frame.

**The limiter.** On anything but Reflex, the CPU's blocked time each frame (frame fences, acquire, present) is how far
ahead of the GPU and the display it is. It sleeps before the next frame's input for that much minus a margin (0.6 ms plus
three times the CPU frame time's deviation; 0.25 ms in boost, which also spins the last 300 us of the sleep). **A wait is
only slack if it shrinks when the delay grows**, so the delay is raised in probes of six frames and a probe that did not
shrink the wait by at least 40% of its step is undone and not retried for 16, 32, ... windows; a frame that blocked less
than the margin backs the delay off at once. A first version that just chased the blocked time ran away to its 50 ms cap on
the test setup (below), because most of the wait there is not slack.

**Measured, and what it does and does not show.** The racing game (a scratch rsync copy, `.godot` imported there, game
settings as shipped: DLSS Quality, V-Sync on) at 1920x1080 in a private headless GNOME Shell on a 120 Hz virtual monitor
(`GODOT_DLSS_FG_LOG`; the engine's own `GODOT_DLSS_FG_LOG` gives frame start, GPU done and real present per frame). Latency
here is engine frame start (input polled just before it) to the GPU finishing the frame, or, with frame generation, to the
real frame's present call; **not photons**: the virtual monitor has no scan-out. The machine was shared (load average 20
to 25 on 24 cores, other builds, other GPU users), so single runs differ by 5 ms; the table is the median of the per-run
means.

| Frame gen | Mode | Start to GPU done, ms | Start to real present, ms |
|---|---|---|---|
| off | off | 13.4 (5 runs; 9.5 to 14.6) | same |
| off | Reflex on | 13.4 (8.6 to 14.2) | same |
| off | limiter on | 13.3 (10.3 to 13.9) | same |
| on | off | 11.6 | 20.8 |
| on | Reflex on | 12.4 | 21.3 |
| on | Reflex on + boost | 11.3 | 20.0 |
| on | limiter on | 10.7 | 19.4 |
| on | limiter on + boost | 11.6 | 20.9 |

- **No mode changes latency by more than the noise (about 1 ms) on this setup.** The reason is in the numbers: the game
  runs at the display's 120 Hz with the CPU idle about 4 ms a frame, and that 4 ms sits inside `vkQueuePresentKHR`, constant,
  whatever the delay (`GODOT_LOW_LATENCY_FIXED_DELAY_US` sleeps a fixed time: 1, 2, 3.5, 5 ms of delay left the blocked time
  at 4.2, 4.3, 5.4, 7.8 ms against 4.3 with none, and made the frame slower, not faster). It is the headless compositor taking the frame, not a
  queue of frames ahead, so there is no slack for either backend to take. Start to GPU done is already about one frame in
  every mode. A deeper queue (`frame_queue_size` 4, 5 swap chain images) did not make one form either.
- **Frame generation adds about 9 ms** between GPU done and the real present in every mode (the half real frame the
  presenter holds the real frame back for). Neither Reflex nor the limiter removed it, because the hold is the presenter's
  and the frames are not queued ahead of it.
- **Pacing at 120 Hz.** Frame interval spread with FG off: standard deviation 1.4 to 1.7 ms in the quiet runs of every mode,
  5 to 8 ms in the busy ones, with no consistent difference between modes. The existing pacing was not uneven in a way a
  mode fixes, so no pacing change was made and there is no frame-time graph.
- **Not shown, so not claimed:** a gain on a real X11 or Wayland desktop with a display that queues frames. That is the case
  Reflex is built for, and checking it needs a run on the user's own
  display with a photodiode or a high-speed camera, which I could not do without touching the desktop. The code paths
  (sleep, markers, ids, timings, limiter probe) are exercised and behave: with Reflex on, `vkGetLatencyTimingsNV` returns
  64 finished frames with every stamp filled.
- **The driver's stamps do not match the fence measure and I have not found out why.** `reflex_input_to_gpu_end_ms` is
  23 to 35 ms where the fence says the GPU was done 7 to 13 ms after frame start; the per-frame dump (run with
  `GODOT_LOW_LATENCY_LOG=1`) puts the driver start of the frame about 10 ms after the present ends and the GPU 4 ms later
  again. Possibly the driver's stamps include the compositor hand-off on Wayland, or a clock offset; until that is
  understood, treat `reflex_*` as the driver's own view, not as input to photon.

**Debug switches** (environment variables, none needed in use): `GODOT_LOW_LATENCY_LOG=1` (limiter windows and the
driver's last frames' stamps), `GODOT_LOW_LATENCY_FIXED_DELAY_US=<n>` (sleep exactly that, controller off).

**Not done.** Per-viewport or per-window mode; Direct3D 12 and Metal; `vkQueueNotifyOutOfBandNV` for work outside the frame
loop (the transfer workers' submits are not tagged); a Reflex "flash" marker for a latency analyser; `present_wait`
based pacing; syncing the limiter with variable refresh rate; running it on the real desktop display.

**Trap 2.81-a: a delay is not free.** Sleeping lets the CPU and GPU clocks fall: with a fixed delay the CPU's own work
grew from 4.6 ms (1 ms of delay) to 7.9 ms (5 ms) and the frame got slower, not faster. That is why Boost exists, and why the limiter takes only the
slack it can prove (probe and undo).

**Trap 2.81-b: the headless test display throttles in `vkQueuePresentKHR`.** About 4 ms of every frame, constant. A
controller that treats every blocked millisecond as slack ratchets its delay up for ever. Test any change to the limiter
with `GODOT_LOW_LATENCY_FIXED_DELAY_US` first: if the blocked time does not shrink as the delay grows, it is not slack.

**Files.** `servers/rendering/rendering_low_latency.{h,cpp}`, `main/main.cpp`; `rendering_device{,_driver}.{h,cpp}`,
`rendering_server{,_enums}.{h,cpp}`; `drivers/vulkan/rendering_device_driver_vulkan.{h,cpp}`, `dlss_vulkan.{h,cpp}`; docs
in `RenderingServer.xml`, `ProjectSettings.xml`.

### 2.82 Terrain and foliage: a heightmap terrain with a geometry clipmap on native Vulkan Forward+ `PHASE 1 DONE 2026-12-07` *(AAA list item, board task 117, tag `aaa`)*

The racing game flies over open ground at 100 to 300 m/s with a wide field of view. The engine has no terrain: a scene
that wants hills today imports one big mesh, which has no level of detail, no layered material and no collision that
follows it. This item adds the terrain first, then the things that sit on it. It is split into phases below; **phase 1
(the terrain itself) is built**, the rest are written down and not started.

**What exists, surveyed 2026-12-07.**

- Upstream: godot-proposals #445 ("Add a built-in terrain system", open since 2019) and #6121 ("Implement Terrain", open).
  Neither has a pull request behind it. `HeightMapShape3D` (collision only) and `GridMap` are all the engine ships.
- [Terrain3D](https://github.com/TokisanGames/Terrain3D) (MIT, a C++ GDExtension by Tokisan Games) is the add-on people
  use. Geometry clipmap, regions of up to 2048 texels, a control map that picks up to 32 textures per texel, height
  blending, an instancer that scatters `MultiMesh` foliage, an editor with brushes.

**Decision: build it into the fork, as a module, and do not integrate Terrain3D.** The reasons, in order of weight:

1. It is a GDExtension, and the fork's web templates and its own rendering settings are the point of the fork.
   An add-on on `godot-cpp` cannot read `RenderingServer.terrain_get_quality()`, cannot be baked by the WebGPU shader
   baker, and breaks whenever the fork changes an engine API (the `Color` enum trap, §3 trap 112, is the same
   kind of break).
2. Its data model is regions of files with its own editor. The racing game wants one heightmap, a handful of layers and
   a rule-based paint, driven from a script. Terrain3D's strength (an in-editor sculpting workflow) is a second project;
   its cost (a control-map format, a region system) is paid even by a user who only wants to fly over a heightmap.
3. The LOD scheme is the part the game depends on, and it needs to be understood to the vertex: no popping or cracks at
   300 m/s. Owning it is cheaper than auditing someone else's.

Ideas taken from Terrain3D, not code: the clipmap, layer texture arrays, height blending, `MultiMesh` instancing for the
foliage phase. A game that already uses Terrain3D keeps using it; the class names do not collide (`HeightmapTerrain3D`,
`TerrainLayer`).

#### Phases

| Phase | What | Status |
|---|---|---|
| 1 | `HeightmapTerrain3D`: clipmap LOD with geomorphing, `HeightMapShape3D` collision, layered splat material with height blending, rule-based layers, `rendering/terrain/quality` | **DONE** |
| 2 | Sculpt and paint: runtime edits to height and splat maps (dirty-rectangle texture updates, collision patching), an editor plugin with brushes, a road/decal layer painted into the splat map | open |
| 3 | Runtime virtual texturing for the layered material (one page table, a tile cache, roads and decals baked into pages) so that a layer count above 8 and long view distances cost a fixed number of samples | open |
| 4 | Foliage: GPU-instanced grass and trees from the terrain's rules (a compute pass writes a visible-instance list per chunk), wind from one shared field, craft interaction (a pushed-grass texture written by nearby bodies), density from the splat layers | open |
| 5 | Impostors for trees at distance (octahedral atlases baked from a mesh), and a hierarchical LOD for distant scenery (merged proxy meshes per terrain tile) | open |

Phases 4 and 5 depend on §2.76 (GPU-driven culling) for their draw counts, and on the terrain exposing chunk bounds,
which phase 1 does not do on purpose (see "What phase 1 does not do").

#### Phase 1: how it works

**Node and resources** (`modules/terrain/`, class docs in `modules/terrain/doc_classes/`):

- `HeightmapTerrain3D` (`Node3D`): `heightmap` (a `Texture2D`, red channel), `height_scale` (metres per unit of the
  channel), `texel_size` (metres per texel), `layers` (up to 8 `TerrainLayer`), `splat_map_a` / `splat_map_b` (optional
  painted weights), `use_layer_rules`, `height_blend`, `cast_shadows`, `visual_layers`, and the collision group
  (`collision_enabled`, `collision_downsample`, `collision_layer`, `collision_mask`). Queries: `get_height_at()`,
  `get_normal_at()`, `is_position_inside()`, `get_terrain_size()`, `get_height_range()`, `get_clipmap_info()`.
  Only the node's position is used; rotation and scale are ignored.
- `TerrainLayer` (`Resource`): `albedo`, `normal`, `roughness_texture`, `height_texture`, `tint`, `tile_size`,
  `roughness`, `normal_strength`, `height_influence`, and the placement rules `rule_enabled`, `rule_min_height`,
  `rule_max_height`, `rule_height_falloff`, `rule_min_slope`, `rule_max_slope`, `rule_slope_falloff`, `rule_noise`,
  `rule_noise_scale`, `rule_strength`.
- `RenderingServer.terrain_set_quality()` / `terrain_get_quality()` / `is_terrain_supported()` and the project settings
  `rendering/terrain/quality` and `rendering/terrain/layer_texture_size`. `is_terrain_supported()` is false only on the
  dummy renderer; the terrain then keeps its data, queries and collision and draws nothing. The shader is an ordinary
  spatial shader with vertex texture fetch, so it needs no bake requirement bit, no renderer code and runs on Mobile and
  Compatibility too (not measured there).

**Geometry clipmap.** The terrain is drawn as nested square rings of grid cells around the camera. Ring `L` has cells
`2^L` texels across, is `4 * block` cells on a side with a hole `2 * block` cells on a side where ring `L - 1` sits.
Level 0 has no hole. The block is 16, 32, 48 or 64 (quality Low to Ultra), so a ring covers `2 * block * 2^L` texels
either side of the camera. The number of levels is the least that reaches the far end of the map.

- A ring is four strips (bottom, top, left, right) of meshes made once and shared by every level and every placement;
  the strip sizes are `4 * block` by `block - 1, block, block + 1` and `block - 1, block, block + 1` by `2 * block`.
  Each frame, ring `L` is centred on the camera rounded to a multiple of `2 * 2^L` texels. The finer ring is then off
  centre in its hole by -1, 0 or +1 cells, which is why the strips change size by one cell and nothing else. All of the
  layout is `HeightmapTerrain3D::compute_layout()`, which the unit test checks for gaps and overlaps at ten camera
  positions on two block sizes.
- **Cracks.** Every vertex of every ring is computed by the same function of its position in texel space: the heightmap
  is fetched with `texelFetch` and interpolated by hand, so the same position gets the same height whichever ring draws
  it. A ring's outer edge lies on the next ring's lattice.
- **Popping.** In the outer band of a ring (from about 70 % of the way to its outer edge) a vertex on an odd lattice line
  slides back one cell towards the coarser lattice, by a factor that is a function of the *camera's* distance, not of the
  snapped ring centre. At the outer edge every vertex is where the coarser ring has one, so the surfaces are identical;
  inside the band the change is continuous in camera position, so the ring snapping each `2 * 2^L` texels moves no
  visible surface. The band starts beyond the finer ring's furthest hole edge, so the inner edge of a ring is never
  morphed. Shading does not depend on the ring: the normal comes from a normal texture sampled per pixel, not from the
  vertices.
- **Culling.** Each strip is an instance with a custom AABB from the height range, so the frustum culls strips that are
  behind or beside the camera. Strips wholly outside the map are hidden.
- **Motion vectors.** The strip's position is an instance shader parameter, not its transform, so the previous-frame
  evaluation that TAA and FSR 2 use sees the same lattice and reports zero motion for the ground, instead of a
  whole-cell jump each time a ring snaps.

**Material.** One `ShaderMaterial` for the whole terrain.

- The per-texel data is two textures: heights as `RF` (nearest, read with `texelFetch`) and the unit normal's x and z as
  `RG8` (linear). Both are made on the CPU at load, in parallel, from the heightmap: a 2049 by 2049 map takes well under
  a second. Heights are also kept on the CPU for the queries and the collision.
- The layers are two `Texture2DArray`s built at load: albedo with roughness in alpha, and normal (x, y) with height
  in blue. Textures are resized to the biggest layer texture, capped by `rendering/terrain/layer_texture_size`
  (default 2048), and given mipmaps.
- Weights come from two `RGBA8` splat textures (8 layers). With no `splat_map_a`, they are generated from the layers'
  rules on the CPU: layer 0 is the base and takes what is left; layers 7 down to 1 take their share by height band,
  slope band and a two-octave value noise that roughens the edges. Painted maps take over when assigned.
- The pixel shader keeps the strongest 2, 4, 4 or 8 layers (Low to Ultra), samples each with explicit gradients so the
  branch is safe, and blends them with height blending (a layer's weight plus its height texture's value, kept within
  `height_blend` of the highest). Detail normals are combined with the terrain normal as a world-space offset.
- High and Ultra map steep slopes (normal.y below 0.82) from the side as well, so cliffs do not stretch the top-down
  projection; Ultra adds a second, rotated, lower-frequency lookup per layer blended by a low-frequency noise so a tile
  does not repeat visibly.

**Collision.** A `StaticBody3D` with a `HeightMapShape3D`, built in a game (not in the editor), as an internal child.
`collision_downsample` samples every `n`th texel (resampled so the shape covers the same area when the map size minus
one is not a multiple of `n`). The shape is scaled by the texel size through the `CollisionShape3D`'s transform.

#### Quality table

Measured 2026-12-07 on the RTX 4080 SUPER, native Vulkan Forward+, 1920 x 1080, field of view 100, the 2049 x 2049
map at 4 m a texel (an 8 km square with 700 m of relief), a directional light with a 600 m shadow cascade, flying at
250 m/s along `webgpu_tests/terrain/project/main.gd`'s path. Cost is `viewport_get_measured_render_time_gpu()`, the
**10th percentile** of 800 frames, over two runs (both runs agree to 0.01 ms at Low, Medium and High, 0.03 at Ultra). The
GPU was shared with other builds and tests while this ran, so the medians and 90th percentiles are not worth quoting;
p10 is the figure that survives that. The scene without the terrain costs 0.07 ms, so the last column is the terrain's own.

| Quality | Clipmap block | Levels | Draws | Triangles in view | Layers a pixel blends | GPU p10 | Terrain's share |
|---|---|---|---|---|---|---|---|
| Low | 16 | 8 | 22 | 40 k | 2 | 0.32 ms | 0.25 ms |
| Medium (default) | 32 | 7 | 19 | 143 k | 4 | 0.37 ms | 0.30 ms |
| High | 48 | 6 | 16 | 286 k | 4 + side mapping | 0.46 ms | 0.39 ms |
| Ultra | 64 | 6 | 15 | 476 k | 8 + side mapping + anti-tiling | 0.53 to 0.56 ms | 0.46 to 0.49 ms |

The cost is nearly all pixel work: the terrain covers most of the screen, and its vertex cost is a few hundred thousand
triangles with four texel fetches each. That it is under half a millisecond at Ultra is the reason to leave the default at
Medium rather than Low: Low saves 0.05 ms and shows the clipmap's rings at 32 cells instead of 64.

**Checks** (`webgpu_tests/terrain/run.sh`; unit tests in `modules/terrain/tests/test_terrain.h`):

- *Rings tile.* `compute_layout()` against ten camera positions on two block sizes: no gaps, no overlaps, every strip on
  its ring's lattice. A unit test, so a regression is caught without a GPU.
- *Cracks.* A 640 x 360 fly-over at 750 m/s equivalent (12.5 m a frame) with a pure magenta background: a magenta pixel
  below a column's skyline is a gap in the surface. Low: 2 stray pixels in 45 frames (both single anti-aliased pixels at
  a spire's tip, beside white snow), High and Ultra 0. **To prove the check can fail**, the morph was switched off in a
  scratch build: 559 pixels. Nothing was left in the tree.
- *Pops.* The same view 0.0005 texel either side of the camera position where ring `K` snaps, against a control that
  moves as far without crossing a snap, K = 0 to 4. With the morph: across the snap 33, 25, 37, 28, 6 differing pixels
  against 39, 29, 26, 28, 13 for the control, so the snap is not seen. Without the morph (the same scratch build): 131
  against 31 at K = 2, so the check can see a pop. The residual 10 to 40 pixels in the control is the shadow cascades and
  the camera moving 2 mm.
- *Collision.* 400 vertical rays at random points against `get_height_at()`: worst error 0.3 mm at
  `collision_downsample` 1 on Box3D (the default), Jolt and GodotPhysics3D alike (selected through the project setting;
  the `--physics-engine` flag is not enough here, the script prints the setting), 1.2 m at 2 on this very rough map.
- *Editor.* The editor opens a scene holding a `HeightmapTerrain3D` headless without an error.

**Look**: the hand-off screenshots and the fly-over video are on the board, task 117.


#### What phase 1 does not do

- No chunks, so no per-chunk occlusion culling or streaming: the heightmap lives whole in GPU memory (about 14 bytes a
  texel plus the splat maps) and on the CPU (4 bytes a texel). A map of 4097 by 4097 is 230 MB; the limit is 64 million
  texels.
- Editing at run time (phase 2): changing the heightmap rebuilds everything.
- The terrain does not receive decals or roads except by painting the splat maps by hand (phase 2 and 3).
- Not measured on the web: the module builds there (no native-only code), the shader uses only features WebGPU has, but
  the task is native Vulkan Forward+ only.

### 2.83 Water upgrades: what makes a sea look like a AAA one `PHASE 1 DONE 2026-12-07 (native Forward+)` *(board task 127, follows 2.79)*

The user looked at the 2.79 ocean and said "right direction, but research what makes AAA water look so amazing". The
research (two sourced reports, kept with the board task) ranked what a sea like that does that ours did not. This is
those items in that order, each a `WaterSurface3D` property with a look, native Vulkan Forward+ only (the web keeps the
flat plane and compiles the same code). Nothing here changes the height queries.

**What I checked before building.** The reports are another model's work. The load-bearing claims:

- *Slope variance from the spectrum.* A pixel that cannot resolve a cascade sees its waves as slope variance, and for a
  Gaussian sea that is the sum over modes of `k_i k_j |h|^2` (Parseval). Checked against the slope texture the GPU wrote
  (`get_slope_variance()` against the mean of `sx^2, sz^2, sx sz` over every cascade layer read back
  with `texture_get_data`, at a frozen wave time): choppy sea (0.03259, 0.02706, 0.00886) from the GPU against (0.03264,
  0.02711, 0.00890) from the spectrum, storm (0.05227, 0.04457, 0.02191) against (0.05242, 0.04466, 0.02200). Within 0.3%.
- *Beckmann with a covariance is the right lobe.* `D(h) = exp(-q/2) / (2 pi sqrt(det S) cos^4 theta_h)` with `q` the
  Mahalanobis distance of the half vector's slope, `S` the slope covariance: it integrates to one over the projected area,
  and for `S = sigma^2 I` it is Beckmann with `alpha^2 = 2 sigma^2`. The report's text mixes that up; the code uses the
  covariance directly.
- *The report's caustic ranking assumed a Hessian from the slope texture would do.* It does not: the second derivative
  of a texture is noise below a metre of depth (see below).

**1. Wave slope variance, anisotropic glitter (`slope_filtering`, `glitter_strength`).** Each cascade that fades out with
the pixel's footprint hands `(1 - w^2) V_c` of its slope covariance `V_c` to the pixel's roughness, in world axes, from
`OceanSpectrum::get_wave_statistics()` (computed once per spectrum, a loop over the grid; at Ultra a millisecond or two).
The surface shader now has a `light()` function, because the engine's GGX is isotropic: it evaluates the covariance
Beckmann lobe, so the sun's highlight is stretched along the view as on a real sea, and does not move when the
resolution does. It also sets the roughness the engine's sky reflection uses (`trace(S)^(1/4)`), lowers Fresnel at
grazing angles by the roughness (Lagarde), and rolls the brightest part of the highlight off (`x / (1 + 0.4 x)`) after a
`glitter_strength` of 0.6: physically a sea's glitter is several times brighter than anything else in view, which turns
the path into a white slab on a tonemapped screen. **Measured** (1080p, `sun` pose, 12 frames at a fixed 30 fps, the
high-pass of the luminance, i.e. frame minus its 7x7 blur, over the water): high-pass energy 0.0281 to 0.0154 on a choppy
sea and 0.0410 to 0.0302 in a storm; frame to frame change of it 0.0310 to 0.0187 and 0.0599 to 0.0450. With the
filtering alone switched off (everything else new) the choppy figure is 0.0204, so a quarter of the improvement is the
variance and the rest is the narrower normal the reflection reads and the rolled off highlight. A storm gains less
because its resolved waves are steep.

**2. Crest scattering (`crest_scattering`, `crest_color`).** Light through a thin crest towards the eye, in `light()`:
`pow(saturate(V . -(L + 0.6 N)), 3)` (the Barre-Brisebois form) times a thickness that is the crest's height over the sea's
height spread plus the pinch of the Jacobian. Everything is already in the shader; no extra texture reads.

**3. Caustics (`caustics`, `sun_path`).** Reconstructs the seabed from the depth buffer behind the water, lays a
procedural filament pattern (four folded sine fields, two layers drifting opposite ways, a slightly different offset per
colour for the fringes) along the refracted sun ray, and multiplies the colour behind the water. The pattern is not wave
locked: I first built the physically motivated version (`1 / det(I + a H)` with the Hessian of the surface from
differences of the slope texture) and it is a speckle, not a web of lines, because the second derivative of a texture
two texels apart is noise at the scale caustics form (Hessian version removed; the commit history has it). The sun comes
from `sun_path` or the first visible `DirectionalLight3D`, found by walking the tree every two seconds while none is
cached. Faded out below 4 to 16 m of water, and not drawn at Low. **Trap 2.83-a: `mix(1.0, gain, 0.0)` is NaN when `gain`
is infinite**, and the pattern's `1 / length(...)` is, so a sea turned white wherever the caustic ran: clamp the gain
before the mix.

**4. Reflections: ray traced reflections not used, the depth search improved.** The ray traced reflections of 2.71 are
launched from the G-buffer the depth pre-pass writes (depth and normal/roughness of the opaque surfaces) and read back by
the scene shader at the pixel's screen position. The water is a transparent surface drawn after the opaque pass, so it is
not in that G-buffer, and putting it there (a proxy surface in the pre-pass) would put the water's top into the depth
buffer that the water reads to find what is underneath it, which is how it gets its thickness, refraction and caustics.
Doing the trace inside the water's own shader needs ray queries, which a spatial shader cannot use. So the 2.71 path does
not fit without a second copy of its resolve, and I did not build one. Instead the existing march was fixed where it
was visibly wrong: on the game's beach the reflection was a stipple of single pixels. It marches a smoothed normal (the
cascades the pixel covers at least four times, so the finest ripples do not choose the ray), refines a hit by bisection,
accepts a thicker hit (`3 stride + 1 m`, because a ray at a grazing angle passes behind a thin strip of beach and was
counted a miss), reads the screen's mip chain at a level that grows with the cone's width (`log2(alpha * travel / pixel)`)
and fades the hit out with roughness. A per pixel jitter of the start was tried and gave a dither pattern that only
temporal anti-aliasing would hide; it is out. A hierarchical depth buffer would help rays that skip over thin geometry;
the engine has none for the transparent pass (the fork's occlusion culling keeps one, of last frame's depth, in a layout
the water cannot bind), so that stays open.

**5. Shoreline (`shore_waves`, `shore_wave_height`, `shore_wave_period`, `shore_extent`, `shore_capture_mask`).** The
water needs the ground to know where the shore is, and the depth buffer from the main camera is the wrong place to read it:
it gives the ground along the view ray, which moves with the camera. So `WaterSurface3D` renders the ground itself.

- *Capture.* An orthographic camera looking down, on a viewport of its own (`viewport_create` and friends, nothing in
  the scene tree), made when the camera has strayed a quarter of the window (never more often than every 0.4 s) and on
  `request_shore_capture()`. A compositor effect at the post-opaque stage hands the viewport's depth texture to the
  `OceanGPU`, whose compute pass (`water_shore.glsl`, `MODE_GATHER`) writes the ground map: height, slope (over three
  texel scales, so a bumpy terrain does not make the waves wobble), and a valid flag. The window is a whole number of
  texels so the same ground is the same numbers in every capture. The water's own vertex shader draws nothing into the
  capture (`CAMERA_VISIBLE_LAYERS` bit 30; assigning `POSITION` in a spatial `vertex()` was tried first and removes the
  whole surface even when its `if` never runs: **trap 2.83-b**).
- *Waves.* `MODE_SIM`, every frame over the window. The phase of a wave is `-F(k0 d) / slope - omega t` with `F(u) =
  sqrt(u^2 + 4u)` an approximation of the integral of the wave number (Eckart's dispersion), so the crests follow the
  isobaths however the beach bends. Height grows by Green's law until it reaches 0.78 of the depth, then follows it down;
  close to the waterline a swash tongue (0.7 of the offshore height) keeps going up the beach with its height decaying
  and a slower phase. The profile steepens and warps towards a sawtooth as the wave breaks, the crest leans towards the
  land, and the foam of the crest decays behind it (0.6 a second). Crest position and height vary along the shore with
  noise. The sea's own waves are scaled to 15% in the shallows (`sea_weight`, the same function in the vertex shader).
- *Texture cost.* Medium 512x512, High and Ultra 1024x1024: the ground RGBA32F, waves and swash RGBA16F, plus a previous
  copy of the two for when the window moves (the maps are read back at the shifted position, so the wet line survives
  a recapture); 48 MB at 1024.
- *Not done.* The shoreline crests do not refract around headlands by anything but the isobaths; there is no longshore
  current; the surf is the same everywhere along a straight beach apart from the noise. `shore_wave_height` is one value
  for the whole coast, not read from the spectrum.

**Waterline and underwater view: 2.85, not here.** The buoyancy work (2.85) landed on `webgpu-4.8` while this
was being finished and built the view from under the surface (fog, absorption, a waterline split, its own caustics:
`caustics_strength` and friends). The two sets are different things: `caustics` here is the web of light on what a camera
above the sea sees through it, `caustics_strength` there is the same light for a camera below it. The statement in 2.85
that "nothing seen from above the surface gets caustics" was true until this section. Spray particles: not built.

**The height queries follow the shore (the 2.85 constraint).** Buoyancy reads `get_height_at()`, so a shore that changes
the drawn surface has to change the answer. The surface shader scales the sea's own waves by a weight of the water's
depth and adds the shore wave; the CPU now does the same. After each capture the ground map is read back
(`texture_get_data_async`, 16 MB at 1024 texels, once per capture) and `_apply_shore_height()` evaluates `sea_weight`
and the shore wave (the same formulas as `water_shore.glsl`, ported line for line, including its hash noise) at the four
texels round the point and interpolates, as the GPU's sampler does; only the horizontal lean of the crests is left out.
`get_height_at()`, `get_heights_at()` and the height of `get_surface_position_at()` use it; `get_normal_at()` does not (the
long waves' normal, un-shrunk). **Checked** with a frozen sea, `webgpu_tests/water_look/run.sh x --shorecheck`: 3433 random
points over the beach where the shore wave is above 2 mm, GPU map (half precision, bilinear) against `get_height_at()`:
rms 0.376 m of wave, rms difference 0.015 m, largest 0.107 m (at a steep crest, where a phase of 100 rad turns single
precision rounding into a few millimetres). The old check (`--verify`, shore off) is unchanged: rms difference 0.053 m on
a 1.01 m rms sea at Medium, where the CPU sums only the two long cascades. `webgpu_tests/buoyancy/run.sh` passes after the
merge (headless, so with no shore data; the shore is untested under floating bodies).

**Cost** (RTX 4080 SUPER, 1920x1080, the viewport's own GPU timer, p10 of 300 frames under a fixed 1500 layer overdraw
so the clocks stay up, best of three; the card is shared). The simulation passes run between frames and the viewport
timer does not see them; the shore passes are in that group.

Ultra quality, a view that is half water (`horizon`) and a view down a beach (`shore`), 1920x1080, no overdraw
load (the frames are under a millisecond, so the clocks are low and the figures are an upper bound; best of three
runs by the 10th percentile of 600 frames, repeatable to about 0.02 ms). The overdraw load of 2.79's table was tried
first and is useless for a cost this small: the 22 ms frame it makes buries it in a run to run noise of 0.7 ms.

| GPU ms, viewport timer | horizon view | shore view |
| --- | --- | --- |
| 2.79 water (the previous binary) | 0.84 | 0.78 |
| this water, crest scattering, caustics and shore waves off (the new light(), slope variance, the new reflection march) | 0.85 | 0.82 |
| + crest scattering | 0.83 | 0.79 |
| + caustics | 0.96 | 0.84 |
| + shore waves (the surface's share) | 0.89 | 0.82 |
| all on | 0.95 | 0.89 |

So the whole of this section costs 0.11 ms at Ultra against 2.79 on both views. Outside the viewport timer:

- *The shore simulation pass* (1024x1024 texels, High and Ultra): about 0.06 ms a run (wall time of a CPU bound frame
  at `GODOT_WATER_SHORE_BENCH_REPEAT` 41 against 1; noise 0.01 ms). Medium (512x512) a quarter of that.
- *A ground capture*: one orthographic render of the scene's opaque geometry at 1024x1024 plus the gather pass, made
  when the camera has strayed a quarter of the window, at most every 0.4 s. On the small scratch scene (a dev build, CPU
  bound) it lengthens its frame by 2 to 7 ms (the longest frame 30.5 ms against 28.9 and 23.9). In a real scene it is a
  second view of the scene's static geometry; `shore_capture_mask` leaves out what is not needed, and
  `shore_waves = 0` takes it away.
- *The spectrum statistics*: a loop over every grid texel of every cascade when the spectrum changes (a few
  milliseconds at Ultra on the main thread, once), not per frame.
- *Memory at 1024 texels*: 16 MB for the ground map, 8 MB each for waves, swash and their two copies, 48 MB.


**Files.** `modules/water/water_shaders.cpp` (the surface shader), `water_shore.glsl`, `ocean_gpu.{h,cpp}` (the shore
maps), `ocean_spectrum.{h,cpp}` (`get_wave_statistics`), `water_surface_3d.{h,cpp}` (properties, capture, sun),
`register_types.cpp` (the three global shader parameters), `doc_classes/WaterSurface3D.xml`. The new compute shader is in
the water group's bake requirement (`GROUP_BAKE_REQUIRES_WATER`), so no new bit was taken and `shader_baker_export_plugin.cpp`
is unchanged. `GODOT_WATER_SHADER=<file>` replaces the surface shader at run time (a developer aid, so a look can be
tuned without relinking).

### 2.84 Beach sand that the sea wets: `SandMaterial3D` and the swash map `PHASE 1 DONE 2026-12-07 (native Forward+)` *(board task 129, follows 2.83)*

The user, of the racing game's beach: "look up how to make the sand even more realistic and AAA". The research report
ranks six things (the first, wet sand driven by wave run-up, is by far the largest in looks per millisecond); this is
that item and the three behind it, as an engine offer rather than a game-side shader: a material, and the shore data the
sea already has. The game's own terrain shader is not replaced; a copy of it read the same data for the look hand-off
(it already had a sine "tide", ripples, footprints and sparkle, which is why its beach looked good in a still).

**The data (2.83).** `water_shore_swash`, `water_shore_rect` and `water_sea_level` are global shader parameters, added when
the module starts (so a shader that declares them compiles whether or not a `WaterSurface3D` is running; `get_*` on a
global parameter is editor only, so the node never queries them) and written every frame by the node that has shore data on
(`shore_publish`). The swash map's R channel is the highest water that has been over each 1 to 2 m texel lately, relative
to the sea's rest level, falling at `swash_dry_rate` (0.004 m/s) once the sea has gone; G is the water's height now; B is
1 where the swash has just left. It needs no ground height: sand is wet where its own height is below the highest recent
water, and the sand's own fragment position says so at full resolution. The map survives a window move (the previous
copy is read at the shifted position).

**The material.** `SandMaterial3D` is a `ShaderMaterial` subclass that owns its shader (not saved with the scene, so a
better shader reaches old scenes), so its parameters are the shader's. `get_shader_source()` returns the code for a
material of your own. In `light()` because of the glints, so it has its own diffuse, GGX and Fresnel.

1. *Wet and dry.* `wet = 1 - smoothstep(-edge_softness, 0, y - peak)` with `y` the fragment's height over the sea and
   `peak` the swash's R plus a little noise, so the edge is the sea's and not a clean line. Porosity darkening after
   Lagarde and Jensen et al.: `albedo^(1 + 1.1 d) * (1 - 0.18 d)` (a power, not a multiply, so the saturation rises as the
   light is lost), roughness 0.95 to 0.5. A thin film on sand the water has just left (a band 12 cm of height above the
   water now, thinning upwards) takes roughness to 0.1 and flattens the ripples under it, so it catches sun and sky.
2. *Ripples and grain.* Crests across the wind, phase warped by fbm and broken along their length by another, a sharpened
   crest, from the world position (no tiling, works on any mesh), differentiated by two taps for the normal; fading out
   with the wetness, the slope (steeper than about 25 degrees has none) and the distance. Grain: a high frequency
   normal and albedo noise, fading at 15 to 30 m.
3. *Foam residue.* A band 3.5 to 10 cm of height below the peak where the water now is lower than it was, times a two
   scale threshold noise, mixed to a white.
4. *Glints.* Hash per 4 mm cell, 18% of cells have a grain whose normal is tilted at random; it shines where the half
   vector falls inside `pow(dot(n, h), 900)`; the weight fades to zero with the dry-sand mask and the distance. This is
   the cheap form (random normals per cell, not the stochastic microfacet BRDF of Deliot and Belcour, which needs a
   per-light table); it is stable because the cells are fixed in the world.

**Not built, written down.** Footprints and vehicle tracks (a scrolling displacement buffer the same shape as the swash
map, written by whatever walks or drives, the sand reading it for a normal and a darker, wetter print; the swash map's
texture layout and the `water_shore_rect` convention are meant to be copied for it) and shell, pebble and weed scatter
(GPU placement from the wrack line `peak - y` band, indirect draws). Neither needs anything the maps do not already
give. Parallax occlusion on the ripples: left out, they are 5 mm high.

**What the numbers say.** the sand shader, at 1920x1080 with sand filling the picture (best of three runs by the 10th
percentile of 600 frames, GPU ms, clocks low so an upper bound): a `StandardMaterial3D` beach 0.18 ms, the sand shader
0.24 to 0.25 ms (so it costs about 0.06 ms more with the water switched off: the ripples, the grain and the glints), and
with the sea running (the swash lookup, the film, the lace) the sand shader is about 0.18 to 0.21 ms over the
`StandardMaterial3D` beach (0.53 against 0.32 ms on one view, 0.75 against 0.57 on the other), mostly the second
lighting term it adds to a sea that is also drawn. The swash map itself is the shore simulation of 2.83 (0.06 ms a
frame at 1024x1024) and costs nothing extra for the sand.

**Files.** `modules/water/sand_material_3d.{h,cpp}`, `sand_shaders.{h,cpp}`, `doc_classes/SandMaterial3D.xml`,
`register_types.cpp`. `GODOT_SAND_SHADER=<file>` replaces the shader at run time (a developer aid).

### 2.85 Buoyancy, ships and swimming on the water module `PHASE 1 DONE 2026-12-07 (native; Box3D, Jolt and GodotPhysics3D)` *(AAA list follow-up to 2.79, board task 128, tag `aaa`)*

2.79 gave the sea a height query and nothing that uses it: a boat in the racing game would have to do its own sums. This
is the general answer, not one game's: a node that floats a `RigidBody3D`, a propeller and rudder, a swimmer, and what
the camera sees under the surface. Every force goes through the generic physics API (`apply_central_force`,
`apply_torque`, the body's own mass, inertia and centre of mass), so the same scene behaves the same on all three
engines; the engines' own buoyancy is not used (Jolt has one in its C++ API, the server interface does not expose it,
and Box3D and GodotPhysics3D have none).

**Where it lives.** `modules/water/`, next to `WaterSurface3D`. The physics nodes sit behind `PHYSICS_3D_DISABLED`; the
swimmer and the underwater pass do not need physics. Nothing under `servers/rendering/` changed but one project setting,
so no shader toolchain file changed and the bake key (`webgpu_tests/bake_key`) is untouched; no ShaderRD bit was needed
(the underwater pass is a spatial shader of the module, not a renderer variant, so `1<<17` stays free).

**The API.**

- `Buoyancy3D` (Node3D, child of a `RigidBody3D`). `mode` is `MODE_HULL` or `MODE_VOLUME`; `body_path`, `water_path` (empty
  is the first `WaterSurface3D` in the scene; a path that names nothing is the flat plane), `fallback_water_level`,
  `fluid_density` (1025), `gravity` (0 is the project's), `buoyancy_scale`, `water_velocity` (a current), `keep_awake`,
  `enabled`. Hull: `hull_mesh`, `viscous_drag`, `pressure_drag_linear/quadratic`, `suction_drag_linear/quadratic`,
  `pressure_falloff`, `suction_falloff`, `reference_speed`, `reference_length`, `slam_strength`, `slam_time`. Volume:
  `volume_size`, `volume_resolution`, `sample_points`, `sample_volume`, `sample_height`, `linear_drag`, `quadratic_drag`.
  Queries: `is_supported()`, `get_water_height_at()`, `is_in_water()`, `get_submerged_volume()`,
  `get_submerged_fraction()`, `get_total_volume()`, `get_buoyancy_force()`, `get_drag_force()`,
  `get_hull_triangle_count()`, `get_update_time_usec()`, `get_average_update_time_usec()`, `rebuild()`.
- `ShipPropulsion3D` (Node3D at the propeller, child of the same body). `throttle`, `rudder` (-1..1; positive turns to
  starboard), `max_thrust`, `reverse_ratio`, `free_speed`, `engine_response`, `propeller_diameter`, `rudder_offset`,
  `rudder_area`, `rudder_max_angle`, `rudder_rate`, `rudder_aspect`, `rudder_stall_angle`, `prop_wash`; queries
  `get_speed()`, `get_forward_speed()`, `get_yaw_rate()`, `get_thrust()`, `get_engine_state()`, `get_rudder_angle()`,
  `get_propeller_submersion()`.
- `Swimmer3D` (Node3D at a character's feet). `get_state()` (`STATE_DRY/WADING/SWIMMING/SUBMERGED`), `is_in_water()`,
  `is_head_underwater()`, `get_surface_height()`, `get_surface_normal()`, `get_submerged_depth()`,
  `get_submersion_ratio()`, `get_eye_depth()`, `get_wade_speed_scale()`, `compute_swim_velocity(velocity, wish, delta)`,
  signal `state_changed`. The class reference has a full `CharacterBody3D` movement example.
- `WaterSurface3D` gained `underwater_effect`, `underwater_visibility`, `caustics_strength/scale/speed/light_direction`,
  `WaterSurface3D.is_underwater_effect_supported()` (static), `is_underwater_effect_active()`, `is_camera_underwater()`,
  `get_camera_depth()` and the signal `camera_submerged_changed`; project setting `rendering/water/underwater_effect`.

**The hull model** (Kerner's boat model for Just Cause 3, in `Buoyancy3D::_tick_hull`). The simulation hull is any closed
low polygon mesh; it is welded, and its winding is judged from the signed volume it encloses (Godot's clockwise front
faces arrive inside out for a cross product, so a plain `BoxMesh` works either way round). Each tick the vertices are
moved to world space, the water height is asked once per welded vertex, and every triangle is cut at the waterline (the
depth is linear over a triangle, so an edge crossing it is cut where it is zero). On every wet piece:

- **Hydrostatic pressure**: `F = -n * rho * g * mean_depth * area`, applied at the pressure centre of the piece, each
  corner weighted by `(S + d) / 4S` with `S` the sum of the three depths (exact for a linear depth, where the centroid
  is not). That is buoyancy, and a heeled hull's righting moment comes with it. For a closed hull in still water the
  force is exactly `rho g V`.
- **Skin friction**: `-0.5 rho Cf A |v_t| v_t` along the face, `Cf` the ITTC 1957 line at the Reynolds number of the
  hull's length.
- **Pressure and suction drag**: faces moving into the water take `q_ref (c1 s + c2 s^2) A cos^f` against their normal,
  faces moving away from it the suction on the other side, `s` the speed over `reference_speed`, `q_ref` the dynamic
  pressure at that speed. The coefficients are therefore dimensionless.
- **Slamming**: a face that went from dry to wet this tick, moving into the water, loses `slam_strength` times its share
  of the body's momentum along its normal, scaled by how fast it went under (`slam_time`); bounded by the momentum the body
  has, so it cannot reverse a motion.
- Before applying, drag is limited so it can take a body's linear and angular velocity to zero in one tick but never
  past it (an explicit step with a stiff drag would otherwise ring); the engine's inverse inertia tensor does the
  angular half.

Volume mode puts the body's volume on a grid of cells (`volume_size`, `volume_resolution` or your own
`sample_points`), floats each with `clamp(0.5 + (h - y) / cell_height, 0, 1)` of its volume, the cell height being
the vertical extent of the cell whichever way it is turned, and damps each cell's motion by its submerged share. It
is exact for an upright box in flat water and costs about a tenth of a hull.

**The propeller and rudder** (`ShipPropulsion3D`). Thrust `T = Tmax (n^2 - n v / v_free)`, `n` the engine's setting after
its lag, `v` the speed along the shaft: an advance-ratio curve that falls to zero at `v_free * n`, times how much of the
propeller disc is under the water, reverse at `reverse_ratio`. The rudder is a flat foil at `rudder_offset`: lift
`2 pi AR / (AR + 2) * alpha` to the stall angle and a stalled fall after it, drag `0.02 + CL^2 / (pi AR 0.8)`, the
water that reaches it being the ship's own motion plus the propeller's wash from momentum theory
(`sqrt(T / 2 rho A_disc) * prop_wash`), so a boat turns with the engine running at a standstill and a drifting boat
with the engine off barely turns. The angle of attack wraps at half a turn because a flat plate is symmetric, so
reversing steers backwards without a special case.

**The underwater pass** (native Vulkan Forward+ only; `WaterSurface3D`). The surface is now drawn from both sides
(`cull_disabled`): from below it is a window onto what is above, squeezed into the cone where light can leave the water
(Snell, 1.33), a mirror of the water beyond it (total internal reflection), with a Schlick fresnel between. A screen
filling quad follows the camera while it is at or under the surface and draws two passes with `next_pass`: a multiply
pass that takes the absorption out of everything seen through the water and lights the sea floor with caustics, and an
add pass that puts back the light the water scatters (tinted by the depth of the camera). Both rebuild each pixel's ray
and the flat plane of the surface under the camera from uniforms, work out how much of the ray is under it (to the
depth buffer or to where it leaves the water), and leave pixels whose near plane point is in air alone, which is what
puts the waterline across the screen when the lens is half in. Caustics are a procedural ridged pattern projected along
`caustics_light_direction`, faded with depth and by the angle of the floor to the light (the normal comes from the
screen derivatives of the depth). Off, or where `is_underwater_effect_supported()` is false, the quad is hidden and the
water is simply culled from below as before; `is_camera_underwater()` and `camera_submerged_changed` still work for a
game's own fog and audio.

**The switches.** `Buoyancy3D.enabled`; `WaterSurface3D.underwater_effect`; `rendering/water/underwater_effect`;
`RenderingServer.water_set_enabled()` (the existing switch: off, no underwater pass); `WaterSurface3D.is_underwater_effect_supported()`.
The physics nodes have no renderer dependence and nothing to fall back from: with no `WaterSurface3D` they float on a
flat plane.

**Checks** (`webgpu_tests/buoyancy/run.sh [binary]`, headless, Box3D, Jolt and GodotPhysics3D, 28 checks each; the
dev build 15 minutes, the optimised editor 3):

| Check | Result (all three engines) |
| --- | --- |
| A box floats at `height * density / 1025` (200, 500, 800 kg/m3), hull and volume mode, water node and flat plane | worst error 0.04% of the height on Box3D (hull mode at 800 kg/m3), 0.02% on Jolt and GodotPhysics3D |
| A 6 m hull heeled 30 degrees on a flat sea | passes through upright, last 10 s within 0.26 deg (Box3D), 0.05 deg (Jolt, GodotPhysics3D) |
| The same hull level on a flat sea | pitch std 0.000 deg, heave std 0.0013 m (Box3D), 0.0005 m (others) |
| A 12 m hull on a choppy sea (12 triangles) | pitch std 3.9 deg (Box3D), 4.4 deg (others), roll std 7.9 / 8.6 deg, heave std 0.71 / 0.73 m |
| Full throttle, 4000 N, a 4.8 tonne box hull | 2.155 m/s steady, no change over 5 s, the same on all three engines |
| Rudder 0.6 to starboard, then to port | yaw rate -11.4 and +11.3 deg/s (Box3D), -11.4 and +11.2 (others); straight with no rudder |
| A swimmer from 4 m down | floats with the waterline at `float_height` (feet at -1.350 m), swims at 2.975 m/s, dives to its head under, surfaces again to -1.357 m |
| `Swimmer3D` state by depth, submersion ratio, the surface height and normal against the water node | exact |

**Each check can fail** (`MUTATE=1 run.sh`, a property break per check; and three breaks of the code, below). The
swimmer check caught a real defect during the work: the first `compute_swim_velocity()` pulled the velocity toward the
wish with `move_toward` before adding the buoyancy, so with no input the pull to zero beat the buoyancy and the
character never surfaced (it rose 0.5 m in 12 s); four checks failed, the fix moved the buoyancy to the no-input branch.
Three breaks of the code, each rebuilt and run on Box3D (`webgpu_tests/buoyancy/run.sh` runs the property versions):
taking out the hull winding flip fails the six hull Archimedes checks (the body sinks 114 to 139 m, the pressure points
inwards); reversing the sign of the rudder's lift fails `rudder_starboard_turns_right` and `rudder_port_turns_left`
(+12.4 and -12.8 deg/s: it turns the wrong way); reversing the surface spring of the swimmer fails the three checks
that need it to float (feet at -1.649 m, not -1.350 m).

**Follow-up: the boats floated beside the drawn waves (2026-12-07, board task 128, look `buoyancy-float-look-2`).** The
user's note on the first videos: the objects "look almost like they float on invisible waves above/below the water".
They did. The shader read the FFT's displacement texture at `p / tile`, but texel `i` holds the sea at `i / N` of a tile
while a lookup at `i / N` lands halfway between texels `i - 1` and `i`, so every cascade was drawn **half a texel late**:
0.78 m in x and z on the 400 m tile (the 100 m tile 0.2 m, the rest less). OceanSpectrum, and so every body, had the
sea where the maths puts it. On a 1 m sea that is 0.1 to 0.2 m of height, in both signs, a body riding a different wave
from the one beside it. Measured with `webgpu_tests/buoyancy/surface_match.gd` (an orthographic camera looking along +x
at a 12 cm slab, so the picture is the drawn profile across one x; `get_height_at()` along the same line; 16 slabs at four
wave times, choppy sea, wave_height 0.9): the difference was **0.126 m rms overall, 0.22 m at worst** (0.127 with
choppiness 0, so the sideways push of the crests was not it), and shifting the query by (-0.5..-1) m in x and z cut it
to 0.04, which is what pointed at the half texel. Fixed in `water_shaders.cpp` (`cascade_offset()` adds
`0.5 * inv_resolution`, which moves the displacement and the normal and foam lookups together): **0.045 m rms
overall, 0.067 at worst** with the two long cascades the query sums, 0.029 with all four (that missing 0.035 is the
25 m and 6 m tiles: ripples a boat does not feel, and the reason `QUERY_CASCADES` stays 2). **Re-measured 2026-12-07 with all
four summed** (each short cascade given its own 2000-mode budget, since in one shared pool its ripples never outweigh a long
wave and none was ever picked): 0.045 m rms overall both ways, worst case 0.067 against 0.065. So the residual is not the
short cascades, and summing them buys nothing; the experiment was not kept. Ruled out by measurement:
the time base (a physics tick sees `wave_time` 0 to one frame old, 25 ms at 30 fps, under 3 cm on a 1 m sea; not
changed), the mode subset (4 cascades instead of 2 moves 0.126 to 0.119 before the fix), choppiness, the sample
grid (1.5 m spacing is far below the waves that matter). The check `surface_match.gd` is in `run.sh` (once, on the
first engine; needs Vulkan and xvfb-run or a display) with limit 0.08 m, and `MUTATE=1` runs it with the query moved by the
old 0.78 m, which must fail. The demo gained `boat_low` and `debris_low` (camera just above the waves, so the waterline of
the hull is in view) and `MARKERS=1` (yellow beads at `get_height_at()` round the boat and beside each piece of debris).

The same videos had a second fault of the demo's own: the boat, the crates and the barrels were on render layer 1, which
`shore_capture_mask` captures by default, so each of them was a shoal in the ground map. The sea was flattened round
every one (the waves are damped to 15% in water that shallow, for the CPU query too) and a shore wave was raised beside
it, which from a low camera showed as a pale 30 m slab on the horizon: floating things on a patch of water of their own.
The demo now puts its floating visuals on layer 2 and the sea's `shore_capture_mask` is 1; `Buoyancy3D`'s class
description says the same to users (the capture mask documentation already did). Nothing in the engine did that
automatically and nothing does now: a node that moves layers of its parent's meshes behind the user's back would be worse.

**CPU cost.** One tick of one `Buoyancy3D` on a choppy sea (`perf.gd`, an optimised editor build, `speed_trace`, not `dev_build`;
a dev build is 50 to 100 times slower on the water query, trap 2.85-g): a `get_height_at()` is **about 20 us**, and a tick
is that times the points it asks about, plus 0.15 ms once a frame for the water node to move its 4000 modes to the new
time (charged to whichever node asks first). The hull asks once per welded vertex up to 8, and on a grid beyond that
(`height_sample_spacing` 1.5 m, at most `max_height_samples` 36 points, widened for a big hull, then interpolated):
a 12 m hull of 12 triangles **0.17 ms**, a 2 m sphere hull of 24 to 768 triangles **0.19 to 0.23 ms** (the grid is 9
points whatever the triangle count), a 40 m hull of 672 triangles **0.65 ms** (7.3 ms when every one of its 340 vertices
is asked, `height_sample_spacing` 0). Volume mode: 8 to 512 cells **0.08 to 0.17 ms** (the same grid; 0.17 to 10.7 ms
without it). The arithmetic of the clipping and the forces is the small part: a 672 triangle hull with a flat sea (no
queries) is a few tens of microseconds. So a hero ship under a millisecond, a dozen pieces of debris about 1 ms between
them; the cost of the waves is the query, and `get_heights_at()` would not change that. The water node's CPU
query itself got a quarter cheaper with this work: the fixed point iterations that undo the sideways push of the crests
no longer sum the height, which they never use (`OceanSpectrum::_evaluate()`, results identical).

**Evidence.** Hand-off videos (board): a boat on choppy waves, the same boat in a turn, debris dropped into the sea, and the
camera diving through the surface to the sea floor and up to the waterline; `webgpu_tests/buoyancy/demo.sh` renders
them on a hidden Xvfb with the engine's own movie writer, and `FRAMES=n demo.sh` writes stills.

**Not done in phase 1, and why.**

- **The wave's own velocity.** The water is still, apart from `water_velocity`; the orbital velocity of the waves and
  breaking-wave impulses are not in the drag, so a boat in a storm is pushed by the surface's slope but not carried by it.
- **Wakes, spray and bow waves** from a hull: the cascades are read-only to the scene (see 2.79).
- **Water inside a hull, flooding, compartments.** A hull is a closed shell with no inside.
- **Submerged-only buoyancy for concave hulls above the surface**: a hull that curls over and dips a second part of
  itself under a crest is cut correctly triangle by triangle, but a trapped air pocket is not modelled.
- **The query cost** is the whole cost (about 20 us a point). A hull asks on a grid, not at every vertex, so very
  short waves are averaged out of the forces; a batched, SIMD or GPU-readback query would cut it further.
- **The underwater pass follows one camera**, the active camera of the node's viewport, and uses the flat plane of the
  water under it, lifted by `0.04 + 0.04 * wave_height` metres so a lens at the waterline favours the water. Waves
  taller than a few metres smear the waterline a little. No god rays, no underwater particulate, no depth-dependent
  fog colour from the environment, and nothing seen from above the surface gets caustics.
- **The wiki** has no page for the water module yet (`WaterSurface3D`, 2.79, either).

**Files.** `modules/water/buoyancy_3d.{h,cpp}`, `ship_propulsion_3d.{h,cpp}`, `swimmer_3d.{h,cpp}`,
`buoyancy_common.{h,cpp}` (finding the water, the centre of mass for any engine), `water_surface_3d.{h,cpp}`,
`water_shaders.{h,cpp}` (the double sided surface and the underwater passes), `register_types.cpp`, `config.py`;
`servers/rendering/rendering_server.cpp` (`rendering/water/underwater_effect`); docs in `modules/water/doc_classes/`
(`Buoyancy3D`, `ShipPropulsion3D`, `Swimmer3D` and the new members of `WaterSurface3D`) and `ProjectSettings.xml`; tests
and demo in `webgpu_tests/buoyancy/`.

### 2.86 Async compute: independent compute passes on their own queue on native Vulkan `BUILT 2026-12-07; gain 2 to 5 percent of GPU time on the one test setup, off by default` *(AAA list item 10, board task 118)*

Native Linux, Vulkan, Forward+, RTX 4080 SUPER (driver 620.73.04). Nothing here reaches the web: `drivers/webgpu`, Metal and
D3D12 keep the base class defaults and `RenderingDevice` answers "not supported" (the web template builds, see Checks).

**The gap, confirmed in the 4.8 tree (2026-12-07).**
- `RenderingDeviceDriverVulkan::_add_queue_create_info()` made **one queue per family** and `command_queue_create()` handed out
  "virtual queues" on top of it. The RTX 4080 SUPER offers family 0 (graphics, compute, transfer; 16 queues), family 1
  (transfer only; 2) and family 2 (**compute and transfer, no graphics; 8 queues**).
- `RenderingDevice` made three queues: `main_queue` (every frame's one command buffer), `transfer_queue` (staging uploads
  only) and `present_queue`. No compute work ever left the main queue.
- `RenderingDeviceGraph` already builds a dependency DAG of every recorded command (draw lists, compute lists, copies) from
  the resource trackers, sorts it into levels and records each level into **one** command buffer behind one barrier. The
  information that says "this SSAO list only needs the depth prepass, not the shadow maps" was there; it never reached a
  second queue. The only multi-command-buffer path was the Adreno `split_cmd_buffer` workaround, chained on one queue.
- Consequence: AO, SSIL, volumetric fog, SDFGI updates and the ray traced passes sat in the same queue as the shadow passes.

**Upstream.** Research through Antigravity (`agy`, Neon high; not checked by me against the repositories): no merged or open
pull request adds a compute queue to `RenderingDevice`. The nearest merged work is the driver split (godotengine/godot#83452,
4.3), the command graph (#84976, 4.3) and the dedicated transfer queue with `TransferWorker` (#90400, 4.4), with the
transfer-worker race fix #115865. The wanted feature is discussed in godot-proposals discussion #7163 (multithreading in the
Vulkan `RenderingDevice`, which names a separate async compute queue), #11567 (explicit semaphores) and #10481 (non-blocking
`sync()`), all open. So this is ours alone.

**Design, as built.**
1. *Which queue.* `RDD::async_compute_is_supported()`, `async_compute_queue_family_get()`, `timeline_semaphore_create()` and
   `command_queue_execute_timeline()`, all with base defaults that say "no". The Vulkan driver, with the project setting
   `rendering/rendering_device/async_compute/enabled` on (restart: it decides the queue and the sharing mode), picks a
   **compute family without graphics** (family 2 here). **A second queue in the graphics family is not offered**: it was built
   first (it needs no ownership handling at all) and measured 6 percent *slower* than not splitting, with a hazard report
   nobody explained (below). Also unsupported with OpenXR hooks and without timeline semaphores.
2. *Ownership.* Every buffer and texture the device makes is `VK_SHARING_MODE_CONCURRENT` over the main, transfer and compute
   families (which also makes the existing transfer-queue uploads valid). No queue family ownership transfers are recorded.
   Swap chain images stay exclusive. Local devices (`create_local_device`) share the setting, so their resources are
   concurrent too, and nothing else of this reaches them.
3. *Which commands.* The renderer wraps independent passes in `RD::AsyncComputeScope`; every compute list opened inside it is
   tagged async. Tagged today: ASSAO's depth downsample, ASSAO, GTAO, SSIL, the ray traced AO, GI, shadows and reflections,
   `GI::process_gi()` (VoxelGI and SDFGI lighting), the SDFGI probe update, store and dynamic light update, and
   `_update_volumetric_fog()`. Draw lists, copies, clears, acceleration structure builds and everything else stay on the
   main queue. With the feature off or unsupported the tag is ignored: one code path.
4. *Scheduling.* `RenderingDeviceGraph::_record_async_segments()` runs after the DAG is levelled and sorted. It splits the
   frame into **segments**, one command buffer each, in an order where every segment's cross-queue predecessors come
   earlier. Each round picks the async command that needs the **least main queue work still to run** (not the earliest: a
   late consumer like volumetric fog, whose ancestors include the shadow passes, must not hold an early one like SSAO behind
   them), emits exactly the main queue commands it needs, then every async command that is ready, then every main queue
   command that needs no async result and is not needed by a later async command (the shadow passes: this is where the
   overlap comes from). Segment 0 is always main (it carries the transfer-worker and swap chain acquire waits), the last is
   always main (it joins the last async segment, signals the frame fence and presents). A frame with no async command is
   recorded as one command buffer exactly as before.
5. *Synchronisation.* **One timeline semaphore per queue** (`main_timeline`, `async_compute_timeline`), each signaled only
   by its own queue's submissions, with a counter of its own. A submission waits for the other queue's value of the one
   segment it needs, which covers every earlier segment on that queue. The compute queue's last submission carries a fence of
   its own (`Frame::async_fence`) that `_stall_for_frame()` waits too: the main fence already covers it through the join,
   but only the validation layer could not see that.
6. *Barriers.* The graph attaches a layout transition or buffer barrier to the **first** command that needs it and a second
   reader with the same usage gets none, which is safe in one command buffer. Across two queues a command that uses a
   resource whose last state change was made on the other queue therefore gets an extra DAG edge from that command
   (`ResourceTracker::state_command_index`). On top of that, each segment that waits on the other queue opens with a full
   `ALL_COMMANDS` memory barrier, the first segment opens and the last closes with one (so the frame before and after, split
   or not, is ordered against the split one), and the driver strips graphics stages and accesses from the barriers of a
   command buffer whose family cannot draw (they only describe work on the other queue, which the semaphore orders).
7. *Timestamps.* `RENDER_TIMESTAMP` commands are DAG nodes that every earlier and later command hangs off. Async commands
   are left out of that, so the timestamps time the main queue's wall clock, which is what `viewport_get_measured_render_time_gpu`
   is for, and a timestamp never waits for the compute queue. With the feature off nothing changes.
8. *The swap chain pass.* A draw list that asks for a command buffer of its own (`split_swapchain_into_its_own_cmd_buffer`)
   is recorded into the last segment instead. The old split put the part before it in a command buffer that was never
   submitted in a split frame (the `UNDEFINED` swap chain image of the first run, then a lost device).
9. *API.* `RenderingServer.is_async_compute_supported()`, `set_async_compute_enabled(bool)`, `is_async_compute_enabled()`,
   `get_async_compute_statistics()`, project setting `rendering/rendering_device/async_compute/enabled` (default **off**).
   `set_async_compute_enabled(true)` does nothing (and warns once) when the device or the startup setting does not allow it;
   turning it off is always safe and lands on the next frame, which is how the A/B runs flip it in one process.

**Checks** (the scene is `scratchpad/ac_proj`: a 1080p `SubViewport` so the window's present cost is out of the frame, 12000
multimesh instances, a 4 split 8192 sun, 10 shadowed omni lights, SSAO + SSIL at ultra, volumetric fog 128 cubed, SDFGI six
cascades at 96 rays; editor `dev_build=yes dev_mode=yes`).
- *Correctness.* Frames rendered with async on and off, 240 frames after warm-up, fixed camera, four shots (off, on, off, on),
  compared pixel by pixel: **identical**, mean difference 0.0001 and largest 1 of 255 in every pairing (off against off is the
  same figure, so that is the noise floor).
- *Validation.* The Ubuntu package (1.3.275) reports hazards on the cross-queue frames that the 1.4 layer does not, and as far
  as I could tell it does not model timeline semaphores (not confirmed against its source); use the LunarG SDK's layer (1.4.363.1, extract
  `x86_64/lib/libVkLayer_khronos_validation.so` and its JSON, point `VK_LAYER_PATH` at a folder with a JSON whose
  `library_path` is absolute) with `--gpu-validation` and `VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT`.
  SSAO, SSIL, fog, SDFGI and all four together: **no message** (core and synchronisation), through three off/on toggles.
- *A check that can fail.* `GODOT_ASYNC_COMPUTE_DEBUG_SKIP_WAITS=1` (dev builds) drops every cross-queue wait: the validation
  layer reports four kinds of hazard, ten of each before its duplicate limit (WRITE-RACING-WRITE,
  WRITE-RACING-READ, WRITE-AFTER-WRITE, READ-RACING-WRITE), and the screenshot
  comparison goes from 0.0001 to mean 3.7 with 15.7 percent of pixels more than 8 off (6.9 percent more than 16).
  `GODOT_ASYNC_COMPUTE_DEBUG_SKIP_STATE_EDGES=1` (drops the edge rule of point 6) makes the layer report a WRITE-AFTER-WRITE.
- *Other drivers.* The base class defaults are all there is. The no-threads `dlink` web release template builds and links
  from this tree with Emscripten 6.0.12. Metal and Direct3D 12 were not built (no toolchain here); they inherit the defaults.

**Measured** (`viewport_get_measured_render_time_gpu`, interleaved off/on blocks in one process, the machine and its GPU
shared with other workers, load average about 40, so the numbers have noise; compare the blocks, not the runs).

| scene | off p10 | on p10 | off p50 | on p50 |
| --- | --- | --- | --- | --- |
| 1080p, 12000 instances, all four effects, SDFGI at its heaviest (8 blocks of 60 frames) | 8.31 ms | 8.08 ms (-2.8%) | 8.75 ms | 8.29 ms (-5.3%) |
| 1080p scene at 1440p / 2160p, SDFGI at its default (4 blocks of 50) | 7.55 / 9.46 | 7.43 / 9.17 (-1.6% / -3.1%) | 7.58 / 9.62 | 7.47 / 9.23 |
| 45000 instances (GPU bound on geometry: 20 ms) | 22.27 ms | 22.11 ms (-0.7%) | 22.42 | 22.66 |

Every "on" block of the first row beat every "off" block at p10. Why it is small: the passes are cheap next to the shadows on
this GPU (each alone adds 0.15 ms SSAO, 0.3 ms SSIL, 0.4 ms fog, 0.65 ms SDFGI to a 20 ms frame), so there is little to hide,
and the overlap that does happen stretches (`GODOT_ASYNC_COMPUTE_PROFILE=1` prints each command buffer's start and end: the
compute queue's first job, the SDFGI probe work, takes 1.9 ms beside a 2.5 ms depth pre-pass that fills the GPU, and the SSAO and
SSIL jobs of about 0.25 ms each run beside 3.7 ms of shadow passes). A second queue
in the graphics family: 8.29 ms off, 8.78 ms on (+6%). Asking for a higher priority for the compute queue changed nothing.

**Measured in a real game, 2026-12-07,** by the racing game (`ar-wing-racing-26`, engine d8d55769a3, RTX 4080 SUPER at full clock, 3D at 1920 x 1080 shown in a quarter-size window under Xvfb so the copy to Xvfb does not idle the card (§3 trap 126), the mean of `viewport_get_measured_render_time_gpu` over about 10 s of every frame, DLSS Quality, six craft racing; Goldie Coaster / Granite Belt; repeats agree within about 0.05 ms): off 4.93 / 4.35 ms, on 4.69 / 4.23 ms, the same both times it
was measured. It saves 0.24 ms (5%) on Goldie Coaster and 0.1 ms (3%) on Granite Belt, in line with the 2 to 5 percent above.

**Limits.** Native Vulkan Forward+ only; needs a compute-only family (NVIDIA and AMD have one, mobile GPUs mostly not: then it
is off); off by default and needs the setting at startup (the sharing mode is fixed when resources are created); a frame's
async work is joined before the frame ends, so nothing overlaps the next frame (that would also have to carry resources over
frames); SSR and contact shadows are not tagged; tested on one GPU, not on AMD or Intel; Mobile and Compatibility ignore it.

**Trap 2.86-a: a timeline semaphore must be signaled with rising values in the order the signals run.** One timeline for both
queues (values 1, 2, 3 ... in submission order) lets the main queue signal 3 before the compute queue has signaled 2; the
spec forbids it, nothing validates it, and NVIDIA answers with `VK_ERROR_DEVICE_LOST` a frame later, only when the passes
overlap enough (SSAO alone ran, SSIL did not). One timeline per queue. The bisect that found it: `GODOT_ASYNC_COMPUTE_DEBUG_MAX_ASYNC=n`
(only the first n tagged lists go async, with `..._ONLY=1` just the nth).

**Trap 2.86-b: the swap chain split and the validation layer.** `split_swapchain_into_its_own_cmd_buffer` ends the current
command buffer inside `_run_render_commands()` and carries on in the next from the old pool; recording a segment through it
loses everything before the split. The first symptom was one core validation error about an `UNDEFINED` image, then a lost
device; recording the same commands as two plain command buffers on one queue reproduced it, which is how it was found.

**Trap 2.86-c: sibling readers across queues.** A buffer a copy wrote, read first by a compute list on the compute queue and
then by a draw on the main queue: the barrier the graph recorded for the first reader sits in the compute command buffer
and names only its stages. The edge rule plus the barrier at the start of every waiting segment is what covers the second.

**Debugging hooks (dev builds only).** `GODOT_ASYNC_COMPUTE_LOG=1` (what each frame was split into and every submission),
`..._PROFILE=1` (per command buffer GPU timeline), `..._DEBUG_SAME_QUEUE=1` (the compute segments submitted on the main
queue: tells a fault of the split from one of the queue), `..._DEBUG_MAX_ASYNC=n` and `..._DEBUG_ONLY=1`, `..._DEBUG_SKIP_WAITS=1`,
`..._DEBUG_SKIP_STATE_EDGES=1`.

**Files.** `servers/rendering/rendering_device_graph.{h,cpp}` (tags, edge rule, `_record_async_segments()`),
`rendering_device.{h,cpp}` (queue, timelines, `AsyncComputeScope`, submission, statistics), `rendering_device_driver.h`
(defaults), `drivers/vulkan/rendering_device_driver_vulkan.{h,cpp}` (family choice, concurrent sharing, timeline submit,
barrier stripping), `rendering_server.{h,cpp}`, `core/config/project_settings.cpp`, `render_forward_clustered.cpp` and
`renderer_scene_render_rd.cpp` (the scopes), docs in `RenderingServer.xml` and `ProjectSettings.xml`.

### 2.87 FSR 3 upscaling on native Vulkan Forward+; XeSS and frame generation ruled out for now `BUILT 2026-12-07` *(AAA list item 11, board task 119, tag `aaa`)*

Native Linux, Vulkan, Forward+, RTX 4080 SUPER. The web build must keep compiling and does: the effect and its shaders are
compiled into every build, but `RenderingServer.is_fsr3_supported()` is false without 32 bit image atomics (WebGPU has none), the
shaders sit in one bake group that needs them, and nothing creates the effect until a viewport asks for FSR 3.

**The gap, confirmed in the 4.8 tree (2026-12-07).** The tree has FSR 1 and FSR 2.2.1 (`thirdparty/amd-fsr2`, 2023) and the
DLSS integration of §2.70, and nothing of FSR 3 or XeSS. Upstream: godotengine/godot#111631 ("Add FSR3 Upscaler support",
HydrogenC, open, 30k lines, conflicting with master) builds on #111512 (the FidelityFX SDK refactor, closed): it vendors SDK
1.1.4 and writes a RenderingDevice backend for the SDK's `FfxInterface`. Its backend (`ffx_common.cpp`) and pass tables
(`fsr3_upscaler.cpp`) are what this follows, because they are the same SDK version and the same idea; the refactor of FSR 1 and
FSR 2 that comes with it is left out, so FSR 2 keeps working as it did.

**Licences, and what ships (decision).**
- **FSR 3** is the FidelityFX SDK, MIT (`LICENSE.txt`, copied into `thirdparty/amd-fsr3`). It is vendored, version 1.1.4
  (`sdk/src/components/fsr3upscaler`, the Vulkan GLSL passes, the `gpu` headers, the `host` headers, the shared message and
  object helpers), listed in `thirdparty/README.md` with its patches. Nothing needs an installer and release builds contain it.
- **XeSS** is not built. Intel's licence (Intel Simplified Software License, October 2022, `LICENSE.txt` of SDK 3.0.2) lets you
  redistribute the binaries unmodified with the notice, so the DLSS-style `xess=yes` fetch-only arrangement would have been
  enough. The blocker is technical: every release of `github.com/intel/xess` (1.0 to 3.0.2, twelve of them) ships `libxess.dll`,
  `libxess_dx11.dll`, `libxess_fg.dll`, `libxell.dll` and import libraries, and nothing for Linux; the word "Linux" does not occur in
  the SDK's README, guides, headers or release notes (the Vulkan sample's only mention is the third-party example framework it
  borrows). The Vulkan entry points (`xess_vk.h`) exist, but they are in a Windows DLL, so there is nothing to link on this
  platform and nothing to test against the 4080 SUPER. A `SCALING_3D_MODE_XESS` with no runtime behind it would be a switch
  that does nothing, so there is none. When Intel ships a Linux library it slots in beside FSR 3 the way DLSS does (a
  driver-side module, `xess=yes`, an installer script, never committed).
- **FSR 3 frame generation** is not built; see "Not done".

**API (mirrors DLSS's, §2.70).**
- `Viewport.SCALING_3D_MODE_FSR3` (= `RenderingServer.VIEWPORT_SCALING_3D_MODE_FSR3`, value 7; `rendering/scaling_3d/mode`'s list
  shows "FSR 3.1 (Slow):7" in every build).
- `Viewport.fsr3_quality` / `RenderingServer.viewport_set_fsr3_quality()` and `Viewport.FSR3Quality` (`FSR3_QUALITY_NATIVE_AA,
  _QUALITY, _BALANCED, _PERFORMANCE, _ULTRA_PERFORMANCE`; project setting `rendering/scaling_3d/fsr3_quality`). The level fixes the
  render scale (1, 1/1.5, 1/1.7, 1/2, 1/3: `ffxFsr3UpscalerGetUpscaleRatioFromQualityMode`), so `scaling_3d_scale` is ignored by
  FSR 3; dynamic 3D resolution still picks the scale when it is on (the context is made at the dynamic maximum).
  `fsr_sharpness` drives its RCAS pass, as for FSR 1 and 2. `Viewport.reset_temporal_history()` is the cut, as for DLSS.
- `RenderingServer.is_fsr3_supported()`: Forward+, a device with 32 bit image atomics (the native drivers; not WebGPU).
- A viewport that asks for FSR 3 where it is unsupported (XR views, Mobile, web) renders with FSR 2 at the quality's scale, one
  warning. If the SDK cannot set up its passes at run time the viewport takes FSR 2 from the next frame. 3D MSAA is switched off.

**How it is wired.**
- The SDK's host code (`ffx_fsr3upscaler.cpp`, unchanged but for three Linux lines) runs against `servers/rendering/renderer_rd/effects/fsr3/fsr3.cpp`,
  a backend for `FfxInterface`: textures, clears, copies, one `compute_list` per pass with a cached uniform set, a ring of 4 KB
  uniform buffers for the constants. The SDK's own headers are only visible to that file (they clash with FSR 2's), so
  `fsr3.h` is a plain interface with an opaque `FSR3Context`.
- The ten passes are `servers/rendering/renderer_rd/shaders/effects/fsr3/fsr3_*_pass.glsl`, one line each, including the SDK's
  Vulkan GLSL from `thirdparty/amd-fsr3/shaders` (flattened: Godot's GLSL builder resolves an include relative to the including
  file). The SDK finds a pass's bindings by shader reflection, which Godot has none of, so `fsr3.cpp` lists them by hand
  from the `FSR3UPSCALER_BIND_*` defines at the top of each pass. They must follow the SDK when it is updated.
- Options fixed to what Godot feeds it: HDR colour, reversed depth, motion vectors at render resolution from the unjittered
  cameras (not jitter cancelled), the SDK's reference Lanczos, fp32 (the 16 bit permutation is not built). The reactivity is
  read from the colour buffer's alpha, as FSR 2 does here (`FFX_FSR3UPSCALER_OPTION_GODOT_REACTIVE_MASK_FROM_ALPHA`, the same
  patch as FSR 2's 0007).
- `RenderForwardClustered` gets `SCALE_FSR3`, which follows DLSS's path: `MotionVectorsStore` fills the velocity buffer for every
  pixel from depth (FSR 2 derives invalid vectors itself, in its own shader; FSR 3's SDK shaders want them dense), then
  dynamic objects draw theirs. That store, and the FSR 3 effect, are made the first time they are needed. Colour is the
  pre-tonemap `RGBA16F` texture, where FSR 2 takes it, so everything after sees FSR 3's output as it saw FSR 2's.
- Jitter, mip bias (`log2(scale) - 1`, AMD's rule, as DLSS's), phase count (`8 * ratio^2`, the SDK's formula) and the cut
  (`consume_temporal_reset()`, `camera_cut`, a new context) are the DLSS ones.

**Results (2026-12-07; native Vulkan, RTX 4080 SUPER, driver 620.73; editor `dev_build=yes dev_mode=yes`, built with werror).** The
scratch scene is the one of §2.70 (`scratchpad/fsr3test`: textured ground, pickets, wires, buildings, cars, a spinning prop;
the camera path is a function of the frame index, so every mode renders the same frames). Metrics are against a render at 2x
the resolution, 1280x720, 30 frames. FSR 2 runs at the same ratios as FSR 3's levels (1.5, 1.7, 2, 3).
- *Static camera, PSNR (dB) and error flicker (frame to frame change of the error).* Bilinear 31.96, TAA 34.13. FSR 2 Quality
  33.13, Balanced 33.52, Performance 32.41, Ultra Performance 26.68, flicker 0.0008 to 0.0010. FSR 3 Native AA 34.46,
  Quality 32.56, Balanced 32.19, Performance 30.72, Ultra Performance 26.17, flicker 0.0006 to 0.0008. So FSR 3 is steadier
  and a little softer than FSR 2 here (about 0.5 dB under it on a still image, fp32 path, no tuning of the sharpness).
- *Camera at 60 m/s.* Bilinear 31.79, TAA 28.66. FSR 2 Quality 28.81, Balanced 27.86, Performance 26.96, Ultra Performance
  24.71. FSR 3 Native AA 32.08, Quality 29.06, Balanced 28.44, Performance 27.49, Ultra Performance 25.26; flicker 0.0196
  (Quality) against FSR 2's 0.0199. FSR 3 is ahead of FSR 2 at every level once the picture moves, by 0.25 to 0.6 dB.
- *Ghosting on a fast object.* A bright ball crossing the sky at 200 m/s (about 33 pixels a frame), static camera; the error
  against the reference in the band behind it, where stale history would show: bilinear 0.0060 (the floor), TAA 0.0161, FSR 2
  Quality 0.0221, FSR 3 Quality 0.0172, FSR 3 Performance 0.0203. FSR 3 Quality trails 22% less than FSR 2 Quality.
  In the racing game at 1100 km/h (1080p, post stack on; stills 6 to 12 s into the race, the craft's crops and their
  differences from TAA are in the hand-off) FSR 3 Quality is as clean as native TAA; FSR 2 Quality smears the roadside, the
  lamp posts and the palms in the 15 s video (side by side, 640x360 crops at 1:1) and leaves striping on the road. The AI
  craft differ between runs, so judge the smear, not the pixel difference.
- *The checks can fail.* With `GODOT_FSR3_TEST=nomotion` (motion vector scale zero) the moving-camera PSNR at Quality falls
  from 29.06 to 22.89 dB, `flipmotion` (reversed) to 27.02, and the ball's trail error goes from 0.0172 to 0.0187 and 0.0199;
  `nojitter` (a static camera, no jitter handed over) takes the static PSNR from 32.56 to 29.04. The validation layer
  (LunarG 1.4.363, core, `--gpu-validation`) reports **no message** over a run at Quality; with the SDK's `rw_luma_history`
  declared `rgba8` again it reports `Undefined-Value-StorageImage-FormatMismatch-ImageView` against the
  `R16G16B16A16_FLOAT` image (that is patch 0004's reason).
- *GPU time (1080p display, same path; `GODOT_UPSCALER_TIMING=1` puts two timestamps around the FSR 2 and FSR 3 passes).* The
  GPU's clock is bimodal here (the card is shared with other workers: the same pass reads 0.23 ms at the boost clock and 2.0
  ms at the idle one, run to run), so the figures are the p10 of the fastest of three or four 400 frame runs. Pass, ms:
  FSR 2 Quality 0.28, Performance 0.25; FSR 3 Native AA 0.45, Quality 0.31, Balanced 0.29, Performance 0.26, Ultra
  Performance 0.23. Whole frame of that scene (cheap, so mostly the upscalers and the post stack), ms: bilinear 0.29, TAA
  0.40, FSR 2 Quality 0.50 and Performance 0.47, FSR 3 Native AA 0.77, Quality 0.56, Balanced 0.53, Performance 0.50, Ultra
  Performance 0.43. FSR 3 costs about 10% more than FSR 2 at Quality in the pass; most of both is the display resolution
  work (the accumulation and RCAS), which is why the lower render scales save so little. fp32 only: the 16 bit permutation
  would be the first thing to try for speed.
- *Runtime.* A cycle of mode, quality, window size and scale changes every 20 frames (FSR 3 at Performance, Native AA, FSR 2,
  Ultra Performance, a 1000x600 window, back) runs with no error and no new leak (FSR 2 has the same 4 compute pipelines and
  4 shaders leaked at exit, before this work).
- *Builds.* The native editor builds with `dev_mode=yes` (werror, gcc). The web template (`platform=web target=template_release
  webgpu=yes threads=no`, Emscripten 6.0.12, clang) compiles and links with the new files in it, with no warning from them
  (the SDK's header's `-Wmissing-braces` and unknown MSVC pragmas are silenced around its include in `fsr3.cpp`).
  The shader bake key reference is unchanged: no file of `servers/rendering/shader_toolchain.py`'s list was touched.

**Not done.**
- **Frame generation.** FSR 3's frame generation is the SDK's frame interpolation and optical flow components (about two dozen
  passes, GPU buffers and a counter readback) plus a presenter. §2.70's presenter (two swap chain images, the real one a half
  frame late, `RD::screen_set_generated_frame()`) is vendor-neutral and would take FSR 3's interpolated image in place of NGX's,
  but the SDK's own version of that presenter is DX12 only and its backend interface needs buffers, which the one written here
  does not have. It was not started, so nothing in this section claims it: the work is the backend's buffer support, the
  optical flow and interpolation pass tables, and feeding `DLSSFrameGeneration`'s textures.
- The 16 bit permutation, the automatic reactive mask pass (its shader is compiled, no input of ours feeds it), the debug view.
- Stereo (XR), HDR output, a transparency and composition mask.

### 2.88 Dynamic weather and wet surfaces on native Vulkan Forward+ `PHASE 1 DONE 2026-12-07 (native Forward+)` *(AAA list item, board task 120, tag `aaa`)*

Rain, wet roads, puddles that reflect, ripples, spray and wind, all driven from script, for a racer at 100 to 250 m/s.
Native Vulkan Forward+ only; the web build keeps compiling and never sees any of it.

**The gap in the 4.8 tree, confirmed 2026-12-07.**

- No weather of any kind. `GPUParticles3D` can make rain, but the volume has to follow the camera, and at 250 m/s a
  particle box 60 m deep is crossed in a quarter of a second, so a stateful emitter either leaves a gap in front of the
  camera or spawns in a comb (§2.78).
- No wetness. `BaseMaterial3D` has no wet term; making a wet road means editing every material or writing one
  `ShaderMaterial` for the road. Decals can darken a surface, but they are per-object and cannot lower roughness through
  the normal-roughness pass the screen-space reflections read.
- Puddles: `SandMaterial3D` (§2.84) wets sand from the swash map, nothing else is wet. The SSR and the ray traced
  reflections (§2.71) read roughness and normal from the normal-roughness buffer, so a puddle only reflects if the
  scene shader changes those two there.
- Upstream, searched with `gh search` on 2026-12-07 in godot-proposals and godot: no weather, wetness, puddle, rain
  ripple or lens drop proposal or pull request. The nearest are #3898 and #1700 (depth-buffer particle collision, which
  would let rain splash on roofs), #1779 (custom shader functions on materials) and #12935 (decals for VFX). Antigravity's
  Neon (`agy`) was refused by the permission classifier in this session, so the AAA technique survey is from memory
  (Lagarde and de Rousiers, "Moving Frostbite to PBR", wet surfaces; Jensen et al. 2001 on wet porous materials;
  Forza Horizon and Red Dead 2 talks on rain; Zucconi's ripple write-ups).

**Design.** Four parts.

1. *The wetness term (engine).* One block in `scene_forward_clustered.glsl`, after the material and the decals and before
   the lighting, so the colour pass and the normal-roughness pass (SSR, ray traced reflections, the roughness limiter) see
   the same surface. It needs no per-material edit: every `StandardMaterial3D` and every `ShaderMaterial` with a lit
   `fragment()` gets it. Opt-outs: `render_mode no_wetness;` per material, and `RenderingServer.weather_set_dry_layers()`
   per instance (the instance's `layers`: an instance on any of those layers stays dry). Unshaded and alpha-blended
   surfaces are skipped. The state is global: `RenderingServer.weather_*` (enabled, quality, parameters, puddle mask) kept
   in `RendererSceneRender`, put in the scene UBO when a frame is set up, behind a `WEATHER_ENABLED` shader define that only
   a native device sets. Disabled is one uniform branch and no change to any output.
   - Damp (`wetness`): `d = wetness * porosity`, porosity from roughness and metallic (a rough dielectric soaks, a metal
     does not). Albedo `albedo^(1 + 1.1 d) * (1 - 0.18 d)` (after Lagarde's wet porous surfaces and the sand shader of
     §2.84), roughness multiplied by `1 - 0.65 d`.
   - Puddles (`puddles`): a world-space mask on the surface's own position (value noise fbm at `puddle_size` metres, or an
     authored texture over a world rectangle), only where the geometric normal is within about 20 degrees of up. Inside
     the puddle the water layer takes over: roughness to 0.03, normal flattened to the geometry's (which is what makes the
     road's own normal map stop showing through), metallic to 0, F0 to water's 0.02 (specular 0.25), albedo darkened by the
     depth. The existing SSR, ray traced reflections and probes then show the sky and the track in it with no extra
     reflection code.
   - Ripples (`rain`, High quality): two layers of ring ripples on a hashed grid in the puddle's world position, derivative
     taken analytically for the normal, faded by distance and by the pixel footprint so far puddles do not shimmer.
   - Every noise octave is faded out by the pixel's footprint (`fwidth` of the world position), so the pattern is stable
     in motion and has no aliasing at the speeds a racer moves.
   - Quality: Low is damp only (one term, no noise), Medium adds the puddles (three octaves), High adds the ripples, the
     authored mask and a fourth octave.
2. *Rain (module `weather`).* A `Weather3D` node owns a `MultiMeshInstance3D` of N streak quads and positions each in the
   vertex shader as a pure function of the instance id, the time and the camera: `rel = mod(seed + fall * t - cam, box)
   - box / 2`, so the volume is always centred on the camera, no state to lose at 250 m/s, no spawn gap and no pop (a
   drop fades at the box's faces before it wraps). The streak is stretched along the drop's velocity relative to the camera,
   so at speed rain becomes the long lines a racing game wants. It is lit through `light()`, so it takes the sun's colour,
   the cloud shadow (§2.80) and the atmosphere's aerial perspective (§2.77) for free. It is one draw, `amount` quads.
3. *Lens, spray, presets (module `weather`).* A lens layer: a full-screen spatial shader (`POSITION` override) that
   refracts the screen texture through drops that grow, stick and run, and streaks them with the camera's speed and the
   wind. `VehicleSpray3D`: a `GPUParticles3D` of mist for a wheel, emitting in proportion to speed and wetness and using
   the motion-interpolated emission of §2.78. `WeatherPreset` is a resource (rain, wetness target, puddles, wind, drop
   density), and `Weather3D.transition_to(preset, seconds)` blends every field; wetness follows the rain with its own
   wetting and drying rates, which is what makes a road dry out slowly after the rain stops. The node drives
   `RenderingServer.weather_*` and publishes `weather_wind`, `weather_rain` and `weather_wetness` as global shader
   parameters for the game's own shaders.
4. *Settings and fallbacks.* `rendering/environment/weather/{enabled,quality}`, `RenderingServer.is_weather_supported()`
   (false on Mobile, Compatibility and every web build), `Weather3D.is_supported()`. Where it is not supported the node
   still runs its presets and publishes the global parameters, draws no rain, and the surfaces are dry: nothing errors.

**Not built, written down.** Rain occlusion under roofs and bridges (a top-down depth map the rain shader tests against;
needs a height-map pass, and upstream's depth-buffer collision proposals #3898 and #1700 are the same idea), splashes where
drops land on dry ground, a wet look on skinned or translucent materials, porous-by-texture (a per-material porosity map).

**Built 2026-12-07 (phase 1).** `modules/weather` (new, native only: `config.py` leaves it out of a web build), the term in
`scene_forward_clustered.glsl`, and `RenderingServer.weather_*`.

*API.*

- `RenderingServer.is_weather_supported()`, `weather_set_enabled()` / `weather_is_enabled()`, `weather_set_quality()` /
  `weather_get_quality()` (`WEATHER_QUALITY_LOW`, `MEDIUM`, `HIGH`), `weather_set_parameter()` / `weather_get_parameter()`
  (`WEATHER_PARAM_WETNESS`, `PUDDLES`, `RAIN`, `DARKENING`, `PUDDLE_SIZE`), `weather_set_puddle_mask(texture, world_rect)`,
  `weather_set_dry_layers(mask)`. Project settings `rendering/environment/weather/enabled` (master switch, default on) and
  `.../quality` (default 1). `render_mode no_wetness;` opts a shader out. The state is plain values on `RenderingServer`
  like the water's; `_setup_weather_ubo()` in `render_forward_clustered.cpp` puts it in the scene UBO once a frame.
- `Weather3D` (Node3D), `WeatherPreset` (Resource: `rain_intensity`, `wetness`, `puddles`, `wind`, `lens_drops`,
  `rain_brightness`), `VehicleSpray3D` (a `GPUParticles3D`). `Weather3D.transition_to(preset, seconds)`, `set_surface_state()`,
  `get_wetness()` and friends, `transition_finished`. Global shader parameters `weather_wind`, `weather_rain`,
  `weather_wetness`, for the game's own shaders.

*The term.* Everything is in `weather_apply()` (before `fog_process`, outside the `MODE_RENDER_DEPTH` guard, because the
normal-roughness pass needs it too). It is called after the decals and before the lighting, behind a uniform branch, in the
colour pass and in the normal-roughness pass only (not shadows, not the SDF and VoxelGI material passes). The scene UBO
grew by 64 bytes (`weather_*`); the authored mask is `set = 1, binding = 44`. Where `WEATHER_ENABLED` is not defined
(Mobile and every web build: the define needs `SUPPORTS_TEXTURE_ARRAY_BINDINGS`, like the atmosphere's) none of it is compiled.
A bake bit was not needed: no shader group was added.

- Damp: `albedo^(1 + 1.1 d) * (1 - 0.18 d)` and roughness `* (1 - 0.65 w)`, `d = w * porosity * darkening`, porosity from
  roughness and metallic.
- Puddles: world-space fbm (3 octaves, 4 at High) at `puddle_size` metres, threshold `mix(0.82, 0.36, puddles)`, only where the
  geometric normal is within about 20 degrees of up. Roughness 0.02, flat normal, metallic 0, specular 0.25 (F0 0.02), albedo
  halved. The authored mask (High) replaces the noise inside its rectangle, with a little noise on its edge.
- Ripples (High, and `rain` above 0): two grids of ring ripples, analytic gradient, so the normal is exact and costs no
  extra tap.
- Every octave and the ripples fade with the pixel's footprint (`fwidth` of the world position), so far puddles do not
  shimmer. `GODOT_WEATHER_NO_FOOTPRINT_FADE=1` turns the fade off (a developer aid, and the control of the stability check).
- Alpha blended surfaces get the term in proportion to `smoothstep(0.9, 1, alpha)`; unshaded materials and the water, the
  sand, the lens and the rain (which say `no_wetness`) get none.

*Rain.* One `MultiMeshInstance3D` of N quads (N = volume x 0.25, 0.6 or 1.2 per cubic metre, at most 250000) whose vertex
shader places each one as `mod(seed * box + fall * t - cam, box)`: the drops live in a lattice of boxes tiling the world and
the copy nearest the camera is drawn. Nothing is simulated, so nothing can fall behind. A streak is as long as the drop moves
relative to the camera (`camera_velocity` from the node, `shutter` 1/60 s, at most `rain_max_streak`) and never thinner than
a pixel (its alpha drops by the same ratio). It is lit through `light()`, with a forward scattering lobe, so the sun's
colour, shadows, the clouds' shadow (the directional light's `shadow` already includes it) and headlights all act on it.

*Lens.* A full-screen spatial shader (`POSITION` override, `render_priority` 127, `hint_screen_texture`) with two layers of
growing, sitting, running drops and their trails, and a film of fine ones, in a frame that turns and stretches with the
camera's speed.

*Spray.* `VehicleSpray3D` configures itself, measures its own speed (or takes `set_vehicle_velocity()`), reads the water from
the weather the engine is drawing and sets `amount_ratio`. It uses `interpolate_emission` and `fixed_fps` 120 (§2.78).

*Fallback.* `is_weather_supported()` is false on Mobile, Compatibility and the web: the setters keep their values, surfaces
stay dry, and `Weather3D` still draws rain and the lens (the module itself is absent from a web build).

**Measured** (`viewport_get_measured_render_time_gpu`, 1920x1080, a dev build under Xvfb on the RTX 4080 SUPER shared with
other workers, an 800 m stretch of road with buildings that fills the frame, no TAA). The frame time in this setup is
bimodal (about 0.4 ms of GPU work, or 4 ms or more when the timestamps span a stall), so the p10 is the GPU work and the p50
is not; the blocks below are 60 frames each, every configuration in turn in one process, three processes, best p10 of the
three, the way §2.84 reports it.

| configuration | p10, SSR off | p10, SSR on (96 steps) |
| --- | --- | --- |
| weather off | 0.409 ms | 0.565 ms |
| Low: damp only | 0.414 ms (+0.005) | 0.620 ms (+0.055) |
| Medium: puddles | 0.422 ms (+0.013) | 0.640 ms (+0.075) |
| High: puddles, ripples | 0.432 ms (+0.023) | 0.660 ms (+0.095) |
| rain only (41472 drops) | 0.460 ms (+0.051) | 0.615 ms (+0.050) |
| High with rain and lens | 0.480 ms (+0.071) | 0.720 ms (+0.155) |

The wetness term is nearly free by itself (5 to 23 microseconds for a screen of road). What it costs with SSR on is the
reflection it makes possible: the surfaces are smooth enough to be reflected, so the SSR pass has pixels to trace (+0.055 ms
at Low is that, not the term). Wet **off** against the build before this work, interleaved six times: 0.402 ms before,
0.407 ms after (+0.005 ms, +1.2 percent: the term's registers and the uniform branch), 0.406 ms with a `Weather3D` present and
dry.

**Checks, each with the control that shows it can fail** (the test project is not in the repo; it was a generated road with
buildings and lamps):

1. *Wet off renders as before.* Pixel diff of a 1920x1080 still: the build before this work against this one with no
   `Weather3D`, with a dry `Weather3D`, and a second dry run: 0 pixels differ of 2,073,600 each. Control: a damp surface
   (wetness 0.5) differs in 1,487,450 pixels. A rerun of the old build against itself: 0 (the render is deterministic).
2. *Rain stays on the camera volume at 250 m/s* (120 Hz fixed steps, rain alone on black, 91 frames, lit pixels counted in
   3 x 4 screen regions): every region has at least 1436 lit pixels in every frame (0.53 of the average region), and the
   whole frame changes by 1.1 percent a frame on average, 3.8 percent at most. Control: the same shader with the drops pinned
   in one world box (so the camera leaves it) lights 996 pixels a region against 2701, and the sparsest region has 0. At rest
   the sparsest region has 122 pixels, at 50 m/s 251. What the check cannot see: a drop popping at the box's face is a
   sub-pixel streak 24 m away; removing the edge fade changes none of these numbers, so the fade is a precaution it does not
   prove.
3. *Puddle reflections are stable in motion.* The mask is a function of the world position, so a puddle cannot slide with the
   camera; what could shimmer is the noise below a pixel, which the footprint fade removes. Mean absolute change between
   frames of the far road (8 bit, 60 frames, High quality, puddles 0.25 m across so that their detail is smaller than a
   pixel at 30 m and more, the camera creeping 5 cm/s, so the real change is almost none): 0.219 with the fade, 0.260 without
   (`GODOT_WEATHER_NO_FOOTPRINT_FADE=1`, the control), 16 percent less; at 1.5 m/s 2.52 against 2.95. With the default 3 m
   puddles the two are the same (1.788, 1.792): nothing there is below a pixel.

**Files.** `modules/weather/` (`weather_3d.*`, `weather_preset.*`, `vehicle_spray_3d.*`, `weather_shaders.*` the three
GDShader sources, `register_types.*`, `doc_classes/`), `servers/rendering/renderer_rd/environment/weather.{h,cpp}` (the
device test and the define), the term in `shaders/forward_clustered/scene_forward_clustered.glsl` and `_inc.glsl`,
`render_forward_clustered.{h,cpp}` (`_setup_weather_ubo()`, binding 44), `rendering_server.{h,cpp}` and
`rendering_server_enums.h`, `shader_types.cpp` and both scene shader files (the `no_wetness` render mode), `no_wetness` in the
water and sand shaders, `.github/CODEOWNERS`. The web build compiles: the changed server and renderer objects were built
with Emscripten 6.0.12 for the no-threads dlink release template; the module is not part of it, and the WGSL precompile of
the scene shader (its UBO is 64 bytes larger) was not run.

**Limits, written down.**

- The rain is a transparent pass draw: it ghosts under a temporal upscaler (TAA, FSR 2 and DLSS give it no motion vector).
  Not tested with them. A rain pass after the upscaler is the usual fix.
- No rain occlusion: it falls through roofs and bridges (§2.88 "Not built"), and drops do not splash where they land (the
  ripples are in puddles only).
- Puddles are on up-facing surfaces by slope alone: no height field, so water does not collect in dips; the authored mask
  (`weather_set_puddle_mask`) is how a track says where.
- Reflections are what the SSR or the ray traced reflections show. SSR is cut at the screen's edges (a hard edge of reflection
  at the bottom of a puddle is visible in the stills). The ray traced reflections read the same normal-roughness buffer the
  term writes, so they should show the puddles, but this was not confirmed: a run with `raytracing_reflections` at Medium
  came out identical to the SSR one, so that effect was probably not active in the test scene (no ray traced scene was set
  up for it).
- The surface term is in Forward+ only. A multiview (XR) render gets it, but the ripples' derivative path was not looked at.
- Wetting porosity is a guess from roughness and metallic; there is no per-material porosity map.
- Spray was looked at, not measured: its cost is `amount` 400 particles a wheel.
- GPU numbers come from a dev build on a shared GPU; read them as ratios.

### 2.89 Long-distance directional shadows: cached shadow clipmaps on native Vulkan Forward+ `BUILT 2026-12-07; half the cascades' shimmer under the cockpit, shadows to 16 km, 10 to 25 percent more GPU time in a scene of moving craft` *(AAA list item 13, board task 121, tag `aaa`)*

Native Linux, Vulkan, Forward+, RTX 4080 SUPER (driver 620.73.04). Nothing here reaches the web: the shader code sits behind the
same device gate as the atmosphere (`SUPPORTS_TEXTURE_ARRAY_BINDINGS`, which no WebGPU device reports), the CPU half is plain C++ in
`servers/rendering/` and compiles everywhere, and the web template builds (see Checks).

**The gap, confirmed in the 4.8 tree (2026-12-07).**
- A directional light draws at most four cascades into one atlas (`directional_shadow/size`, 8192 in the racing game), each fitted
  with a bounding sphere of its slice of the view frustum and snapped to 4 texels
  (`RendererSceneCull::_light_instance_setup_directional_shadow()`). The snapping is good and a still camera never shimmers. What
  there is not: any reach (the racing game's sun ends at 900 m, `directional_shadow_max_distance`, and a horizon is 20 km away),
  any caching (all four are drawn again every frame, the same static track four times at 120 Hz), or a fit better than a sphere.
- **Texel against pixel** (the formula of that function, a 90 degree wide 1080p picture, a pixel at distance d is d / 960; worked out by hand and
  not kept as a script). The cascades are not coarse: an 8192 atlas gives each 4096 texels,
  so the texel is 0.56 of a pixel at the far end of every cascade whatever the range, but it grows to 1.4 to 2 pixels at the near
  end of cascades 2 to 4, because a cascade spans 3.5 times its start. At 900 m: cascade 1 (0 to 36 m) 2.2 cm, 2 (to 126 m) 7.4 cm,
  3 (to 360 m) 21 cm, 4 (to 900 m) 52 cm. Stretched to 4 km the same fractions give 9.8 cm, 33 cm, 93 cm and 2.3 m; to 20 km,
  49 cm, 1.6 m, 4.7 m and 11.6 m. With the default 4096 atlas every one of these doubles.
- So the gap is reach, cost and stability, not the density of a well set up cascade: nothing past 900 m, four full scene draws a
  frame that never change for a static world, and the shimmer numbers below.

**Upstream** (research through Antigravity, Neon high; the numbers and states are its, not checked by me against the repositories).
Nothing is merged. Closed without merging: #76291 (stepped update of directional shadow maps, could not tell static casters from
dynamic ones) and #77683 (split rendering into a static and a dynamic pass, regressions on common scenes). Open proposals:
godot-proposals #3073 (on-demand shadow maps from a depth analysis, the virtual shadow map idea), #4635 (static and dynamic shadows
rendered separately), and #5464 (long-distance directional shadows, closed as not planned). Open issues about cascade stability:
#72015, #84510, #90175. So nothing upstream collides and nothing helps. Both closed attempts died on the one thing this design is
built around: telling static casters from moving ones.

**The three candidates, and what was measured.**
1. *Virtual shadow maps* (Unreal 5's: a page table over a 16K x 16K virtual map per clipmap level, physical pages allocated on demand
   from a depth analysis, cached, moved casters invalidate pages). The part that gives sharpness and cheapness is the clipmap with
   cached pages. The page table and the depth analysis only make memory sparse, which a 16K virtual texture needs and a 2K level does
   not: **a dense torus per level has the same texels where they count and none of the machinery** (a level is 2048 x 2048, 16 MB, and
   the 32 x 32 pages that are the unit of caching still cover only what is dirty). Built.
2. *Improved cascades* (tighter fitting, snapping, static caster caching). Snapping is there. Tight fitting helps a narrow lens and
   does nothing for a wide one (a sphere of a 90 degree slice is mostly empty); caching a cascade cannot work, because a cascade is fitted to the
   view and moves a texel snap at a time, which dirties every texel in it. Only a world aligned grid can be cached, which is a
   clipmap. Not built.
3. *A far field from ray traced or distance field shadows.* Ray traced shadows exist (2.71) and are sharp at any distance, but they need
   `VK_KHR_ray_query`, a TLAS of the world and the denoiser, and 2.71 already makes them replace the map where they apply (the
   clipmap steps aside for them, below); SDFGI's distance fields are 4 cascades of a few hundred metres and cannot reach a horizon.
   They stay what 2.71 made them: an opt-in on top. Not built here.

**Chosen: cached shadow clipmaps.** `Viewport.shadow_clipmap_quality` (Off, Low, Medium, High, Ultra), `Viewport.is_shadow_clipmap_supported()`,
`RenderingServer.viewport_set_shadow_clipmap_quality()`, `RenderingServer.is_shadow_clipmap_supported()`,
`RenderingServer.viewport_get_shadow_clipmap_info()` (what the last frame did), the project setting
`rendering/lights_and_shadows/directional_shadow/clipmap_quality`. Off draws exactly what 4.8 draws (a picture of the test scene is
byte for byte the same against a binary from before the change). The sun's `directional_shadow_max_distance` is how far it reaches (0
is the camera's far plane), so a game raises it from the default 100 m.

- **Levels.** `N` orthographic maps seen from the light, centred on the camera, each twice as wide as the one before. Level 0 answers
  for the first 32 m (16 for High and Ultra), the last one reaches the maximum distance, at most 12 levels. A level is a square of
  `R` x `R` texels in one layer of a D32 array (R = 1024, 2048, 2048, 4096 for Low to Ultra), 32 x 32 pages of R / 32 texels. The
  texel grows with the level as a pixel grows with distance: texel over pixel at the far edge of every level is 2.07 (Low), 1.03
  (Medium and High) and 0.52 (Ultra) at 1080p and 90 degrees, half that at the near edge. Medium and High differ only in level 0
  and 1 (3.4 against 1.7 cm), Ultra is a texel of 8.6 mm under the cockpit.
- **A torus, not a window.** A texel's address is its light space position over the texel size, modulo `R`, so a map does not move
  when the camera does. When the camera strays a page from a level's centre the window steps by whole pages and the pages that scrolled
  in are the only ones drawn. At 250 m/s level 0 draws a strip every few frames and the farthest level nothing for minutes.
  `ShadowClipmap` (CPU, `servers/rendering/shadow_clipmap.{h,cpp}`) decides it; `tests/servers/rendering/test_shadow_clipmap.cpp`
  checks the torus addressing (each pass's rectangle against its light space bounds, modulo the resolution), strips, dirtying, the
  light threshold and the shader data.
- **Static and dynamic layers.** What first went wrong (trap 124): a page of level 4 is 35 m of world and of level 9 560 m, and every
  racing craft (152 casters that move every frame) dirties pages in all 10 levels, so the clipmap redrew about 9M triangles a frame
  against the cascades' 2.3M. The near levels (those within 600 m: 5 of Medium's) therefore have a second layer, the dynamic one. The
  static layer is drawn from everything that stands still and is redrawn only when that changes; the dynamic layer from the casters that
  moved lately, redrawn (cleared first) in the pages they cross; the scene shader takes the nearer of the two, with a gather of each.
  The levels beyond leave moving casters out: a ship is a few texels at 600 m. A caster that has not moved for 90 frames is static
  again (the pages it covers are drawn into the static layer and cleared from the dynamic one). Casters that animate (a skeleton, blend
  shapes, particles) are always dynamic; one whose material only sways (`TIME` in the vertex shader) is dynamic in the nearest 2
  levels only and a still picture beyond. Dirty pages of a dynamic layer are drawn as the box around them when they are not too
  scattered, so a frame is a handful of passes, not dozens.
- **Dirtying.** `RendererSceneCull::_update_instance()` logs the old and the new world bounds of every caster that changed (a log per
  scenario that every clipmap of it reads from its own position, empty while none reads it, dropped after 300 frames unread), and
  `_unpair_instance()` the bounds of one that went. Pages are dirtied only if they held a picture; one still waiting for its first draw
  picks the change up when it gets there.
- **Pages and the budget.** The pages that scrolled in or that a change dirtied are drawn the frame they are needed. A level that is
  mostly empty (a cold start, a turned light, a moved depth range) is drawn whole, two a frame (a cold start of 8 levels is 4
  frames); the scene shader reads a validity bitmap (1 KB, uploaded with the frame) and a page not yet drawn falls back to the
  coarser level, lit if none has it. A level's depth range is 2 x 1536 m or more and follows the camera in steps of a quarter range.
- **The scene shader** (`scene_forward_clustered*.glsl`, behind `SHADOW_CLIPMAP_ENABLED`, set 1 bindings 46 and 47). The level is the
  smallest whose radius holds the point, the last fifth of its radius blends into the next one, PCF is the light's own kernel through
  `textureGather` (so the torus needs no special sampler). Bias is in texels of the level read, normal offset the light's
  `shadow_normal_bias` times the texel. A coarse level takes lower mesh LODs (`2^(level / 2)` times the distance) and leaves out casters
  smaller than half a texel.
- **Fallback.** Off, an unsupported device, an orthogonal camera, multiview, a reflection probe, ray traced shadows on (they reach the
  horizon on their own), and Forward Mobile or Compatibility draw today's cascades. With the clipmap on and no volumetric fog the
  light's cascades are not drawn at all (that is where the saving comes from); with volumetric fog on they are, because the fog reads them.
- **Limits, decided.** One directional light per viewport (the first that casts shadows). Soft shadows from the light's angular size use
  PCF with the quality's radius. Transmittance (subsurface depth) reads no shadow map when the clipmap answers. A sun that turns more
  than 0.1 degrees draws everything again (progressively): a time of day on a fast clock should stay with the cascades. Memory is
  R squared times 4 bytes a layer, levels plus 5 or 6 (see Cost). Moving casters shadow within 600 m only. The first use of a D32 shadow framebuffer compiles its pipelines (a one-off hitch on first
  enable, like any new framebuffer format).

**Measurements** (`webgpu_tests/shadow_clipmap/run.sh`, a flat ground, one 40 m wall along z and a sun along -x, so the shadow's far
edge is a straight line at a known x; the camera looks along -z 3 degrees down from 2 m, so each row of the picture sees the edge at a
different distance and the analytic projection says where it must be; the sun has the racing game's cascade fractions, 8192 atlas,
4000 m, 1280x720; the check is shown to be able to fail below).

Shimmer of the shadow edge as the camera sweeps sideways 1.23 cm a frame (a third of a Medium level 0 texel), standard deviation over
300 frames per distance range, in pixels (a pixel is 0.2 to 10 m across the range), default bias:

| distance | 3-10 m | 10-30 m | 30-100 m | 100-300 m | 300-1000 m | 1-3 km |
|---|---|---|---|---|---|---|
| cascades, racing settings, 4 km | 1.09 | 0.62 | 0.31 | 0.27 | 0.27 | 0.30 |
| clipmap Medium | 0.40 | 0.30 | 0.30 | 0.32 | 0.27 | 0.47 |
| clipmap High | 0.24 | 0.26 | 0.30 | 0.32 | 0.27 | 0.47 |

With the bias off (to see the filter alone) the cascades go 0.87, 0.51, 0.20, 0.10, 0.10, 0.02 px and Medium 0.37, 0.21, 0.18, 0.16, 0.16,
0.03 px: the clipmap is flat at about a fifth of a pixel from the cockpit out, the cascades fall from nearly a pixel to a tenth as their
texel shrinks relative to the view, so they are steadier than a clipmap beyond about 100 m and 2 to 3 times shakier under the craft.
Flying 250 m/s along the wall (2.08 m a frame, nothing in the picture changes but what scrolls into the map) both stay at 0.01 px or
less: the scrolling strips do not show.

**Seams** (second difference of the edge's mean position between neighbouring rows 12 percent apart in distance, so a smooth edge
scores 0, a step scores the step): with the bias off cascades 0.86 px (at the 560 m split), the clipmap 0.50 px (at 32 m, level 0 to
1) and 0.91 px with the blend taken away (`GODOT_SHADOW_CLIPMAP_DEBUG=no_blend`). With the default bias the cascades 2.14 px, the
clipmap 1.39 px: the bias is two texels, and a level is twice as far from the camera as the one under it for the same texel, so the
edge sits a pixel or so further out in the next level; blending spreads it over the last fifth of a level's radius.

**Texel against pixel** (1080p, 90 degrees wide; computed from the formula of the cascade fit and the level sizes): the racing game's
cascades are 2.2 cm, 7.4 cm, 21 cm and 52 cm to 36, 126, 360 and 900 m (texel over pixel 0.56 at the far end of each, 1.4 to 2 at the
near end of cascades 2 to 4); stretched to 4 km 9.8 cm, 33 cm, 93 cm, 2.3 m (the same ratios), 11.6 m at the far end of 20 km. The clipmap's
level k has a texel of 2^k times level 0's (3.4 cm Medium, 1.7 cm High, 0.86 cm Ultra, 6.9 cm Low) and answers for 32 (16) m times 2^k:
texel over pixel is between 0.5 and 1.03 for Medium and High, 0.26 and 0.52 for Ultra, 1 and 2.07 for Low, at every distance.

**Cost.** Memory: 218 MB for Medium to 4 km (8 levels and 5 dynamic layers of 16.8 MB), 252 MB to 16 km, 52 MB for Low to 4 km, 1.1 GB for Ultra to 16 km. A cold start draws every page in 3 to 4 frames (the worst frame while filling is 0.2 to 0.4 ms in the
test scene, a few ms in a full level). Scroll strips: 64 pages and 2 passes a frame at 250 m/s. GPU time is on a card other people use, so
the numbers below are p10 of 18 s runs that switch between cascades (the game's own 900 m, 4 splits, 8192) and a clipmap every 150
frames in one process (so both see the same load); p50 follows. In the racing game (1080p, the craft and 151 other casters that move
every frame, 20 km): quiet card, Medium: p10 3.18 ms (cascades) against 3.96 ms, p50 4.73 against 6.51; High: 3.40 against 4.07, p50 4.74 against 6.62. A busy card (other work on it) gave p10 3.87 against 4.23 and 3.84 against 3.84, p50 far worse and noisy for both; an earlier run at Ultra on a quiet card 4.27 against 4.44, p50 6.07 against 6.49. So about 0.4 to 0.8 ms more at p10, 10 to 25 percent, in a scene that is as hard on this design as it gets (152 casters that move every frame), to see shadows out to 16 km instead of 900 m. A scene whose casters stand still does not pay for the dynamic layers. The clipmap draws about 4 times the draw calls (1900 to 3100 against 500 to 630) but about the same
triangles (2.3 to 4.3 million against 2.3), and `render-cpu` is 5.1 to 5.4 ms against 3.3 to 5.9 ms. The same scene without the dynamic
layers (every page a moving craft crossed drawn again in all 10 levels) was 9 million triangles and 6 to 14 ms slower, which is why they
exist (trap 124).

**Measured in a real game, 2026-12-07,** by the racing game (`ar-wing-racing-26`, engine d8d55769a3, RTX 4080 SUPER at full clock, 3D at 1920 x 1080 shown in a quarter-size window under Xvfb so the copy to Xvfb does not idle the card (§3 trap 126), the mean of `viewport_get_measured_render_time_gpu` over about 10 s of every frame, DLSS Quality, six craft racing; Goldie Coaster / Granite Belt; repeats agree within about 0.05 ms): off 3.92 / 3.83 ms, Low 4.53 / 4.10, Medium 4.54 / 4.20,
High 4.70 / 4.30, Ultra 4.80 / 4.44. Turning the clipmap on costs 0.3 to 0.6 ms (8 to 16 percent) and Low to Ultra about 0.3 ms more,
inside the 0.4 to 0.8 ms measured above in the harder test scene.

**Climbing** (the camera gaining 1.5 m a frame, which moves the depth range of the levels): the edge's mean error is 3.3 to 4.8 px for the
clipmap against 1.9 to 5.4 px for the cascades (mostly the two texel bias; the cascades' own bias is smaller far out), worst 6.5 against 8.3 px: nothing jumps.
**A light that turns** 4 degrees draws the cache again over four frames and settles to the picture a sun that started turned has,
pixel for pixel; the worst frame on the way is 0.2 ms in the test scene.


**Checks, and how each is shown to be able to fail.**
- *Off is what 4.8 did.* Pictures of the test scene at three heights from a binary of this branch with the quality off and from one built
  before the change: byte for byte equal (0 differing pixels of 921,600 each). The racing game cannot do this check (two runs of the
  unchanged engine differ by a mean of 0.9 of 255 and 32 percent of the pixels, the AI craft and the particles); there the same frames
  at the same moment differ only around the craft's outline and the shadow under it. It can fail: with the clipmap on the pictures differ.
- *The edge measurement.* Shown to see an error by `--expect-offset` (the expected edge moved a metre moves the reported bias by a
  metre). A flat white scene has no other source of an edge. Shimmer and bias are measured against the analytic projection.
- *No ghost, nothing missing* (`run.sh dyn`): a box that moves 30 m across pages and stops, against the same box placed where it stops
  or at frame 40 from the start. The pictures are identical at frame 40 (0 differing pixels of 921,600), 3 frames after it stops (0)
  and 200 frames after (0, the box has moved into the static layer). The control, the box at two different places, differs by 5,909
  pixels, and with `GODOT_SHADOW_CLIPMAP_DEBUG=no_invalidate` (casters stop dirtying pages) the ghost check fails with 2,814.
- *A turned sun* (`run.sh light`): 4 degrees, settled against a sun that started turned: 0 differing pixels; against one that never
  turned, 5,951 (the control).
- *Seams*: above; `no_blend` makes the number 1.8 times as big.
- *Unit tests* (`--test --test-case="*ShadowClipmap*"`: 8 cases, 3132 assertions): torus addressing, strips, dirtying, dynamic layers,
  the light threshold, the shader data. Shown to fail: raising the light threshold from 0.1 to 5 degrees fails "a light that turns
  more than a little draws the cache again".
- *Builds.* Native editor with `dev_mode=yes` (werror), no warnings. The web template (`platform=web target=template_release
  webgpu=yes threads=no`) builds; a `dev_mode=yes` web build stops on warnings that are already in the tree (the
  `-Winconsistent-missing-override` ones in `renderer_scene_cull.h`, `audio_occlusion_tracer.cpp`, the terrain enum), none from this
  change. Bake key reference refreshed (40 keys: the scene shader's source changed), `bake_key/run.sh` passes: 122 keys, same bytes.
- *Doctool* run; only this change's entries kept.


**Where it fits.** Board task 130 (shadow caster culling) shortens each pass's caster list. The clipmap's passes are ordinary
`_render_shadow_append()` calls, so it applies unchanged, and it matters more here: a far level's rectangle holds a very large part of
the world. GPU driven culling (2.76) and virtualized geometry (2.72) already take a shadow view per pass.

**Not done, and why.** Ray traced or distance field far shadows (above). A static/dynamic split of the cascades themselves (not
needed once the clipmap exists). Moving casters beyond 600 m. A clipmap for omni and spot lights (their maps are small; the cost is the
cube). Forward Mobile, the web, XR.

### 2.90 HDR display output on Linux: the Custom tonemapper reaches the display's peak `DONE 2026-12-07 (curve and post paths; no HDR display to look at it on)` *(AAA list item 14, board task 122, tag `aaa`)*

Native Linux, Vulkan, Forward+ and Forward Mobile. Nothing here is Linux specific in the shaders; Linux is just where there was no way to look at it.

**What was already there (checked in the 4.8 tree, 2026-12-06).** HDR output is upstream's: `DisplayServerWayland` answers `FEATURE_HDR_OUTPUT`,
`RenderingContextDriverVulkan` has the `surface_set_hdr_output_*` calls (reference and maximum luminance), the viewport asks the window for
`window_get_output_max_linear_value()` and passes it down as `output_max_value`, and `tonemap.glsl` hands that to Reinhard, AgX and ACES. The
frame is an RGBA16F target and the final blit clamps to `output_max_value`, nothing lower. Debanding is already off for an HDR target.

**The gap.** The fork's Custom tonemapper (`tonemap_custom_inc.glsl`, the Unreal Film curve the racing game uses) clamped its result to 1.0 and
never read `output_max_value`, so on an HDR display it was SDR bright. After it, the display LUT (`camera_lut_inc.glsl`) and the colour
correction LUT also clamped their input to 1.0, which would have capped HDR output the moment either was on.

**What changed.**
- `tonemap_custom_curve()` takes the peak. At 1.0 (SDR, or HDR on a display with no headroom) it does nothing and the result is the old
  curve to the bit. Above 1.0, the curve is unchanged up to an output of 0.5 (`TONEMAP_CUSTOM_HDR_KNEE`), and the rest of the SDR range, 0.5 to
  1.0, is stretched to 0.5 to the peak with a cubic Hermite S curve: the SDR slope at the knee (smooth there), the steepest end slope a
  monotonic cubic allows (3) at the top, which keeps the upper half of the SDR range near SDR brightness and spends the headroom where the
  SDR curve is nearly white. The scene value that is white today is the peak on an HDR display, so the glow's `white`
  (`tonemap_custom_compute_curve().white`) needed no change.
- I first tried continuing the shoulder's own tanh with a larger scale. It cannot work: the curve is linear in log brightness at 0.265
  per stop, so reaching 4.0 from 0.26 takes about 15 stops. The shoulder has to be steeper than the SDR one to reach the peak at a sane
  scene value, which is what the stretch does. A hyperbola was the second try: it clipped at the peak with about 49 times the SDR slope,
  a hard corner in the plot. An S curve with the SDR slope at both ends fixed that but put scene value 1.0 at 1.98 (twice the reference
  white), so the end slope is the monotonic maximum instead, which puts it at 0.82. The plot of the final curve is in the board's hand-off.
- The display LUT keeps what is above 1.0 on top of the graded SDR part when the output is HDR. The colour correction LUT (its domain is the
  encoded 0 to 1) does the same: the part of the sRGB-encoded colour above 1.0 is converted to linear and added after the lookup
  (`hdr_encoded_excess_linear()`). Both are gated on `output_max_value > 1.0`, so SDR output clamps as it always has. Forward and Mobile both.
- The camera log LUT (`apply_camera_tonemapping`) is left alone: a log to display LUT is the tone curve and is SDR by design.
- The Compatibility renderer has no HDR output and its copy of the curve is unchanged.
- Audited and left as they are: the final blit (clamps to the peak, right), glow Screen (clamps glow to `white`, an SDR range by design),
  Soft light glow (runs after the tonemapper, unit clamp, documented upstream), `copy_to_fb`'s sRGB clamp (SDR targets only), debanding
  (already off), FXAA and the camera effects (before the tonemapper, scene referred).
- A test hook: `GODOT_FORCE_OUTPUT_MAX_VALUE=<n>` (`DEBUG_ENABLED` builds only, `renderer_viewport.cpp`) makes every viewport with HDR 2D on tonemap as
  if the display's peak were n times SDR white. X11 has no HDR, so without it nothing here can be run on this machine.

**Tested** (`webgpu_tests/hdr_output/run.sh`, native Vulkan on the RTX 4080 SUPER, a 64 by 64 HDR viewport of a flat background
read back as RGBA16F, Forward+ and Mobile each at a peak of 1 and of 4; scene linear value x, output y):

| x | SDR (peak 1) | peak 4 |
|---|---|---|
| 0.18 | 0.1798 | 0.1798 |
| 0.5 | 0.5181 | 0.5161 |
| 1 | 0.7231 | 0.8247 |
| 2 | 0.8613 | 1.7783 |
| 4 | 0.9438 | 2.9141 |
| 8 | 0.9897 | 3.7813 |
| 16 and up | 1.0000 | 4.0000 |

- Every sample is compared with a model of the curve written in GDScript (tolerance 0.004 + 0.4 percent): all pass, on both renderers.
  Also checked: the curve never goes above the peak, reaches it (0.97 or more), never falls as x grows, and is the SDR curve below the knee.
- *SDR unchanged:* the 16 samples of the peak 1 run, with the old shaders and with the new, are byte for byte the same file on Forward+ and on
  Mobile (`cmp`).
- *Colour correction LUT* (an identity ramp, Linear tonemapper): at a peak of 4 an input of 2.0 and of 3.5 come out as 2.0 and 3.5; at a
  peak of 1 they come out as 1.0, as before.
- *The test can fail:* against an editor built with the old shaders (same hook) the peak 1 runs pass and both peak 4 runs fail 10 checks each:
  the curve tops out at 1.0000 for x of 16 and over (the model says 4.0), `reaches the peak` fails, and the LUT case gives 1.0 for 2.0 and 3.5.
- Converter smoke (`WGSL_VALIDATE_ADAPTER=any`, both tonemap shaders are in the precompile list): 323 compiled, 0 failures, interface 323 of 323
  identical, text scan 646 of 646, Chrome validated all 323, 0 invalid. So the web build, which has no HDR output, is unaffected.
  `bake_key` was not run: no file in `servers/rendering/shader_toolchain.py`'s list changed.
- Native editor, `dev_mode=yes` (werror), builds clean.

**How to try it on Wayland** (needs an HDR display and a compositor with the colour management protocol; I had neither). Start the editor
or the game with the Wayland display server and the Vulkan driver: `--display-driver wayland --rendering-driver vulkan`, or in the project
`display/display_server/driver.linuxbsd="wayland"` and `rendering/rendering_device/driver.linuxbsd="vulkan"`. Then turn on
`display/window/hdr/request_hdr_output` (or `Window.hdr_output_requested = true`), and any `SubViewport` needs `use_hdr_2d` as well.
Set the Environment's `tonemap_mode` to Custom. `DisplayServer.window_is_hdr_output_enabled()` says whether it took;
`window_get_output_max_linear_value()` is the peak in multiples of the reference white (a 1000 nit panel with a 203 nit reference is about
4.9). `window_set_hdr_output_reference_luminance()` and `..._max_luminance()` override what the system reports.

**Not verified, and why.**
- Nothing was looked at on a real HDR display: this machine runs X11, which has no HDR protocol, and there was no Wayland session. The numbers
  above are the frame's float values before the final blit; whether the Wayland swapchain presents them as intended is upstream's code
  and was not exercised.
- The display LUT's HDR branch (`apply_camera_display_lut`) compiles and shares the colour correction's logic but has no test of its own.
- The knee at 0.5 and the shape of the stretch are my choice, judged from the numbers, not from looking at a picture on HDR. They are one constant.
- The glow Screen mode's `white` is the SDR white (the same scene value as the peak), so glow blends as it does in SDR; nobody has looked at
  glow on an HDR display with this curve.
- The Windows HDR path shares the shaders and was not touched.

## 3. Traps and lessons: read before debugging

- **Profiling a phone over USB (2026-10-17):** `adb reverse` + a localhost server gives WebGPU a secure
  context without HTTPS; `adb forward` to `localabstract:chrome_devtools_remote` dies with every
  `am force-stop` and must be re-bound; Chrome restores old tabs on relaunch, so close every other page
  target first or two engine instances share the GPU (this produced a bogus first number); a foldable's
  `screencap -p` emits a text warning instead of a PNG unless `-d <display id>` is given; and an export
  rendering on the separate render thread shows **zero** WebGPU calls on the page with ~12% main-thread
  busy: that is not "idle", it is the worker. See §2.9 and `webgpu_tests/perf_guard/android/README.md`.

Each of these cost real time at least once. They are the reason this file exists.

Numbers here are **not** stable the way §2's are: these are grouped by theme, so a new trap gets
inserted into its group and the rest shift. If you insert one, re-check the references: `git grep -n
"trap [0-9]"` across this file and `CLAUDE.md`.

**Measurement and environment**

2.75-a. **A "stutter" log needs to say which thread compiled.** The same `render_pipeline_create` takes 0.6 to 1.4 s on a
   worker (hidden, ubershaders draw meanwhile) and is a hitch on the drawing thread; counting compiles says nothing. Log the
   thread, and log waits (`PipelineHashMapRD::wait_for_pipeline`) separately: the 3.3 s TAA freeze was a wait, not a compile
   on the main thread. Also split the first frame (the whole scene load lands in it) from gameplay, or a cold run reads as
   "everything stutters"; and do not read a toggle's frame from the frame that follows it, since the script's wall clock and
   the log's differ by the load. Timestamp the toggles with `Time.get_ticks_usec()` and the log's `start_ticks_usec` header.
2.75-b. **A pipeline for a shader group nobody enabled does not fail where you look.** `PIPELINE_FEATURE_DLSS_RAY_RECONSTRUCTION`
   set `use_rr_guide` and the surfaces' pipelines compiled, 16 of them logging "Pre-raster shader (vertex shader) is not provided
   for pipeline creation" and nothing drawing: the depth pass with Ray Reconstruction's guides is `SHADER_GROUP_RAYTRACING_GUIDES`,
   which the renderer enables in the frame that uses it. A flag that sets a `GlobalPipelineData` bit must also enable that
   bit's shader group (`scene_shader.enable_*_shader_group()`), as the motion vector and separate specular ones do.
2.75-c. **A toggle's cost depends on what the baseline already switched on.** DLSS Super Resolution measured from TAA cost 8
   ms, from no anti-aliasing 2.5 to 3.4 s, because its motion vector variants are TAA's. Measure each toggle from the state a
   player's lower setting leaves, and say which it was.

1. **A software adapter is not this fork's renderer.** Under headless swiftshader every pixel-based
   assertion fails identically whatever the engine drew, because nothing presents to a capturable
   canvas: `test_font_visual.mjs` reports "glyph modulate is being dropped" (specific, plausible and
   wrong) while a scene that *passes* the smoketest screenshots as 100% `rgb(255,255,255)`.
   **Screenshot a known-passing scene before believing any pixel result.**
2. **CI builds with `dev_mode=yes` (`warnings=extra werror=yes`); no local command above does.** A
   warning that is fatal in CI is invisible locally: one unused variable kept CI red for two days
   while every local tier was green. `./webgpu_tests/local_ci.sh --dev-mode` before assuming agreement.
3. **Another process can be holding the VRAM, and the failure looks exactly like a regression.**
   The real-GPU tiers need a few GB for SDFGI/VoxelGI 3D textures. On 2026-10-14 LM Studio held
   **13.1 GB of this machine's 16 GB**, and the Forward+ matrix failed *every* feature with hundreds
   of errors cascading from one `GPUOutOfMemoryError: vkAllocateMemory failed with
   VK_ERROR_OUT_OF_DEVICE_MEMORY` on a 768×768×64 texture. It reads as a driver regression in
   whatever was last changed; it is not. Run
   `nvidia-smi --query-compute-apps=pid,used_memory --format=csv` before believing a sudden wall of
   validation errors. Fall back to `CI=1` (swiftshader) only for adapter-independent work: trap 1
   says why that is not a substitute.

   **Corollary (2026-10-14):** `local_ci.sh` on this machine needs `WEBGPU_REAL_GPU=1`, or the Chrome font
   test fails exactly as trap 1 says. And `test_font_visual.mjs` used to screenshot the instant the scene
   printed READY, which Firefox had not presented yet (black canvas, same false message); it now retries for
   10 s. `WEBGPU_REAL_GPU=1 ./webgpu_tests/local_ci.sh --dev-mode` plus the stages after the Firefox font test
   (fog, matrix, WebRTC, lifecycle, screenshots) were all green on `4d407aacc4`.

3a. **A baked re-export needs the editor rebuilt along with the template.** The version hash is
   per build: change the driver, rebuild only the web template, export, and the run reports
   `baked: 0, translated: 355` with no error. Correct output, completely different code path. Check
   `godotWebGPUShaderStats.baked` before reading any baked timing. Likewise `local_ci.sh`'s
   `ensure_playwright` will `npm install` the *latest* Playwright into a directory lacking `node_modules`
   (it did so in `webrtc_parity`, 1.64 vs the 1.63 browsers installed), which makes every browser in that
   tier SKIP; delete the new gitignored `node_modules` rather than trusting the SKIP.

4. **An identical number across genuinely different builds indicts the measurement, not the fix.**
   `360/16` repeated *exactly* through three unrelated fixes because a stale client-side cache sat
   between artifact and observation. "Identical, not merely similar" is the tell.
5. **Build, then commit, then rebuild.** A binary built before its commit carries the *previous*
   `GODOT_VERSION_HASH`, which is how an editor/template mismatch arises: invisible until the
   version banners are compared side by side.
6. **One sample of a nondeterministic quantity is how a finding gets written down wrong.** The WebRTC
   phase did this once; every congestion number afterwards was resampled across 3-4 runs on purpose.
7. **Before believing a recorded "this never works", re-run it.** `demo_compute_heightmap`'s
   "readback never completes" was false; the committed export under `capture_errors.mjs --all` showed
   a different line entirely. Thirty seconds, no rebuild.

**Shaders and the conversion pipeline**

8. **Trace against the *preprocessed* SPIR-V, not glslang's output.** They are different modules;
   designing against the wrong one cost a full implementation. `WGSL_DEBUG_DUMP_PREPROCESSED` on `wgsl_convert_cli`.
9. **WGSL captured from the engine is not the converter's output**: it has already been through the driver's
   own text passes. `wgsl_convert_cli` on the same SPIR-V is (it was Tint's when this was found). Diffing the two is a two-minute check
   and it is what finally attributed the depth-promotion bug correctly.
10. **`wgsl_convert_cli --batch` hides its own crash diagnostics**: it forks per shader and redirects
   the child's output to `/dev/null` so one converter abort cannot kill the batch. Run it single-file,
   un-forked, to see the real abort.
11. **When a new shader fails conversion**, the fix is almost always a new/extended SPIR-V
    preprocessing pass or a SPIRV-Cross patch (`thirdparty/spirv-cross-wgsl/patches/`, never upstreamed), not a
    WGSL text rewrite. It was a Tint patch before §4.36.

**Merges and upstream**

12. **On a large merge, a clean conflict list proves nothing.** Five breaks in fork-touched shared
    code produced *no conflict at all*, because the fork's lines and 4.8's change sat in different
    places in the same file: a removed helper (`get_compressed_image_format_pixel_rshift`), a moved
    header, a deleted static member, a dropped function parameter, a duplicated local declaration.
    Each was found by a build or a grep, never by git. **After the next sync, grep for every symbol
    upstream deleted.**

**Reading code vs measuring it**

13. **`library_godot_webrtc.js`'s JS fallback values are unreachable dead code**, because `get_prop`
    falls back only on `undefined` while browsers report unset channel properties as `null`, which
    crosses into C++ as `0`. Reading that file predicts behaviour badly; measure instead. Three WebRTC
    findings were written down wrong from exactly this.
14. **A partial fingerprint is worse than none.** A summary of *some* fields matched byte-for-byte on
    both sides while the hashes differed, which reads as proof of sameness. When identity is the
    question, decompose every field the hash covers, or print the thing itself.
15. **When the producer of a thing cannot be enumerated reliably, enumerate the things.** Five fixes
    targeted *where materials come from*; four changed nothing. Baking every version the engine had
    already built closed it immediately.

**Verification that looks sufficient and is not**

16. **"Text appears" cannot catch a colour bug**: white text is indistinguishable from text whose
    modulate was dropped. Use a non-white fill or a contrasting outline. A change shipped on exactly
    this evidence and made all text white.
17. **A log line that misdescribes a deliberate, unconditional conversion as a hardware shortfall
    will cost someone an investigation**: it did twice, for `LumAlpha8` and then `RGB8`, from the
    same function. If the driver always does something, the message must say why.
18. **Compile-check the disabled configuration.** `text_server_fb` is off by default here, so a change
    to it ships uncompiled without `module_text_server_fb_enabled=yes`.
19. **Emscripten-only driver files can be compile-checked in ~2 s** by naming the object file as the
    scons target: the name must carry the full variant suffix (e.g.
    `….wasm32.nothreads.o`). No full web build needed.
20. **`wgsl_precompiled.gen.h` used to depend only on `wgsl_precompile.py`** (fixed 2026-10-16). A change to a
    preprocessing pass or an engine `.glsl` rebuilt the converter tool and the runtime path, but the precompiled engine
    shaders kept the old WGSL: the header was a day old after a pass change, with nothing saying so. `drivers/webgpu/SCsub`
    now lists the pass sources and `servers/rendering/renderer_rd/shaders/**/*.glsl`, and since 2026-10-17 (§4.22) a
    fingerprint `Value` over every vendored converter/SPIRV-Tools/CLI source (today SPIRV-Cross and `wgsl_cli`),
    `bin/wgsl_convert_cli` itself and glslang's version, so a converter patch re-bakes on its own (since 2026-10-25
    the FSR 1/2 shader sources under `thirdparty/amd-fsr{,2}` too: an amd-fsr2 patch alone left the table stale); `./build-linux.sh --force-shader-rebake` deletes the header
    when you want to be certain. Check with `ls -la drivers/webgpu/wgsl_precompiled.gen.h` and the
    `[WGSL Precompile] Results:` line in the build log.
21. **The browser main thread cannot wait, and a worker must not re-schedule itself with a timer** (§2.5, 2026-10-16). A
    blocking wait on the web main thread (`CommandQueueMT::sync()`, any `push_and_sync`) is an Emscripten busy-spin that
    counts as main-thread time: the first render-thread build was *slower* (47% busy, 1.8 ms/frame in
    `_emscripten_get_now`). Wait with `Atomics.waitAsync` and return to the event loop instead. And on the worker,
    `emscripten_async_call(f, 0)` is `setTimeout(0)`, which Chrome clamps to 4 ms once timers nest five deep: the render
    thread's wake latency rose to 4 ms per frame; a `MessageChannel` message yields without the clamp. Diagnose a "hang" with
    `Debugger.pause` over raw CDP on every target (page + workers): a page stuck for seconds was the main thread spinning
    in `sync()` while the render thread translated shaders, not a deadlock. The debugger stack showed it.
22. **Every test server in this repo sends COOP/COEP, so a non-isolated page is never tested** (2026-10-16). The scene
    smoketest, the perf tools and the scratch profilers all serve with `Cross-Origin-Opener-Policy`/`Cross-Origin-Embedder-Policy`
    set, so `SharedArrayBuffer` always exists. A plain `python3 -m http.server` does not send them, which is how a `threads=no`
    export is usually hosted, and there `SharedArrayBuffer` is **undefined**, not just unavailable. PR #123996 (cherry-picked
    `16a69c7728`) did `HEAPF32.buffer instanceof SharedArrayBuffer` in `godot_audio_sample_register_stream`, which throws a
    `ReferenceError` on the first sample stream, the engine never leaves "Rendering first frame..." and the main thread sits
    idle: 21/21 smoketest scenes passed around it. Guarded with `typeof SharedArrayBuffer !== 'undefined'`; when testing a
    `threads=no` export, serve it at least once without the headers.
23. **A WebGPU-only workaround written unconditionally into shared RD code breaks every other driver** (2026-10-16).
    `blit.glsl` ended in a bare `color.a = 1.0;`, added by `f1f47af795` because Chrome composites a canvas with alpha < 1 as
    transparent even under `CompositeAlphaMode_Opaque`. That shader has four pipeline variants and only
    `BLIT_MODE_NORMAL_ALPHA` blends, so forcing alpha to 1 destroyed the blend *weight*: `main/splash.png` is 800x600 with a
    *transparent black* surround (452129 of 480000 px at `rgba(0,0,0,0)`), which then composited as an opaque black rectangle
    over the grey clear colour on the **native editor** boot splash. For seven months, in a path no WebGPU test covers.
    Fixed by gating the line on a `USE_ALPHA_BLEND` define given to that one variant, and keeping the swapchain opaque with
    `src_alpha = ZERO, dst_alpha = ONE` on the splash pipeline instead. `drivers/webgpu/` is compiled out of native builds,
    but `servers/rendering/` and its `*.glsl` are not: a driver quirk handled there needs a define, a variant or an
    `api_trait_get()`, never a bare statement. To check a boot splash, note the window is unpainted in an
    `import -window root` capture: grab it by id (`xdotool search --name '^Godot$'`) and sample pixels inside vs. outside
    the centred 800x600 rect; `application/boot_splash/minimum_display_time` holds it up long enough.
24. **Two SCons runs in one tree poison each other, and the damage outlives both** (2026-10-16). The shared
    `.sconsign5.dblite` is the known reason; the quieter one is generated headers whose content depends on the build
    options: `modules/modules_enabled.gen.h` differs by `debug_features` (`objectdb_profiler` is debug-only). A
    release-variant timing probe interleaved with a `template_debug` build compiled
    `register_module_types.gen.web.template_release.*.o` against the debug header while sconsign recorded the release
    one; the release link then failed on `initialize_objectdb_profiler_module` and the object was "up to date" on every
    later run. Same mechanism as Task 9.5 Round 15. `pgrep -ax scons` before any build, including a no-op one. To
    recover, delete every object whose source includes the header and was compiled in the overlap window (95 across 7
    variants that night, see §4.22); touching the header does not help, because sconsign already holds the right
    signature for it. **Half of this is fixed since §4.25**: the option-dependent generated sources now live under
    `gen/<variant>/`, one copy per build, so no run can see another's. The shared `.sconsign5.dblite` remains, and an
    overlap can still lose a run's recorded signatures (wasted recompiles, not wrong objects), so still check
    `pgrep -ax scons` first.
25. **The compiler's path is an implicit dependency of every object, so a build-speed knob can cost a full rebuild**
    (2026-10-17). SCons records the resolved executable (`/usr/bin/g++` vs a ccache masquerade directory's `g++`) in
    each object's signature, and `c_compiler_launcher` changes the command string, which is signed too. Turning ccache
    on recompiles all 11 `build-linux.sh` variants once, and turning it off again does too. Since §4.26 ccache is on by
    default and `--no-ccache` keeps the masquerade on `PATH` (setting `CCACHE_DISABLE=1` instead of removing it), so
    the signed path no longer depends on the flag and toggling is free; only the first default-on run pays. **Measured 2026-10-17**: 2791 of 3146 objects in one web variant, which reads as "something corrupted the
    tree" and sends you hunting generated headers (it is not them: alternating platforms costs 30 objects before
    §4.25 and 0 after). `ccache -s` showing a full variant's worth of calls at a 0% hit rate is the tell. Masquerading `emcc` breaks `platform/web/detect.py` (`WhereIs("emcc")` + realpath locate the sysroot and
    JS libraries), so only `em++` and the native compilers are shadowed. Related measurement trap: a 4–8 minute editor
    "link" was never the linker (ld.bfd ~6 s, mold ~2 s with `debug_symbols=no`) but a recompile contending with
    another build; time a pure relink (move the binary away, `scons` again) before blaming ld.
26. **"Tint is slow" was never true of the export bake: the cost was one serialized `fork()` per stage** (2026-10-17).
    `bake_wgsl_via_subprocess()` spawned `tint_convert_cli` once per shader stage behind a process-wide mutex that
    existed for fork-safety (`OS::execute()` runs engine code in the child before `exec`), so 1,447 spawns ran one
    after another on a 24-core machine: 24 of a 27 s export at a mean of 17 ms each, while the conversion itself
    was a few ms. Measure the subprocess chain (wrap the tool in a timing script, count calls) before touching the
    converter. The fix was structural (§4.23): batch the stages, spawn with `posix_spawn()`, which runs none of this
    process's code in the child and needs no lock. Related: a template that predates the separate shader pack loads
    the game with **no** shader cache at all (no mismatch warning, just `baked: 0` and a slow start) and the
    exporter now warns about it; the same-commit rule in §1 covers it.
27. **A red line in a web export's console says nothing about severity, and not every line is ours** (2026-10-17).
    Until `d937802c50` the web platform had no warning channel at all: `OS` wrote warnings and errors alike to
    stderr, Emscripten routed stderr through `Module.printErr`, and every shell logged that with `console.error()`,
    wasm backtrace attached. So a one-time `WARN_PRINT` about an asynchronous readback -- the documented, correct
    behaviour of this backend -- looked exactly like a crash, and a user reasonably reported it as one. Warnings now
    go to `console.warn` through `WebLogger` (§4.28); if you are reading a console from an older build, **the colour
    is not evidence** -- match the text against the source before concluding anything. Two further lines in that
    class: an uncaught `WrongDocumentError` from `requestPointerLock()`, which was a missing `.catch()` and not a
    capture failure, and `WebSocket connection to 'ws://127.0.0.1:6007/' failed`, which is **Chrome's own**
    network-stack log for an unreachable one-click debug host -- not suppressible, not re-levelable, and absent from
    a plain export. To see an export's verbose output, add `--verbose` to `GODOT_CONFIG['args']` in the exported HTML.
28. **A "feature works" delta says nothing about parity; four broken features passed the matrix for weeks** (2026-10-17).
    The Forward+ matrix asked only "does the frame change when the feature is toggled". SDFGI (25× off native while
    the camera moved), volumetric fog's shadows, omni cube shadows (forced to dual-paraboloid by a trait) and every
    `DEPTH_TEXTURE` read all changed the frame, so all passed. Compare against native: `run_forward_plus.mjs --parity`
    (§4.29). And a native reference is only a reference if both sides render the same frame: native with a 4-frame
    settle had not converged its radiance, web captures landed a frame or two late, one arm's resource changes leaked
    into the next, and `Texture2D.get_image()` returns an empty image at runtime on web. The fixture now runs both
    sides at a fixed 60 fps, settles 240 frames, freezes the captured frame (particles paused, render loop stopped
    after `frame_post_draw`), snapshots and restores every scene resource between arms, and builds its mip textures
    at load. When the fixture changes, re-derive every `minDelta` from the native deltas: the old ones carried the
    leaks (`glow_map` was calibrated at 20.8; its real delta, native and web alike, is 2.12).
29. **A depth texture in a float-sampled slot reads 0, silently** (2026-10-17). WGSL splits what GLSL calls
    `texture2D` into `texture_2d<f32>` and `texture_depth_2d`; a depth-format view bound to the former is a
    validation error, so the driver binds a blank fallback instead. Whether a GLSL texture becomes a depth texture
    is decided by `_reclassify_single_component_depth_textures()`, a **name and usage heuristic**, so any reader the
    heuristic misses sees an empty texture with no error. That was `DEPTH_TEXTURE`, refraction and proximity fade
    (`copy.glsl`'s depth copy), volumetric fog's shadow atlases, and `cube_to_dp`'s source. A depth binding now has a
    depth-ish name in the shader (`*_depth*`) and the driver `print_verbose`s every depth view it has to replace;
    run with `--verbose` when anything reads as "too bright/too dark only on web".
30. **Chrome's per-stage limits are exactly what Forward+ needs, so texture arrays cannot all expand** (2026-10-17).
    On the RTX 4080, Chrome reports `maxSampledTexturesPerShaderStage` 48 and storage textures 8, and 48 is the
    Forward+ threshold itself (CLAUDE.md). `expand_binding_arrays()` therefore gives each stage a budget (16 sampled
    by default, the whole 48 only for a module that already declares more than 16; storage 4/8) and leaves the
    remainder collapsed, with a one-time warning naming the binding. Do not "fix" a collapsed array by raising the
    budget without counting the stage's other textures: going past the adapter limit fails pipeline creation outright.
31. **`texture-formats-tier1` makes 16-bit unorm/snorm sampleable but not filterable** (2026-10-17). Enabling
    `R16_UNORM`/`RG16_UNORM`/... looks free and lets FSR2 drop its snorm→half conversion, then every linear sampler on
    them is a validation error (`unfilterable-float` vs a filtering sampler). Reverted; the formats stay unsupported
    and the engine's fallbacks apply. FSR2's conversion now runs only when the device lacks `R16_SNORM`.
32. **Sample playback is a second mixer, and nothing listened to it** (2026-10-18). On web every
    `AudioStreamPlayer` defaults to Sample playback (`default_playback_type.web`), which skips `AudioServer`'s mixer
    and hands the sound to Web Audio, so every rule `AudioServer::_mix_step()` applies has to be re-implemented in
    `library_godot_audio.js`, and none of it was tested: surround gains were one channel off, ping-pong and backward
    loops played forward, a send to an earlier bus did not fall back to Master, `move_bus` used the wrong index,
    solo honoured mute, volumes stepped (clicks) instead of ramping, and `set_bus_layout()` resolved sends against
    freed buses. `webgpu_tests/web_audio/run_tests.mjs` now renders the driver in an `OfflineAudioContext` against
    JS ports of the native code (§4.30). Two follow-ons: **headless native is no timing reference** (the dummy
    driver's playback positions wander by ~100 ms run to run, so `run_e2e.mjs` checks numbers against what native
    playback does by definition; and **a per-frame "unchanged" cache belongs on the C++ side**) caching in JS still
    paid the string marshalling and the call (0.029 ms/frame) that a C++ compare avoids (0.002).
33. **A headless editor cannot be driven through its UI** (2026-10-18). `--headless` gives the editor's root viewport
    a 2x2 size, so every pushed mouse event lands outside it: a drag-and-drop test drops nothing and every check
    "fails". Including drops that have always worked, which is the tell. Run UI-driving editor tests windowed under
    Xvfb (`xvfb-run -a -s "-screen 0 1920x1080x24" ... --editor --rendering-driver opengl3`), as `tests/editor_drop`
    does. Two more from the same test: a modal dialog left open (Project Settings) swallows the main window's input,
    and after an edit the inspector rebuilds, so a control found before it may already be queued for deletion.
34. **A resource setter that does not emit `changed` hides the edit from anything that caches the resource**
    (2026-10-18). The web sample driver renders a stream once, on its first play; `AudioStreamOggVorbis::set_loop()`
    and most WAV/MP3 setters emitted nothing, so turning `loop` off at runtime left the cached sample looping forever
    and `finished` never fired. Natively nothing caches, so nothing showed it. The setters now emit `changed` and the
    driver re-renders on the next start (§4.30's follow-up).
35. **A module's test headers do not see the module's defines** (2026-10-18). `tests/test_main.cpp` includes
    `modules/*/tests/test_*.h` without the `CPPDEFINES` the module's own `SCsub` adds, so `#ifdef
    GDSCRIPT_BRACES_ENABLED` in a GDScript test header is always false there: a whole test case compiled to nothing and
    reported 0 test cases, looking like a filter typo. Check at run time instead
    (`GDScriptFormatter::get_braces_grammar_version()`), and declare members a test touches unconditionally.
36. **The GDScript tokenizer reports positions past the end for a token that ends the file without a line break**
    (2026-10-18). The last token's end column is past the text, and the synthetic `NEWLINE` after it starts on a line
    that does not exist. Code that turned (line, column) into offsets clamped the line and got offset 0 back, which
    sent the ternary rewriter into an endless loop (a crash) and made the formatter reject such files. Any new
    position-to-offset helper must map a line past the last to the end of the text; the fuzzer
    (`test_gdscript_braces_fuzz.h`) found both.
37. **A cheap WebGPU call can still be an expensive one -- on the other process** (2026-10-20). Every startup tool
    measured the page's main thread, where `createShaderModule` and `create*Pipeline` cost microseconds, and so §2.4 sat
    "effectively done" with ~1 s unexplained. Chrome does the actual work on the GPU process's main thread, which also
    produces the page's frames, and the startup steps wait for a frame: 5.9 s of compute pipeline compilation hid there
    as page-side idle time. Look at `CrGpuMain` (`startup_phases/gpu_process_trace.mjs`) before calling a stall CPU-bound.
38. **A commit between building the editor and the template unbakes every A/B** (2026-10-20). Shader cache keys mix in
    `GODOT_VERSION_HASH`, which is the git HEAD at build time, so committing between two builds makes the second one miss
    the whole baked cache (`baked: 0`) and an A/B "measures" Tint. For a before/after of a driver change, build the editor
    and both templates at one HEAD (apply/revert the change as a working-tree diff), export once, and swap only
    `index.wasm`/`index.js` between runs. The converter A/B of §4.36 hit the same thing from the other side: a
    template built from another commit than the editor that bakes for it loads `baked: 0`, so build every A/B
    template from a detached worktree at the editor's exact commit.
39. **A software adapter runs Forward Mobile, so a Forward+ startup cannot be measured there as-is** (2026-10-20).
    swiftshader reports 16 sampled textures per stage. To exercise Forward+'s shader loading and pipeline creation in a
    GPU-less container, build a scratch template with the `textures_per_stage < 48` fallback in
    `RendererCompositorRD::initialize()` lowered to 16 (never commit it): shader loading, caching and timing are real,
    but draws whose pipelines exceed the adapter's limit fail, so it says nothing about the image.
40. **A shader whose variants are chosen from a capability at construction is invisible to the baker** (2026-10-20).
    The baker bakes the versions that exist in the editor, flavored by the target's `has_feature()` answers only where
    a subsystem recomputes its defines through `ShaderRD::add_general_defines_refresh_callback()`. A constructor that
    reads a capability or a limit once -- `FSR::FSR()`'s half-float variant text, `CopyEffects` creating raster octmap
    shaders only below six storage images -- produces the editor's flavour or nothing, and the export misses it at
    load (`translated` > 0, "Shader cache miss" in `--verbose`). Register a refresh callback that recomputes the text,
    or creates the target's versions, whenever a new effect makes such a choice.
41. **`actions/upload-artifact` drops Unix permissions, so a released editor uploaded as loose files cannot start**
    (2026-10-20). Every Linux and macOS editor release up to v1.5 shipped `Godot`/`godot.linuxbsd.editor.x86_64` and
    `tint_convert_cli` as `-rw-r--r--` (`zipinfo` on the release zip shows it): macOS will not open such a `.app`, and
    the `chmod +x` in linux_builds.yml happened before the upload that discarded it. The binaries themselves were fine
    (universal, ad-hoc signed with the hardened runtime). Editors are now zipped on the build runner
    (`.github/actions/package-editor`, `ditto` on macOS) and the release copies that zip instead of re-zipping the
    downloaded files; the action also unpacks the zip and starts the editor from it, so the next loss fails the build.
42. **`local_ci.sh` stopped at the first test that did not pass, with no summary** (2026-10-20). Under
    `set -euo pipefail`, `run_test()`'s `output=$(cd "$dir" && "${cmd[@]}" 2>&1)` ended the script on any non-zero
    exit, before `status=$?` was read, so its SKIP (2) and FAIL (1) branches never ran: a run without
    `WEBGPU_REAL_GPU=1` died silently at the fog-smoothness SKIP, and a real failure would have looked the same. It
    now captures the status with `|| status=$?`. If a run ends without its results table, that is what happened.
43. **A Playwright Chrome launch without `headless: false` runs headless, which on this machine cannot present WebGPU**
    (2026-10-20). Playwright defaults to headless; there Chrome gets only the swiftshader fallback adapter (16 sampled
    textures, so the Mobile renderer) and loses the device at the first canvas present (GPU process: "Could not find
    SharedImageBackingFactory ... WebgpuSwapChainTexture"). A test then fails only if its first frame lands inside its
    window, so any change to startup time moves the failure in or out -- `webrtc_parity` bisected cleanly to an
    innocent commit that made startup faster. Set `headless` explicitly in every launch, and log the adapter
    (`adapter.info`, `isFallbackAdapter`) before trusting a "real GPU" run.
44. **A project without a `rendering_method.web` override exported for WebGL, whatever its renderer** (2026-10-20,
    fixed). The override defaulted to `gl_compatibility`, so a Forward+ project that never set it ran Compatibility on
    the web; with a WebGPU-only template (`opengl3=no`) that is a black canvas with no renderer line in the console,
    while the main loop still ticks at 60 Hz -- it read as "57 fps, rig costs nothing". The default now follows
    `rendering/renderer/rendering_method` (`main/main.cpp`): Forward+ and Mobile projects get WebGPU, Compatibility
    projects keep WebGL. A template built before the change still defaults to Compatibility, so rebuild templates.
45. **The baker's variant pruning never saw imported scenes** (2026-10-20, fixed). Its scan for features that need
    Forward+'s advanced group (`SSS_STRENGTH`, `subsurf_scatter_enabled`, ...) skips hidden folders, and every
    importer's output lives in `.godot/imported`. A glTF/FBX/MetaHuman material with subsurface scattering therefore
    got its advanced variants pruned, and the browser compiled them with Tint: 360 scene shaders, the page frozen for
    over 45 s. `_compute_unmet_group_requirements` now also scans the imported files path.
46. **The export cache kept shipping a reimported file's previous output** (2026-10-20, fixed). `.godot/exported` is
    keyed by the source file's mtime, else its md5 plus its `.import` file's; a reimport with unchanged options (an
    importer improved by an engine update, a deleted import cache) changes neither, so the export reused the old
    customised scene and its stale baked shaders (46 translated in the browser). The key now includes the import's
    own `.md5` file (`_export_cache_md5()` in `editor_export_platform.cpp`).
47. **The scene importer overwrote what a format importer set on `ImporterMeshInstance3D`** (2026-10-20, fixed). It
    fills every per-node option with its default and then applies them, so the MetaHuman importer's LOD visibility
    ranges (and any cast-shadow or layer choice) came out as 0..0. Those defaults now come from the node itself
    (`_post_fix_node` in `resource_importer_scene.cpp`); a user's per-node setting still wins.
48. **A MetaHuman manifest's per-mesh material list is wrong from LOD 3 down** (2026-10-20). `dna_geometry[].meshes`
    repeats LOD 0's nine material slots for every LOD, but the DNA drops saliva and cartilage from LOD 3, so from there
    every mesh gets its neighbour's material and `eyeLeft_lod3` was hidden as saliva. Match materials by the DNA mesh
    name instead (`eyeLeft_lod3_mesh` -> slot `eyeLeft_shader_shader`); the geometry JSON's own names are right.
49. **A material's usage defines came out in a different order in the editor and the template** (2026-10-20, fixed).
    `ShaderCompiler` appends `UV_USED`, `UV2_USED`, ... in the order it first meets each built-in, and the two
    disagreed on that order for the groom strand shader. The shader cache key hashes the list, so the browser asked
    for a version the export never wrote: 40 stages translated by Tint at load, `translatedShaders` naming only
    `SceneForwardClusteredShaderRD` groups. The tell is in a `--verbose` run (`GODOT_CONFIG['args']`):
    "Shader cache miss for ..." with a `^ version is:` fingerprint. Compare its define list with the export's
    `--verbose` "Shader baker: baking ..." fingerprints. The defines are now sorted at the end of compilation.
50. **`PROJECTION_MATRIX[1][1]` can be negative** (2026-10-20). Godot's projection may flip Y, so pixel-size math
    must use `abs()`. Without it the strands' "at least 2 px" clamp was silently off: binary stipple brows at
    portrait distance.
51. **Camera-facing geometry in a shadow pass faces the light's camera** (2026-10-20). With a pixel-width clamp
    computed from that camera (far, huge shadow atlas), strands became giant shadow casters that darkened the whole
    lower face. Branch on `IN_SHADOW_PASS`: face `INV_VIEW_MATRIX[2]`, use the true width.
52. **A Verlet hair solver's rest sag depends on its step size** (2026-10-20). Gravity enters as step², while the
    shape constraint acts per step. A rest pose settled at 1/120 s drifted 1 cm when the frames came at another
    rate. Simulate at a fixed step with an accumulator.
53. **On GitHub's runners the Firefox smoketest never ran the engine** (2026-10-21, fixed). Headless Firefox with no
    display cannot read the GPU, so it blocklists WebGPU ("WebGPU is disabled by blocklist"). `gfx.webgpu.force-enabled`
    and `gfx.webgpu.ignore-blocklist` do not override that, so `requestAdapter()` returned null and no scene started.
    The 20 scenes without required logs "passed" with zero errors; only `demo_compute_heightmap`, `audio_parity` and
    `braced_gdscript` failed, and only for want of their pass line, which kept 🧪 WebGPU Tests red on PR #19.
    The fix: the Firefox steps run under `xvfb-run` (lavapipe then gives a fallback adapter), and `run_scenes.mjs` now
    fails any scene whose engine never prints its banner. Reproduce locally with
    `env -u DISPLAY VK_ICD_FILENAMES=.../lvp_icd.json`. Separately, `click_to_start` clicked once, which could land
    before Godot listened for it (`audio_parity`'s intermittent Chrome failures): it now clicks every 2 s until the
    checks are in.
54. **`PrimitiveMesh::surface_get_arrays()` read the mesh back off the GPU, so on web it returned zeros**
    (2026-10-21, fixed). A `CapsuleMesh` handed to a GDExtension collider (TressFX-Godot's `TressFXCollisionMesh`)
    failed in a web export with `mesh has no extent`: its own `verts.is_empty()` check had passed, so the arrays came
    back the right *size* with every vertex at the origin. `PrimitiveMesh` threw away the arrays it generated in
    `_update()` and re-read them through `RenderingServer::mesh_surface_get_arrays()`; on WebGPU a readback is
    asynchronous, and a first one returns the zero-filled shadow buffer (`RenderingDeviceDriverWebGPU::buffer_map()`,
    documented in §2.13: it is `print_verbose`, so nothing in the console connects the zeros to the readback unless
    the export runs with `--verbose`). The fix is `_build_mesh_arrays()`, shared by `_update()` and
    `surface_get_arrays()`: the arrays are rebuilt on the CPU from `_create_mesh_array()`, which is correct on every
    backend, drops a pointless GPU round trip, and no longer loses the quantization the vertex format applies. The
    general lesson: **any driver-agnostic engine code that reads a GPU resource back synchronously is wrong on
    WebGPU**. If the data was on the CPU a moment earlier, recompute it instead. Worth sweeping for other callers.

55. **A WebGPU texture view cannot swizzle, and the driver drops a swizzle silently** (2026-10-25). `RD::texture_create_shared()`
    with a `TextureView` whose `swizzle_*` is not identity creates a plain view: WebGPU has no component swizzle, and
    `RenderingDeviceDriverWebGPU` stores the swizzle without applying it ("WebGPU has no texture component swizzle").
    No error, no warning. FSR2's reactive mask was such a view (`get_internal_texture_reactive()`, alpha broadcast to
    RGBA), so FSR2 read the scene's red channel as reactivity, every lit pixel was reactive, and the output was soft:
    0.55 from native, Laplacian sharpness 0.83× native, which had been accepted as "FSR2 is a little softer on web".
    amd-fsr2 patch 0005 reads `.a` itself; sharpness is now 1.000× native. Anything that relies on a swizzled view needs
    the swizzle in the shader (§2.43 audits the rest). Metal honours swizzles, so `get_internal_texture_reactive()` stays
    for MetalFX.
56. **A parity capture must land on a fixed temporal-jitter phase, and FSR2 at scale 0.5 has 32 of them** (2026-10-25).
    Volumetric fog (Halton, `frame % 16`), TAA and FSR2 jitter by frame number, and a settled temporal effect still
    differs by phase: native Vulkan measures 0.045–0.082 against itself one or two phases apart. The Forward+ fixture's
    capture phase depended on whether the harness's first hash change landed in boot frame 1 or 2; baked exports boot
    fast enough to straddle it, so fog "flipped between two exact states" (0.046 / 0.082) and was reported as a race in
    the baked path. `fp_scene.gd` now aligns every capture to phase 0 (`--fp-phase=N` to triage, `[FP] FRAME n (phase p)`
    logged). The period is `JITTER_PERIOD` 32, not 16: FSR2's phase count is `8 / scale²`, so aligning mod 16 left the
    FSR2 arm on one of two phases at random. Lesson: when a result takes exactly two values, print the frame number first.
    Native `--reference` directories saved before this are invalid.
57. **A stale `export_baked/` gives false parity FAILs** (2026-10-25). `run_forward_plus.mjs --baked` reads
    `forward_plus/export_baked/`, which only `BAKE=1 ./export.sh` refreshes; a plain `./export.sh` after a rebuild leaves
    it hours old. A lead run failed FSR2 (0.578) and volumetric fog (0.071) that way, on a tree that passes. The harness
    now refuses an export older than its template, the editor or `fp_scene.gd` (`--allow-stale-export` overrides).
58. **Mali-G615 / Chrome 155 ran a WGSL `for (var i = -3; i <= 3; i++)` zero times** (2026-10-25, cost ~2 h).
    Volumetric fog's filter pass lost its density on the Razr 60 only (12.6 from native); the same loop written as
    `loop`/`while`, or counted from 0, is correct, and desktop shows nothing. SPIRV-Cross emitted `for` where Tint never
    had; patch 0019 makes it emit only `loop { if (!c) { break; } ... }`. A phone-only look bug is bisected on device by
    swapping single modules' WGSL (`phone_bench.mjs --swap-wgsl`), not by reading the WGSL.
59. **A `fetch(..., { keepalive: true })` body is capped at 64 KB** (2026-10-25). Above it the fetch rejects (silently
    if the rejection is caught) so a page script that reported its frames that way lost every frame. `phone_bench.mjs`
    sets `keepalive` only below 60 KB.
60. **Firefox hides `GPUAdapterInfo`** (2026-10-25). vendor and architecture are empty, so a Firefox number cannot prove
    from inside the page that it ran on the real GPU (trap 1, trap 43). `perf_guard/frame_time.mjs` logs the browser's
    row in `nvidia-smi`'s process table instead (C+G, ~1.6 GB). Firefox does expose `timestamp-query`, so
    `gpu_time.mjs --browser firefox` works. Linux Firefox also needs wgpu pinned to Vulkan
    (`scene_smoketest/firefox_prefs.mjs`, `dom.webgpu.wgpu-backend`).
61. **An editor built before the converter rename cannot bake** (2026-10-25). The editor runs `wgsl_convert_cli` from its
    own directory (`wgsl_bake_subprocess.cpp`); an editor from before work/9 looks for `tint_convert_cli`, and a new
    editor beside only a stale `tint_convert_cli` finds nothing either. The export warns once ("not found next to the
    editor executable") and ships every shader unbaked: it works, and loads slowly (`baked: 0`). Rebuild editor, tool
    and templates together, and update anything that copies the tool by name (CI artifacts, older scripts).
62. **`git -C <repo> worktree add <relative path>` resolves the path against `<repo>`, not the shell's directory**
    (2026-10-25). A worker briefly created its worktree *inside* the lead's checkout that way. Always pass an absolute
    path.
63. **Chrome refuses fullscreen requested on a touch press** (2026-10-25). `requestFullscreen()` needs user activation,
    and a touch gives it on `touchend`, not `touchstart`. Godot delivers `InputEventScreenTouch` with `pressed = true`
    from touchstart, so `window_set_mode(WINDOW_MODE_FULLSCREEN)` on a press fails silently on the first tap and "works"
    on the second (the first tap's activation is still live). Request it on the release; the export's own
    `html/fullscreen_on_first_tap` does (§4.37).
64. **A scan of generated WGSL that finds nothing does not fail** (2026-10-25). The driver reads binding facts out of the
    converter's text; when the text's shape changes, the scan just misses and the binding silently gets a default.
    SPIRV-Cross keeps a sampled texture in `let _27 = textureLoad(depth_tex, ...)` and swizzles at each use, where Tint
    swizzled the call, so the depth reclassifier would have left SSR's `source_depth` a float texture with the blank
    fallback (trap 29): the kind of bug only the parity matrix finds by eye. Every such read now goes through
    `wgsl_text_scan.{h,cpp}` (structural, with cases in `webgpu_tests/wgsl_text_scan/cases/`), checked against
    `scan_reference.txt` for every engine variant.
65. **SPIRV-Tools' optimizer asserts on invalid SPIR-V, and a structural pre-check is not enough** (2026-10-25, cost about
    an hour). Ids, function references and block terminators look like all the IR loader needs, and a scan for them
    stopped the first three fuzzer asserts; the fuzzer then found AggressiveDCE asserting on an `OpLoad` from a
    non-pointer, and `expand_binding_arrays` getting result id 0 once the id bound neared IRContext's 0x3FFFFF limit
    (`TakeNextId()` returns 0, unchecked). Only the validator rules out type errors: `run_pipeline()` validates untrusted
    input; `check_ir_preconditions()` is only a guard against our own passes' bugs. The fuzzers had been blind too (linked against uninstrumented pass objects, ~200 coverage edges instead of ~5,000) so a clean fuzz run said nothing
    until §4.36.
66. **With the frame-rate limit lifted, Chrome lets a WebGPU page queue GPU work faster than the GPU finishes it**
    (2026-10-26, cost a full benchmark run). rAF keeps firing while the GPU falls behind, so a window's frame time reads
    too fast as the queue grows (load-ramp fill "carried" 2x native Vulkan's layers), and the backlog then slows every
    later window to ~150 ms whatever the load is, into the next scene on the same page (it looked like a 100x "cliff at
    32 spheres"). A GPU-bound WebGPU measurement with `--disable-frame-rate-limit` must bound frames in flight:
    `benchmark/ramp_browser.mjs` gates each rAF on the `onSubmittedWorkDone()` of the frame before last (2 in flight, as
    native Vulkan). Paced, fill read 0.67x native. WebGL is throttled by the browser and needs nothing. Also: one scene
    per page load, and treat a lost device as the end of the run (a lost device "renders" at 0.2 ms a frame).
67. **`OS.get_static_memory_usage()` is 0 in release web templates** (2026-10-26): memory tracking is a debug-build
    feature, so a script budgeting against the 2 GB web heap sees nothing until `alloc_static` fails ("Parameter
    \"mem\" is null") and the page dies. Read the heap size from the page (`WebAssembly.Memory.buffer.byteLength`;
    `ramp_browser.mjs` captures the instance's memory export and `ramp.gd` reads it through `JavaScriptBridge`).

68. **A shader cache left in the parity fixture by another engine build changes the native reference** (2026-10-26, cost
about an hour). After a rebuild, `--parity` failed SDFGI by 7.05 in Chrome, unbaked and baked, while the web frame
was within 0.03 of what native had rendered the day before. The native editor was reusing
`fp_check/.godot/shader_cache` from an earlier build: five pipelines failed ("Mismatch fragment shader output mask (1)
and framebuffer colour output mask (0)") and native SDFGI picked up extra bounce light. Moving the cache aside gave 0 errors
and SDFGI 0.027 again. `run_forward_plus.mjs` now deletes that cache before rendering the reference. Lesson: when a parity
arm fails, compare the web frame with an older *native* frame first; the reference can be the side that moved.

69. **In a `threads=no` build `Thread::start()` does nothing, silently** (2026-10-26). `core/os/thread.h`'s no-threads
`Thread` is a stub: `start()` returns at once and `is_started()` stays false, so code that hands work to a `Thread`
and polls for it never runs that work. The raycast module's occlusion culler committed its Embree scene that way,
so a nothreads web template with the module raycast every frame against nothing and culled nothing, with no error
(§2.45). Any `Thread` in code that can run in a nothreads template needs a synchronous `#ifndef THREADS_ENABLED` path;
`WorkerThreadPool` is fine (it runs tasks inline).

70. **One NaN pixel becomes a black bokeh shape (NaN × 0 = NaN)** (2026-10-26, §4.41). The bokeh DOF weights every tap
with `mix(center, sample, m)`; with `m == 0` a NaN sample still poisons the sum, so a single non-finite pixel blanks
everything within the blur radius in the bokeh's shape (hexagon by default; 32 px with physical transitions). When a
black shape appears, look for one NaN pixel first, and find it with a **read-back**, not a shader probe: a probe
rewrites the expression that made the NaN, and a blended marker is buried by the layers drawn after it (92 lash layers
at the pixel here). What worked: a `CompositorEffect` at `POST_TRANSPARENT` that scans the colour image for exponent
bits 0x7f800000 (alpha NaN too ⇒ the material's `ALPHA` was NaN, since blending can only put NaN in alpha from the
source alpha), then the material swapped for one with the same vertex stage and an **additive** fragment that counts
suspect values. Test NaN on the bits, never `isnan()`: compilers may fold it (WGSL explicitly allows that). And
`pow(x, y)` of an interpolated value that is 0 at some vertices needs a clamp: interpolation lands at -1e-9.
Mobile hides the whole class unless the viewport is HDR (its RGB10A2 buffer stores NaN as 0).
Follow-up (§4.44): glow, SSR and auto exposure spread it too, and not always as black. On NVIDIA, `min(NaN, cap)`
returns the cap, so glow turned one NaN pixel into a **bright** blob, and `notEqual(x, x)` is false for a NaN, so
upstream's own SSR sanitise let it through; auto exposure blanked the whole frame. Measure "pixels changed", not only
"pixels black", and test NaN on the exponent bits (`finite_inc.glsl`), which is the only test that held on every path.
A NaN in SSR's input also persists for frames after its source is gone (seen as black bars in a NaN-free reference).

71. **An importer or importer-shader change does not reach a scene that is already imported** (2026-10-26). Godot
reimports a source only when it or its `.import` settings change, and a MetaHuman's `head.dna` never does: the
shaders are baked into the imported scene, so after a fix in `metahuman_shaders.h` or the importer, an existing project
(the user's camera-sim, or `webgpu_tests/metahuman/work/`) keeps rendering with the old shader. `metahuman/run.sh`
failed the new NaN check on a 10-20 import with a fixed editor (7032 NaN pixels) and passed after a fresh one. `run.sh`
now drops `.godot/imported` whenever the editor binary is newer than its last import; a user project needs
**Reimport** on `head.dna` (or `.godot/imported` removed) after such a change.

72. **An RG-compressed normal map samples blue as 0** (2026-10-26, §2.33). Godot imports normal maps as RG (BC5 / RG8)
with swizzle b = ZERO, so a custom shader that reads `.rgb * 2.0 - 1.0` gets z = -1, not the normal's z. Rebuild z from
xy (`sqrt(1 - dot(xy, xy))`), or pass xy to `NORMAL_MAP`, which Godot completes itself. The MetaHuman skin shader had
it (task 25); the cloth shader still does.

73. **The shader baker's capability override reached the editor's own frames** (2026-10-26, user report, §4.43). A
WebGPU export makes `RenderingDevice::has_feature()` answer as WebGPU (no image atomics, no FP16, ...) so the baked
shaders get WebGPU's defines. The override was global and lasted the whole export, and the editor draws frames between
the export's steps (every progress step does). So with FSR 2 on in the project, FSR 2's per-dispatch
`has_feature(SUPPORTS_IMAGE_ATOMIC_32_BIT)` said "no" and bound storage buffers to the editor's image-atomics shaders:
`Shader 'Fsr2ComputeLuminancePyramidPassShaderRD:0' Mismatch uniform type for binding (1), set (1). Expected 'Image',
supplied: 'StorageBuffer'` (and the depth clip, reconstruct and lock passes), every editor frame of the export. **The
log reads like a web runtime failure and is not one**: it sits between the export's "Shader baker:" lines, and the `:N`
after the shader name is the variant, which proves the device: `:1` on the depth clip pass is the FFX_HALF variant,
which only exists on an FP16 device (the Vulkan editor), and `:0` on the luminance pyramid is the image-atomics
variant, which WebGPU never declares. `--export-release` never draws the 3D viewport, which is why no tier caught it.
Fix: the override applies only on a thread inside `RD::ShaderBakeFeatureOverrideScope`, opened by the baker's own
callbacks. Every other per-frame `has_feature()` (fog, GI, VRS, FP16, depth resolve) had the same exposure silently.
Same root, found on the way: **FSR 2 built its variant list from `has_feature()` once, at construction**, so the bake
baked the editor's flavour under cache keys the WebGPU runtime never looks up and dropped 7 stages as unconvertible (a
baked FSR 2 export missed 7 stages in the cache: measured 7 → 0 after the fix). A capability-dependent variant must be
a shader group with `set_group_bake_requirements()` (fog.cpp, fsr2.cpp) or refreshed by
`add_general_defines_refresh_callback()` (fsr.cpp). `webgpu_tests/bake_isolation/run.sh` catches both.

74. **An SCU build compiles only the test folders `scu_builders.py` names** (2026-10-26, §4.46). `tests/SCsub` globs
every `tests/**/*.cpp` into `force_link.gen.h`, but with `scu_build=yes` it compiles only `tests/.scu/*.cpp`, which
`scu_builders.py` generates from a hand-written folder list. A test in a new folder (`tests/editor/project_manager/`,
§4.45) is then referenced and never built: `ld.lld: error: undefined hidden symbol:
ForceLink::force_link_test_engine_update_label()`. Only CI's GCC sanitizer editor builds `scu_build=yes`, an hour into
the run, so every local build and every other CI job passed. A new folder under `tests/` goes into that list
(`"/editor/project_manager"` beside `"/core/variant"`).

75. **Main's static checks run on the merge's whole diff, not only on code** (2026-10-26, §4.46). `static_checks.yml`
runs `prek --from-ref <the previous main>` over every file the merge brings, so a work board's notes, result JSON and
helper scripts (`webgpu_notes/work/`) are checked like engine code: shebang scripts must be executable, ruff targets
Python 3.9 (no backslash inside an f-string expression, which 3.12 allows), codespell wants US spellings, file-format
wants final newlines and no trailing space. #20 failed this in 1m44s and none of its builds ran. Check before a PR
with `pre-commit run --from-ref origin/main --to-ref HEAD`, **with the fixes staged**: pre-commit stashes unstaged
changes and checks the committed text, so an unstaged fix looks as if it did nothing.

76. **An `EM_ASM` body must not name anything of Emscripten's** (2026-10-27, user report). Closure (CI's
`use_closure_compiler=yes`, so every release template) renames the runtime and library objects (`$WebGPU`,
`UTF8ToString`, `stringToNewUTF8`, `_free`, `wasmTable`, `GodotConfig`) and their unquoted properties. A regular
template failed `RenderingContextDriverWebGPU::initialize()` with `M.importJsDevice is not a function`: the EM_ASM got the
renamed object but read `WebGPU["importJsDevice"]` by its old property name. A dlink template's EM_ASM bodies live in
the side module and are `eval`'d at load time, outside the renamed glue: `WebGPU is not defined` without threads,
`stringToNewUTF8 is not defined` (render thread prestart) with them. Local builds skip closure, and `local_ci.sh` only
compiles the dlink template, so no tier caught any of it. Such JavaScript goes in a JS library function, whose `__deps`
are renamed with it (`platform/web/js/libs/library_godot_webgpu.js`: device import, shader stats, the render thread's
device and yield; `godot_js_os_startup_mark()`). An EM_ASM may use `Module['...']`, `globalThis`, browser APIs and its
`$N` arguments. Only the opt-in `WEBGPU_VERBOSE` diagnostics still break the rule.

77. **`CanvasItemMaterial` and `ParticleProcessMaterial` build their shader on an idle frame too** (2026-10-27, user
report). Task 32 made the shader baker call `BaseMaterial3D::flush_changes()` before reading a material's shader, but
the other two classes queue the same way (`register_scene_types.cpp` registers all three as idle callbacks) and were
never flushed. No frame ticks during an export, so a `CanvasItemMaterial` the export loads fresh (a `GPUParticles2D`'s
particle-animation material, say) has no shader yet and nothing is baked for it. The tell is one whole
`CanvasShaderRD` version in `translatedShaders`: `CanvasShaderRD:0`, `:1`, `:2` and `:4` once each, with `:3` and
`:5` as `cached` hits (the `USE_POINT_SIZE` variants compile to the same SPIR-V as 2 and 4). The baker now flushes all
three (`ShaderBakerExportPlugin::_flush_material_changes()`), before its embedded-material snapshot and before each
material lookup. A new class that defers its shader the same way must be added there.

78. **`--fixed-fps N` does not give a constant delta, and a `-s` script's `await process_frame` runs before nodes
process** (2026-10-28, work task 38). With N different from the physics ticks per second the process delta alternates
(144 fps gives ~1/120 and ~1/150). A convergence or timing test must integrate the deltas the node actually used (record
them from a node with a higher `process_priority`), never assume k/N.

79. **A browser test without WebGPU flags or prefs fails in ways that look like engine bugs** (2026-10-28, user report,
work task 42). Chrome needs `--enable-unsafe-webgpu --enable-features=Vulkan --use-vulkan --ignore-gpu-blocklist`
(system Chrome, headed, `--enable-unsafe-swiftshader` ignored); Firefox on Linux has no WebGPU at all without
`webgpu_tests/scene_smoketest/firefox_prefs.mjs`'s `FIREFOX_WEBGPU_PREFS`. A delegated worker launched both without
them. Every launch now goes through those settings and asserts the adapter first (Chrome nvidia/lovelace, not
fallback, 48 sampled textures; Firefox an adapter at all), and the rule is in `webgpu_notes/work/README.md`, which every
worker reads; a worker's prompt repeats it.

80. **An 8-bit capture of a glare source measures the clip, not the glare** (2026-10-28, work task 40). Task 35 measured
halation at radius 1 as 6.82 px against a 3.36 px model from 8-bit sRGB renders: the source disc saturates, so its
apparent width enters the halo fit. HDR captures (RGBA16F 2D, Linear tonemapper) fitted with the model convolved with the
effect-off frame read 3.95 px for the same chain. Measure glare from HDR captures
(`results/40-camera-answers-wave2/tools/analyze_halo.py`).

81. **A build helper that picks "the newest `bin/godot.web.template_debug*.zip`" installs whichever variant was built
last, under whatever name it was given** (2026-10-28, work task 50): `build.sh`, `build-macos.sh` and
`build-windows.ps1` built only the dlink pair and installed it as `web_nothreads_*.zip`, so exports from those templates
used a GDExtension template whether or not the preset asked for one. Spell the scons output name out
(`.wasm32[.nothreads][.dlink].zip`).

82. **A web JS function that both stores and applies a size starves the per-frame "did it change?" check** (2026-10-28,
work task 52). `godot_js_display_desired_size_set()` resized the canvas itself, so `process_events()` saw no change and
nothing that hangs off that check ran: no `size_changed`, the viewport and the WebGPU surface kept the old size. Return
whether it changed and run the same path a browser resize does. Under the render thread the transferred `<canvas>`
element's `width` is stale; read `DisplayServer.window_get_size()` or `GodotDisplayScreen.transferred_size`.

83. **A headless editor export has no shader pack** (2026-10-28, work task 53). `--headless` has no RenderingDevice,
so the export-time WGSL bake is skipped silently: no `<name>.shaders.pck` / `.shaders_extra.bin`, and `shaderPack` /
`shaderExtras` are missing from `GODOT_CONFIG`. A test that needs them must export under `xvfb-run -a <editor>
--rendering-driver vulkan` (as `webgpu_tests/forward_plus/export.sh BAKE=1` does).

84. **The luminance multiplier points opposite ways in RD and GLES3** (2026-10-28, work task 46). In RD, scene light =
stored x multiplier (Mobile stores half, `RenderSceneBuffersRD::get_luminance_multiplier()` returns 2); in
Compatibility, stored = encoded x multiplier and `post.glsl` divides. An effect that reads the frame multiplies in RD
and divides in GLES3; backwards, Mobile's light shafts were silently zero. Compatibility is reverse-Z too
(`GL_GEQUAL`, sky at depth 0).

85. **The GLES3 shader builder reads a `uniform` line to its end**, so a trailing `// comment, with, commas` turns into
bogus enum entries (`SCALE.,`) in the generated header (2026-10-28, work task 46). Put the comment above the uniform.

86. **Godot's Environment color correction LUT is sampled at texel centers ((i + 0.5) / N), not lattice points**
(2026-10-28, work task 45), unlike the camera LUT. A LUT of lattice points through that slot lifts black to the first
texel's value (1.5% at 33³). The colour grading LUT carries a flag (Forward+ push-constant bit 24, Mobile
`color_correction_lattice`) that remaps to lattice points; anything else reusing the slot must do the same.

87. **A `SceneTree` `-s` script's `root.size` in `_initialize()` is not the window's yet** (2026-10-28, work task 47):
64x64 headless, square under xvfb. A camera FOV computed from it is wrong and the run still "works". Pass the size in,
or compute it in the first frame.

88. **Playwright's `keyboard.press('Escape')` does not leave fullscreen in Chrome** (2026-10-28, work task 54; it does
in Firefox). The key goes to the renderer, not the browser UI that owns the exit, so a test relying on it stays in
fullscreen and every following step fails as if the engine were wrong. Leave with `document.exitFullscreen()` in the
fullscreen document. Also seen the same day: Firefox now and then ignores a parent page's own `iframe.requestFullscreen()`
in a long fullscreen sequence (lead's first run of `embed_test.mjs`: 6 checks failed with the game never reached, a
rerun passed 59/59); a single fullscreen failure there is not an engine regression until it reproduces.

89. **WGSL `clamp()` keeps NaN** (2026-10-28, work task 48). A non-finite value that a Vulkan driver's
`clamp()`/`min()`/`max()` happens to scrub stays NaN in WGSL on Chrome, and an R8/RG8 store of NaN reads back as 0:
GTAO's sky came out black on the web only (infinite background depth gave NaN denoiser weights). Keep linear depths
finite (clamp to the storage format's range) and test background pixels with `!(x < limit)`, which is also true for NaN.

90. **`textureLod` at a fractional lod is not a linear blend of two mips on every GPU** (2026-10-28, work task 55). On
the RTX 4080 SUPER (Vulkan) with an anisotropic sampler, lod L + t weighs mip L+1 by exactly min(2t, 1). A blur that
picks its size with a fractional lod is then wrong between lods, by up to 2x, and differently per GPU and browser. Read
the two integer lods and `mix()` them yourself when the blend weight matters.

91. **Glow's raster downsample does not keep levels at their UVs on odd sizes** (2026-10-28, work task 55): texel j
reads coordinate 2j+1 of the level above, so level L's texel x holds lod 0's 2^L x. Glow's own upsample undoes it, but
anything sampling the raster mip chain by UV (Mobile's glare chain) must read level L at uv * size(0) / (2^L size(L)),
or coarse levels drift (a halo 61 px off its light at 2160p). Also: a blend of two blur levels is not a Gaussian, so a
Gaussian fit against a source as wide as the blur reads several percent wide; test PSF-sized effects with sources well
below the blur.

92. **The gles3 effects shaders did not depend on the parent folder's includes** (2026-10-28, work task 56; fixed in
`drivers/gles3/shaders/effects/SCsub`, which now adds `../*_inc.glsl`). `post.glsl` includes `../tonemap_inc.glsl`, so
after editing `tonemap_inc.glsl` the scene and sky shaders rebuilt but `post.glsl.gen.h` kept the old text, and the
Custom tonemapper rendered pure white whenever Compatibility ran its post pass. A build that "compiled fine" but
renders an old shader: check the `.gen.h` dates.

93. **An HDR 2D viewport's `get_image()` returns null on the web** (WebGPU, template_debug, no error), and natively
it is RGBH (3 channels, format 14), not RGBAH (2026-10-28, work task 57). A web test cannot read HDR values back that
way; compare WebGPU with native in 8 bits and let native carry the HDR comparison. Also: look at one frame of a new
test scene before trusting numbers from it (task 57's camera first sat behind its room's back wall, and the "match"
was a flat wall).

94. **Check hand-built SPIR-V probes with the converter, not only the distro's `spirv-val`** (2026-10-28, work task 58):
the system `spirv-val` (v2025.1) accepted an f32-to-f32 FConvert that the vendored SPIRV-Tools validator in
`run_pipeline()` rejects, so `run_spec_ops.sh`'s probe looked valid by hand and failed in the pipeline.

95. **Every check of a day's work used `DEBUG_ENABLED` builds, and `template_release` broke** (2026-10-28, work task 47,
reported by the user): `panini_projection.h` was included inside camera_attributes_storage.cpp's `#ifdef DEBUG_ENABLED`
block, so the dev editor and `template_debug` compiled and every render, smoke and 103-arm matrix run passed, while the
user's `build-linux.sh` stopped at `PaniniProjection` undeclared in the web release template. Compile one release
template after merging (the work board's README now says so), and never put a header the code needs into a debug-only
include block.

96. **"Downloading..." is on screen for one frame only** (2026-10-28, work task 61): the export writes `fileSizes` into
the config, so the `Preloader` has its total before any header arrives and the line jumps to "Downloading 0%". A test
that waits to see the unknown-size message fails; gate the server rather than throttle it, and strip `fileSizes` to
test that message.

97. **A DOF edge that measures "nearly sharp" may be the gather, not the size** (2026-10-28, work task 63). Upstream's
Box/Hexagon physical-mode DOF divides by every sample up to a fixed 32 px reach, so a blur well under 32 px is diluted
toward sharp (a 5.5 px blur read as a 1.5 px 10-90% edge with long tails); the Circle gather does not. Compare shapes
before trusting a size measured on the hexagon.

98. **`gpu_time.mjs --size` does not resize an export that keeps the default window size** (2026-10-28, work task 63):
the canvas stayed 1152x648 at `--size 1920x1080` and `2560x1440`, so both runs measured the same thing. Set the
project's viewport size and check `canvas.width` before reading resolution-dependent costs.

99. **An FBX from Unreal names its root joint `Root`; MetaHuman DNA calls it `root`** (2026-10-28, work task 67).
`Skeleton3D` resolves named skin binds exactly, so clothing attached to a DNA skeleton by hand logs `Skin bind #0
contains named bind 'Root'` on every load (harmless: no vertex is weighted to it, and an unmatched bind falls back to
bone 0). Import the FBX with `metahuman/bind_to_dna`, or let the DNA import bring the clothing (`include_clothing`).
And an import-time skin fix never reaches a `Skin` already copied into a `.tscn` (a variant of trap 71): copy it again.

100. **A templated port of float code is bit-identical only if every literal rounds the same** (2026-10-28, work task
64): `T(0.860117757)` (decimal → double → float) can differ from `0.860117757f` by double rounding. Check each constant
when porting. Also: GDScript cannot reach a static builtin method through `Color.call()` or `Expression`, and
Compatibility's viewport `get_image()` is 8-bit sRGB even with `hdr_2d` (Forward+ and Mobile return RGBAH linear).

101. **"Neutral under white balance T" means "like the 6500 K Planckian light", which is not neutral** (2026-10-28, work
task 65): r/g 1.062, b/g 1.054 in linear sRGB, because the white balance's reference is the locus at 6500 K, not D65. A
1% neutrality test of a white card fails by ~6% while the model works exactly; compare with the 6500 K light at the
default instead.

102. **On WebGPU, `fence_wait()` does not mean a download is readable** (2026-10-28, work task 66). It force-signals so a
frame never deadlocks, and `buffer_map()` on a staging buffer whose `mapAsync` has not resolved returns the zero-filled
shadow. Ask `buffer_get_readback_status()` first (RenderingDevice's async downloads do), and never record into a
staging buffer whose map is pending (a validation error that drops the whole submit): waiting download batches take
their blocks out of the ring. Tasks 62 and 66 each found this; the merge keeps 66's mechanism. Also: a 1 px wide
SubViewport is 2 px wide, and the synchronous web `get_image()` alternates null / data / null as each read starts a
fresh copy.

103. **A luma histogram cannot be matched bit-exactly by a CPU recount** (2026-10-28, work task 62): pixels whose
Y' x 255 sits within ~1e-3 of a .5 tie round differently in GPU float32 (FMA) and CPU double (7 of 230,400 in the test
chart; R'/G'/B' exact). Compare luma within a few pixels, the channels exactly. (Task 62 also hit trap 102's staging
reuse; its own guard was dropped at merge in favour of task 66's.)

104. **An asynchronous readback must never flush for staging room** (2026-10-29, work task 76). Upstream's
`texture_get_data_async()` flushed and stalled when the download ring was full and dropped the regions copied before
the flush (the request is pushed only after its last region). Natively that needs a read over 128 MB; on WebGPU the
ring was 16 MB, so a 1920x1080 RGBA16F read lost ~88% of itself (looked like an HDR/sRGB bug, 11x dark), and the flush
left mapping blocks in the ring ("used in submit while pending map"). When a web readback looks dark or a validation
error repeats once per read, compare the read's size with the download ring first. Count validation messages in every
web tier (a runner matching only `/ERROR|error/` missed them for weeks); `results/76-web-readback-under-load/tools/`
has a JS-side GPU buffer tracer that names the misusing submit without a rebuild.

105. **emdawnwebgpu cannot omit a `GPUComputePassTimestampWrites` index** (2026-10-29, work task 73): it passes
`WGPU_QUERY_SET_INDEX_UNDEFINED` through as 4294967295, a validation error; give the unused write a spare query. And an
empty compute pass's *beginning* write may land before earlier passes finish: use the end-of-pass write for a "here"
timestamp, as Vulkan's bottom-of-pipe write does.

106. **Controller traps** (2026-10-29, work task 75): a hitch filter in absolute terms freezes a controller on a slow
scene (skipping frames over 4x the budget skipped every frame of a 56 ms scene); measure a hitch against the running
average too. A WebGPU frame fence cannot time its own submit (`fence_wait()` force-signals, trap 102): submit-to-done
latency needs its own callback per submit and a FIFO. Frame-time probing under vsync oscillates unless the up-step also
asks the cost model (at 165 Hz a frame is 12.1 or 18.2 ms), and a failure memory that outlives a load drop kept the
scale low for 34 s. And dynamic-resolution timing under Xvfb is not the real thing: its software display costs ~57 ms
a frame and inflates GPU time, so a GPU-bound test there correctly sits at the minimum scale; judge it on a real display
or in the browser.

107. **On WebGPU a first `buffer_get_data()` returns zeros, not an empty array** (2026-10-29, work task 77):
`buffer_get_data_direct()` returns false both for "not handled" and "not ready", so RD then runs the generic staging
copy, which cannot be mapped synchronously, and hands back zeros of the requested size. Anything that tests "no data
yet" on a buffer by emptiness misses it; the C++ methods' `r_not_ready` out-parameter is the reliable signal.

108. **`git stash` is shared by every worktree** (2026-10-29, work tasks 79 and 80): `refs/stash` lives in the common
repository, so `git stash` + `git stash pop` in two worktrees a minute apart swapped two workers' changes. Nothing was
lost (each stash commit is still reachable by hash), but one worker's build ran with the other's DOF edits. Workers
never `git stash` (`work/README.md`); to build a pre-change binary, build before editing or use a detached
`git worktree add`.

109. **Window-mode tests: Xvfb cannot hold fullscreen, and a Playwright click does not grant it** (2026-10-29, work task
80): with no window manager to confirm `_NET_WM_STATE`, X11 fullscreen under Xvfb reports windowed again on the next
frames and the size never changes (none is installed, Xephyr has none either), so a check that depends on the window
mode needs the real display. On the web, a mouse click on the canvas did not reach `_input` in the bench, and
`window_set_mode(FULLSCREEN)` needs a gesture inside an input callback; `page.evaluate(() =>
document.querySelector('canvas').requestFullscreen())` works (Chromium counts it as a gesture), and the canvas must be
the fullscreen element, because Godot's `fullscreenchange` listener checks `evt.target === canvas`.

110. **On the web a synchronous GPU buffer read is empty until its readback arrives** (2026-10-29, work task 81; before
that, zeros of the right size, trap 107). Any `buffer.ptr() + offset` or `memcpy(..., size_from_elsewhere)` on the
result is an out-of-bounds read: check `size()` (or pass `r_not_ready`) and treat empty as "no data yet".
`MeshStorage::mesh_get_surface()` must stay all-or-nothing, because its consumers index every array by the surface's
vertex and index counts.

111. **Never correct a late timer by subtracting the overshoot from a position** (2026-10-29, work task 82): once the
position has wrapped or clamped, the subtraction gives nonsense (negative positions on GitHub's runners, timers ~1 s
late). Compute the expectation from a model at the time that actually passed, read off the audio clock (a starved
browser's audio clock is not the wall clock), and on a loop start copies across the period, since a late read chooses
the phase it verifies. A `--headless` native run never checks audio timing (Dummy driver). And codespell's auto-fix
(pre-commit) rewrites identifiers too: it turned a GDScript variable named as the plural of `from` into `forms`, breaking the script (call it `starts`).

112. **Three things that only `main`'s 🔗 GHA builds catch** (2026-10-29, after PR #26 merged tasks 62-81). (1) **No new
enum on a builtin Variant type** (`Color`, `Vector3`, ...): godot-cpp writes those classes by hand, and its generated
`builtin_binds.hpp` casts every enum the extension API lists for them, so `Color::TemperatureNormalization` broke the
Mono job's godot-cpp build; bind an `int` (`bind_static_methodv` with a wrapper) and register plain constants
(`_VariantCall::add_constant`). (2) **`near` and `far` are macros on Windows** (`windef.h`), so `float near = ...`
fails the MinGW template (`expected unqualified-id before '='`); also `small`, `interface`. (3) **Code behind
`#ifndef _3D_DISABLED` needs its call sites guarded too**: the minimal template (`disable_3d=yes`) failed to link
`Viewport::_scaling_3d_dynamic_poll()`. None of the local tiers builds these; before a PR to `main` after engine API or
`scene/` changes, build `platform=windows use_mingw=yes target=template_release d3d12=no` and the minimal template
(`linux_builds.yml`'s flags), and dump the extension API to check no builtin class gained an enum.


113. **A script error in the Forward+ fixture fails every later parity arm, not just its own** (2026-10-30, the 4.8-beta
   sync, work task 90). The native reference renders every arm in one editor process; `fp_scene.gd`'s reset assigned
   `shadow_contact_shadows_opacity`, a property upstream removed (f2b24fac07), so each reset aborted at that line and the
   lines after it (hiding the omni and spot lights, ...) never ran. Each arm then rendered with the previous arms' lights
   still on: 0.3 off native on the first arms, 13-43 by the material arms, then a GPU out-of-memory that looked like a
   driver regression. The web side reloads per arm and was right all along. Cost: a full parity run plus a file-level
   bisect of the renderer. `run_forward_plus.mjs --parity` now fails at once when the native run logs a `SCRIPT ERROR`.
   After an upstream sync, grep fixtures and test projects for removed properties first (`SCRIPT ERROR` in any log).

114. **Upstream sync: the playbook** (2026-10-30, written after the 4.8 beta sync, §4.98; ~6 h, two of them lost to
   things below). In order:
   1. `git fetch upstream`, then `misc/scripts/upstream_sync_report.py --project <each project that depends on the
      fork, e.g. camera-sim>`: predicted conflicts, files changed on both sides, driver interface changes, **script API
      upstream removed that a fixture or project still uses** (trap 113), new `.gd`-only checks (they must become
      `is_gdscript_path()`, `// GDB`), version status and Emscripten minimum changes, upstream fixes to files this fork
      rewrote. Fix the removed-API uses in the same merge.
   2. Before touching anything, record baselines with the current `bin/` editor: camera-sim's native harness on a
      scratch copy (`webgpu_notes/work/inputs/90-camera-sim-smoke/`), and keep that editor binary for A/B (a frozen
      copy outside `bin/`). Native-vs-native A/B is what finds a fixture or engine change fastest.
   3. Merge in a **new worktree** (`git worktree add -b sync/<name> ../godotwebgpu-<n> webgpu-4.8`), never in the main
      checkout: other sessions run the `bin/` editor there. Copy the test `node_modules` into the new worktree
      (`webgpu_tests/*/node_modules`), or the first `local_ci.sh` aborts on module-not-found before any browser tier.
   4. Resolve with a reason per conflict in the merge commit. A conflict where upstream changed code this fork rewrote
      (web audio, the web shell) is usually upstream finishing a fix the fork already has or re-implemented: diff
      upstream's final version against the one cherry-picked earlier (`git diff <picked> <final> -- <file>`) to see
      what is genuinely new. A closure-compiler or `werror` change upstream makes the fork's JS/C++ additions a CI risk.
   5. **Compile gate, once**: wgsl_cli, editor and the dlink + nothreads web templates, all `dev_mode=yes` with
      `scons -k` (every error in one pass; GCC's `-Wshadow` catches what the web's clang does not).
   6. **Batches, not reruns**: engine unit tests (`--test`) + braced `--quick`; then `local_ci.sh --dev-mode
      --no-safari --bake` (Xvfb and the real GPU by default now); fix everything a batch found, rerun only what failed
      (`run_forward_plus.mjs --feature a,b`). When parity fails everywhere at once, suspect the fixture or the
      environment before the renderer: check the native log for `SCRIPT ERROR` and compare native-vs-native first.
   7. A threshold that fails after a sync is not automatically a web bug: measure the native on/off delta with both
      editors (`--fp-matrix --fp-only`). Upstream fixing an artifact the old baseline contained (0697a5b6c5's acne) is a
      recalibration, said in the commit.
   8. Full `build-linux.sh` in the worktree with `EDITORS_DIR`/`TPZ_COPY_DIR` pointed at missing folders (so the user's
      editor stays), then camera-sim native and web against it with private `XDG_DATA_HOME`/`XDG_CONFIG_HOME`/
      `XDG_CACHE_HOME` (export templates symlinked to `builds/<version>/templates`): a new `status` (dev -> beta) means a
      new `export_templates/` folder. Threads variants of audio e2e and WebRTC need that build's threads templates.
   9. Merge into `webgpu-4.8`, write §4.x, and only then rebuild the main checkout and install (the user's call: it
      replaces their editor and camera-sim's), editor and templates from one commit.
115. **On Mali a feature's shader code costs even when a branch skips it, and Forward+ fills its light buffers late**
    (2026-10-30, §4.109). Three things that each looked done. (a) A uniform branch around light_specular_size and
    per-row flicker gave Mobile its cost back and Forward+ nothing: only compiling the code out did (a specialisation
    constant: Dawn substitutes it before the driver sees the shader). (b) Assigning a private global only inside that
    branch made Forward+ worse than no branch, 8.2 -> 9.1 ms, since it then carries from one light to the next; assign it
    on both paths. (c) `base_specialization` in `RenderForwardClustered::_render_scene()` is built before
    `_pre_opaque_render()` runs `update_light_buffers()`. A bit set there from light state is the **previously rendered
    viewport's**, not a frame late: only camera_timing, with its many SubViewports, showed it, as lost flicker bands and
    highlights on Forward+ alone. Set such a bit after `_pre_opaque_render()`, beside `cluster_has_area_light`. Mobile
    fills its buffers first. And one phone round proves little: the same export moved 7.3-8.9 ms in a run; alternate
    builds, at least 4 rounds, and read a pass that contains none of the change as the noise floor.
---

116. **A toolchain's clang version can decide whether the engine's tests compile at all** (2026-11-16, §4.113). doctest
    2.5.3 names its anonymous registration symbols from `__LINE__` instead of `__COUNTER__` on clang 22 and newer, and
    every module test header lands in one translation unit through `modules_tests.gen.h`. 16 pairs of `TEST_CASE`s share
    a line number across those headers -- 14 of them between upstream's own -- so each pair declared
    `DOCTEST_ANON_VAR_<line>` twice and **every web template with `tests=yes` stopped compiling**, while the native GCC
    editor built clean on the `__COUNTER__` branch and said nothing. Emscripten 6.0.12's clang is 24. Two lessons: a
    `dev_mode=yes` editor is not a compile gate for the web templates, which is why the playbook builds both; and when
    a thirdparty header branches on compiler version, the fork's two toolchains are years apart and will take different
    branches. `tests/test_macros.h` pins `DOCTEST_COUNTER` now, which doctest leaves overridable for exactly this.

117. **Two tiers in `local_ci.sh` fail for reasons that are not the code, and both look like regressions** (2026-11-16,
    §4.113; cost an hour of GPU re-runs after the sync). (a) Forward+ `compositor_effect` waits for the fixture to signal
    READY within 45 s; it has the most pipelines to compile of any arm, and on a machine also running the user's editor
    and browsers it misses that budget. It then fails the whole tier, and on one run threw out of the harness
    (`run_forward_plus.mjs:402`) rather than carrying on. In isolation it passes 3/3 with a byte-identical delta
    (20.954), so the arm is deterministic and the budget is the problem. (b) The Firefox fog and font checks skip when
    the capture `isUniform()` -- byte-exact -- because Firefox cannot composite a WebGPU canvas on Xvfb. A rare
    partially-painted frame is *nearly* uniform, slips the guard, and is then measured as fog: `fog 100%` area, `flat
    97.9%`, `p99 |laplacian| 80` reads exactly like severe banding. The real display gives `fog 29%`, `p99 3.07`, `flat
    49.1%` and a clear PASS. Before believing either tier after a sync, re-run the single arm and check the fog one on a
    real display; a flat-field capture is not a render, whatever its metrics say.

118. **A file that changes what a shader bake produces must be listed in `servers/rendering/shader_toolchain.py`**
    (2026-12-05, §4.117). Baked shaders are keyed on their text and `GODOT_SHADER_TOOLCHAIN_ID`, a hash of that list,
    no longer on the commit. Change an unlisted file that shapes the bake (a new conversion pass in a new file, a new
    reflection helper, a new library the converter links) and an editor and a template from different commits share a
    key with different bytes: the template loads a stale shader, which renders wrongly or fails pipeline creation, and
    nothing else notices. When adding such a file, add it to `INPUTS` (when unsure, add it: an extra input costs only a
    template rebuild). `webgpu_tests/bake_key/run.sh` (in `local_ci.sh`) fails when a key's bytes change against
    `reference.txt` and reports STALE (exit 3) after a deliberate toolchain change: refresh it in that commit
    (`WRITE_REFERENCE=1`). It only sees what the Forward+ fixture bakes.
119. **A low-priority group task runs on one thread on the web** (2026-12-06, §2.69). `WorkerThreadPool.add_group_task()`
    defaults to `high_priority = false`, and low-priority work is limited to `low_priority_thread_ratio` (0.3) of the
    pool: the web's default pool is 4 threads (`threads/godot_pool_size`), so that is one, and a "threaded" ray bench
    ran no faster than a plain loop (natively it is 7 of 24, which merely looks like poor scaling). Pass
    `high_priority = true` for work that must spread, and print `OS.get_thread_caller_id()` per chunk before blaming
    the work itself. Also: the web's `OS.get_processor_count()` is 2 whatever the machine has.

### Measurement traps (found 2026-10-15)

- **A fixed frame-count warm-up is a startup measurement once frames are uncapped.** 180 frames at 900 fps is 0.2 s; the
  same export read 289, 668 and 961 fps in three runs. Warm up by wall-clock too (`benchmark_profiler.gd` now does).
- **A slow-looking WebGPU call is usually the main thread waiting on the GPU process**, not copying: a 44 KB `writeBuffer`
  took 300 us, a 133 KB one 29 us. Attribute with engine-side wasm self time (`perf_guard/cpu_steady.mjs`), not call time alone.
- **Judge CPU- vs GPU-bound first, and uncapped "100% busy" does not mean CPU-bound** (corrected 2026-10-16). Uncapped, the
  main thread blocks inside `getCurrentTexture()`, `createView()` and `submit()` when the GPU is behind, and that wait counts as
  busy: the heavy scene read 100% busy with 1.7 ms/frame in those three calls while its real CPU cost was 2.85 ms of a 4.4 ms frame.
  Two checks that do separate them: **capped** busy % (`api_profile.mjs` without `--uncapped`: 47% x 6.06 ms = CPU ms/frame, and
  the three calls drop out of the list) and **GPU time** (`perf_guard/gpu_time.mjs`: timestamp queries per command buffer, or
  per pass with `--passes`). Shrinking the canvas (`api_profile.mjs --size 480x270`) is *not* a check here: shadows, SDFGI and
  fog do not scale with it. Native per-section GPU time for comparison: run the project with `--gpu-profile`.
- **`api_profile.mjs` inflates the frame** (it wraps every GPU method with two `performance.now()` calls); read its fps as a
  lower bound and take fps from `gpu_time.mjs` or the engine's `godotWebGPUFrameStats` instead.
- **Sub-0.06 ms passes move ±0.01 ms between launches of the same export, and about 1 launch in 10 runs in a slow GPU
  state (half the fps)** (2026-10-25, §4.36's GPU A/B). Use at least 3 launches with the order rotated, read medians, and
  confirm a per-pass gap by swapping the WGSL (`gpu_time.mjs --replace-wgsl`) before blaming a converter or a change.
- **Stale exports**: `scene_smoketest/run_scenes.mjs --export-only` needs `GODOT_EDITOR_BIN` and `GODOT_TEMPLATE_ZIP` or it exports
  nothing (default is the macOS editor); an editor without `webgpu=yes` bakes nothing; a commit after the build mismatches the
  baked cache. Check `baked > 0` and the template/editor version before trusting a number.

- **Trap 2.70-a (DLSS, 2026-12-06): a new temporal upscaler mode must also be added to `use_upscaled_texture` in
  `RendererSceneRenderRD::_render_buffers_post_process_and_tonemap()`.** Without it the upscaler runs, the post stack reads the
  low-resolution internal texture and the result is a bilinear-looking image that does not change at all when you change
  the upscaler's parameters (identical bytes across jitter and motion-vector experiments; it cost an hour of "NGX
  ignores my inputs"). When a parameter sweep gives identical frames, check the frame is the upscaler's output first.
- **Trap 2.70-b: `MotionVectorsStore` was only created under `METAL_MFXTEMPORAL_ENABLED`.** Dense motion vectors for any
  other vendor upscaler need it created too (null pointer inside `process()` otherwise, a crash on the first DLSS frame).
- **Trap 2.70-c: `MVJittered` is off.** The vectors come from unjittered cameras; flagging them as jittered makes a static
  frame soft. Test a parameter by rendering a static camera and a slow one against a 2x supersampled reference, not by
  eye at speed, where every wrong setting looks like "ghosting".
- **Trap 2.70-d: link the NGX static library through `LIBPATH` + `LIBS`, not `LINKFLAGS`.** Godot puts LINKFLAGS before
  the objects, and a static archive listed before them resolves nothing (hundreds of `undefined reference` to
  `NVSDK_NGX_*` that look like a missing library).
- **Trap 2.70-e: workers share one scratchpad.** Name build logs and scratch outputs for the task (`dlss-build-A.log`), not
  `build1.log`: another worker's `>` truncated mine and I read its compile errors as mine for twenty minutes.
- **Trap 2.70-f: the `dev` NGX library prints and draws debugging aids; ship `rel`.** The build copies `dev` next to
  `dev_build` binaries and `rel` next to `template_release`; the hotkeys and the on-screen indicator
  (`__NGX_SHOW_INDICATOR=1`) exist only in `dev`.
- **Trap 2.71-a: `rayQueryEXT` is undeclared under `#version 450`.** glslang only declares the ray query types from
  `#version 460`, whatever `#extension GL_EXT_ray_query : require` says, so a ray query compute shader starts
  `#version 460`. The error ("'rayQueryEXT' : undeclared identifier") reads like a missing extension. spirv-reflect also
  prints "OpTypeRayQueryKHR is not supported yet." for these shaders; it is harmless, the bindings reflect fine.
- **Trap 2.71-b: judge shadows on a matte floor.** A glossy dark floor (roughness 0.1) shows a shadow only as a small
  change in the specular term, so ray traced shadows looked missing for an hour while they were right. Use a rough floor
  for shadow and global illumination A/B shots, and a glossy dark one only for reflections.
- **Trap 2.71-c: frame cost on the shared 4080.** Other workers use the GPU: the same game frame measured 7 ms and 65 ms
  inside one run, and a no-op change moved results by 3x. Take the minimum over several hundred frames per mode (the scratch
  scene's `gpu_min`) and interleave the A and B runs; a mean tells you nothing. `GODOT_RT_SKIP=trace|denoise` leaves one
  stage out and `GODOT_RT_DEBUG=1` prints the scene's size, for splitting a cost.
- **Trap 2.71-e: the nearest hit can be 10x dearer than any hit.** `gl_RayFlagsTerminateOnFirstHitEXT` took a reflection
  trace in the racing game from about 80 ms to about 12 ms at 1440p, with the same rays, because the scene held garbage
  geometry (trap 2.71-f). Shadows and ambient occlusion already use it (they only ask "is something there"). Once the
  geometry was right the difference was about 1 ms. If it comes back, measure a trace stage with `GODOT_RT_SKIP=denoise`
  before touching anything else, vary one thing at a time (ray length, flags, which surfaces are in the scene), and check
  the scene itself before blaming the flags.
- **Trap 2.71-f: a surface's vertex buffer is not always float3.** A surface made with `ARRAY_FLAG_COMPRESS_ATTRIBUTES`
  (most imported meshes) keeps positions as four unorm16 values inside the surface's AABB, 8 bytes a vertex, and the scene
  shader multiplies them by the AABB size and adds its position. The first ray tracing scene copied 12 bytes a vertex and
  built from nonsense: one wing in the racing game shadowed 68 percent of the screen (which read as "the lights lost their
  specular and the grading changed"), and every nearest hit cost 10x. Primitive meshes are never compressed, so the scratch
  scene could not show it; only a real project could. The structure is now built as `R16G16B16A16_UNORM` with the AABB in
  the instance transform. To find a wrong occluder, write `rayQueryGetIntersectionInstanceCustomIndexEXT()` into a spare
  channel of the noisy shadow texture, read it back and print the surface behind the most pixels (what found this);
  `texture_get_data()` needs `TEXTURE_USAGE_CAN_COPY_FROM_BIT` on the texture.
- **Trap 2.71-g: judge a render A/B from a held frame.** The racing game's autopilot runs in real time, so two runs are
  never the same frame (a difference map of two shots at speed is just two different pictures). Hold the grid with the
  capture harness's `--hold` (the countdown stops, the camera and ships stay put) and wait several seconds before the shot
  so the history is full. `Engine.time_scale` near zero does not work: the frame rate falls to 1 fps. For noise, count
  isolated bright pixels (a pixel more than 40 levels above all eight neighbours) over the orbit video's frames: 23 a frame
  before the outlier clamp, 4 after, 1.6 for raster.
- **Trap 2.71-h: the edge stopping filter keeps speckles.** The a trous filter weights a tap down by how far its colour is
  from the centre's, so one very bright pixel (a ray that hit a lamp's bulb) ignores all its neighbours and stays as it
  is, and the temporal pass then keeps feeding it. The fix is in the temporal pass: a reflection or global illumination
  sample may be at most twice its brightest 3x3 neighbour (`DenoiseSettings::firefly`), and a reflected hit is capped at 16.
- **Trap 2.71-i: glslang refuses a ray query passed to a function.** `void f(inout rayQueryEXT q)` fails with "samplers and
  atomic_uints cannot be output parameters" at the line of the call, in every shader that includes the helper. A ray query
  loop that several shaders share is a macro (`RT_ALPHA_TRACE` in `rt_alpha_inc.glsl`); read the pieces it needs out of the
  query in the macro and pass those to an ordinary function.
- **Trap 2.71-j: GPU times on the shared card come in two sizes.** Within one run, frames of the same pass alternated between
  1.4 ms and 10 to 14 ms (another process time slicing the card), and a mode that happened to start in a slow stretch read
  10 ms for its whole minimum over 120 frames, five times in a row on a pass that costs 1.4. It looked like "tracing is
  slow after switching modes" and cost an afternoon. Measure one mode per process, 120 frames or more, and repeat it: the
  true cost is the value that comes back unchanged (1.37, 1.38, 1.39), not the smallest of one run.
- **Trap 2.71-k: a new `.glsl` is not seen by a scons run already going.** The run that was building when
  `rt_alpha_mask.glsl` appeared died at a missing `rt_alpha_mask.glsl.gen.h`; the next run globbed it and built.
- **Trap 2.71-d: run the game from a copy.** A run writes `.godot/` into the project, and the first run of a copy imports
  every asset (minutes: do `--headless --import` first, or a capture run times out). The racing game's scripts are braced
  GDScript (`.gdb`), so an edit to its capture harness uses braces.
- **Trap 2.74-a: Xvfb's present blocks, so a section frame looks like an upload stall.** With no DRI3, `vkQueuePresentKHR`
  waits for the GPU and copies the frame to the X server, 1 to 10 ms of the frame the new section's content first
  renders. It looked exactly like "the main thread waits for the transfer workers" (`execute_frame`) and cost hours of
  tuning the wrong thing. `GODOT_HITCH_LOG` splits it out (`vk_present`); judge by the `cpu` column, or wall time minus
  `vk_present`. Render into a SubViewport and keep the window tiny, or the present of a 1080p window caps the frame
  rate at 16 fps.
- **Trap 2.74-b: wall-clock percentiles on a shared machine are noise.** Load average 25 to 35 (other workers' builds)
  moved identical runs from p99.9 7 ms to 30 ms. Use the main thread's own CPU time (`CLOCK_THREAD_CPUTIME_ID`),
  interleave the configurations, run five each and quote medians.
- **Trap 2.74-c: the display server creates the rendering device before the rendering server exists.** A flag set from
  `RenderingDevice::initialize()` onto an object `RenderingServer`'s constructor makes is never set: the server
  reported streaming unsupported and the pacing never ran, which showed as "pacing does nothing" in three matrices.
  Ask the device from `RenderingServer::init()`, and print `streaming_get_stats()` at the end of any run that is meant
  to exercise a feature, so a switch that never engaged shows as zeros.
- **Trap 2.74-d: adding a child whose `owner` is its new parent warns in a dev build, and the warnings stall the
  frame.** `Node::add_child()` checks that the owner is an ancestor of the child, which a child detached from its owner
  never is, so re-adding the children of an instantiated scene one by one printed 85 warnings a section; with the
  printing under load that was 0.1 to 3.5 s on the first `add_child`, seemingly at random. Unset the owner around the
  add and set it back (`SectionStreamer` does).
- **Trap 2.74-e: `pkill -f godot...` kills the other workers' runs.** Three workers' engines share the machine; stop a
  benchmark by the pid of its own script and of the one process whose command line has your scratch path in it.

- **Trap 2.70-g: Xvfb cannot present a Vulkan swap chain** (`vulkan: No DRI3 support detected - required for
  presentation`), so nothing that depends on presenting (frame generation, pacing) can be tested on the hidden display
  the other tiers use; `VK_EXT_headless_surface` crashes inside the NVIDIA driver. A private headless GNOME Shell does
  work: `dbus-run-session -- gnome-shell --headless --wayland --no-x11 --virtual-monitor 1920x1080 --wayland-display
  wayland-fg` with its own `XDG_RUNTIME_DIR`, then Godot with `--display-driver wayland` and the same environment. It
  offers FIFO only.
- **Trap 2.70-h: the `dev` dlssg library stamps "DLSSG SDK - DO NOT DISTRIBUTE" on every generated frame, and the `dev`
  dlss one draws its indicator into the upscaled frame.** Both wrecked a quality comparison (a 23.8 dB "difference" that
  was one white banner; DLSS 3 to 8 dB below FSR 2 that was the overlay). Measure with `GODOT_DLSS_PATH` on the `rel` folder.
- **Trap 2.70-i: a dumped real frame has alpha around 0.15** (the render target's alpha is not 1 under the 3D). Viewers that
  composite on a background show black or white; drop the alpha (`convert -alpha off`) before judging a still. The screen
  ignores it, and NGX read the colour fine.
- **Trap 2.70-j: `pgrep -f`/`pkill -f` with the pattern inside a `bash -c` wait loop matches the loop itself** and never
  ends; wait on a log line instead.

- **Trap 2.70-k: `nvsdk_ngx_helpers_dlssd_vk.h` must come after `nvsdk_ngx_helpers_vk.h`.** It uses that header's
  `NVSDK_NGX_VK_GBuffer` and `NVSDK_NGX_ENSURE_VK_IMAGEVIEW` without including it, so an alphabetical include order gives a
  screen of errors that look like a wrong SDK version.
- **Trap 2.70-l: a new depth pass variant touches the version numbering.** `SHADER_VERSION_COLOR_PASS` is the number of depth
  versions, the ubershader copies start there, and the vertex input mask array is sized from it; adding one means
  bumping it and adding the version to both ubershader loop bodies. Missing the second shifts every colour pass by one and
  every pipeline compiles the wrong shader.
- **Trap 2.70-m: `RENDER_TIMESTAMP()` and `draw_command_begin_label()` take string literals only.** A ternary of two
  literals, or a `String`, fails with "cannot convert to Span<char>"; use an `if`.
- **Trap 2.70-n: Ray Reconstruction wants independent samples in every pixel of every frame.** So the "trace a quarter of the pixels, let the history fill the rest"
  quality levels must be off with it. They are, in `render_forward_clustered_raytracing.cpp`.
- **Trap 2.70-o: Ray Reconstruction biases a rough reflection that is hit-or-probe per pixel; it is not a guide, the firefly
  clamp or the feedback.** The reflection signal is a ray's hit colour where a ray hits something the last frame showed and
  the probe's smooth lobe where it does not (alpha 1 or 0 per pixel, composited in the scene shader). On a rough surface
  those two alternate pixel to pixel, which is not noise around one value, and the network keeps the outliers: the racing
  game's road lost up to a quarter of its brightness for the first 3 seconds (it creeps back over about 190 frames; with
  SDFGI off, the game's ramping GI, there was no gap at all), and a scratch floor under a bright slab gained a smeared
  blob and speckles (plane mean 41.7 against 39.5/255 with it off, rough 0.5; at 0.05 the gap was 0.1, at 0.15 0.4, at 0.25
  1.1, at 0.5 3.3). What was ruled out, one change at a time on the race's 60 fps fixed-step movie (mean of off minus on over
  frames 20 to 110, 5.0 is the bug, about 0 is fixed): specular albedo set to 0, 0.3 or 1 (4.7 to 5.3), diffuse albedo
  0, 0.3 or 1, both guides as 16-bit float instead of 8-bit (4.5), no hit distance (4.8) or hit distance forced to a miss
  (4.7), pre-exposure 0.25, 4 or 16 and the exposure scale (4.4 to 4.8), the firefly clamp off or the hit clamp 1, 4 or
  16 (4.7), the bias-current-colour mask (4.9), 4 samples per pixel with closest hit (4.1 against 5.0 for 1), only the
  noisy copy feeding the scene shader without the network (1.3 on the single 3 s shot, where the bug read 8.8, so the signal itself is fine). What worked: reflections
  rays reading no last frame (the signal gone, -0.3); NGX preset D (1.7); and, the one kept, feeding the network our
  denoiser's reflections (0.5; the other roughness ends agree to 0.03 in the scratch scene). **How to check it again:**
  the scene shader only uses ray traced reflections when the environment has `ssr_enabled` on (they take SSR's place), so a
  scratch scene without it traces nothing and shows no difference at all (the first scratch scene here did exactly that).
  `--fixed-fps 60 --write-movie` makes the race deterministic; the autopilot at real speed is not (it ran 8 to 17 fps on a
  shared GPU, and the craft was in a different place at "3 s" in each run).

- **Trap 2.77-a: a native-only shader feature must leave the web shaders byte for byte alone.** The scene and sky shaders
  gained a binding, a function and a call; the web target must not see any of it, or the interface references, the baked
  cache keys and the pack size all move. The pattern that works: the GLSL is under `#ifdef ATMOSPHERE_ENABLED`; that define is
  part of the shader's *general defines*, filled from `Atmosphere::device_supported()` (a capability every native driver has
  and WebGPU, and the baker's web target, does not) and refreshed through `ShaderRD::add_general_defines_refresh_callback()` so
  the baker asks for it again under its overrides; the C++ uniform buffer structs keep their new fields unconditionally
  (a bigger buffer than the block is fine; the other way round is not); a uniform set creates the new binding only where
  the define is on, or `uniform_set_create` fails on the extra one. The feature's own compute shaders go in a group whose
  bake requirement (`GROUP_BAKE_REQUIRES_ATMOSPHERE`) the baker marks unmet for that target, and are never created at run time
  there. No existing `RD::Features` value says "not WebGPU", so `SUPPORTS_TEXTURE_ARRAY_BINDINGS` stands in; do not add an
  enum value for it while other branches add theirs next to the sentinel.
- **Trap 2.77-b: a sky that lights the scene must redraw its radiance map when the *sun* moves, and only then.** The sky
  decides whether the radiance cubemap is stale from what it knows (time, its material, the fog settings); a sun that moves
  through a directional light is none of those. The atmosphere bumps a revision counter when the sky-view LUT moves 0.6 degrees
  or the camera 50 m of altitude, and `SkyRD::setup_sky()` compares it, so ambient light and reflections follow the time of
  day without the radiance map being redrawn every frame.
- **Trap 2.78-a: a GPU timing a few hundred microseconds long is the GPU's clock, not your feature.** The same
  720p scene read 0.14, 0.35 and 0.40 ms in three runs of the same arm, because the 4080 sits at idle clocks when a frame
  is that short, and "16 lights" once measured cheaper than "no lights". Render at 2560x1440 so the frame is long enough
  to hold the clocks up, run the arms interleaved (off, 16, 48, 96, off, ...) rather than one arm after another, take the
  10th percentile of each run and the best of three. `--gpu-profile` prints only passes above 0.01 ms and only the last
  second, so a pass that is missing from the table is under that, not absent. A pass that wraps no other stamp has to be
  a single `RENDER_TIMESTAMP("Name")` (the profile skips names that start with `>` or `<`): the interval runs to the
  next stamp.
- **Trap 2.78-b: GPU-written clustered lights must come last in the cluster's lists.** `ClusterBuilderRD` numbers a
  light's omni index as it adds the light, `bake_cluster()` uploads the CPU elements as one block from the start of the
  list, and a decal or probe added after a reserved GPU range would be written over it. Reserve after every
  `add_light()`/`add_box()` of the frame and before the bake, and never write the omni light buffer past the CPU's
  `omni_light_count` before `update_light_buffers()` has run (its `buffer_update` writes the CPU's lights first).

- **Trap 2.79-a: a GPU time on this shared card swings eightfold, and the viewport timer does not see compute.** The same
  scene read 0.43 ms and 3.6 ms on the 4080 depending on whether another session was running (idle clocks are 210 MHz).
  A differential with extra copies of the surface measured nothing (the copies fail the depth test of the first). What
  worked: a fixed load of overdraw in front of the camera (`--burn`) to hold the clocks, and for the simulation, whose
  passes run between frames and so are outside `viewport_get_measured_render_time_gpu()`, repeating them (`GODOT_WATER_BENCH_REPEAT`)
  and reading the frame's wall time. Do both before believing a water figure.
- **Trap 2.79-b: the sign of the wave's time phase decides which way it travels.** With `h(k,t) = h0(k) e^{+i w t} + conj(h0(-k)) e^{-i w t}`
  (Tessendorf's form) the wave of `h0(k)` moves toward `-k`; an anisotropic spectrum (wind sea, swell) then runs against
  the wind. The shader and the CPU use `e^{-i w t}` for `h0(k)`. Change one and the buoy, which reads the CPU, rides
  waves that are not the ones drawn.
- **Trap 2.79-c: the CPU and the GPU must sample each cascade at the same shift.** The shader reads cascade `c` at
  `p / L + (0.37, 0.61) * c` so the cascades' repeats do not line up; `OceanSpectrum::CASCADE_OFFSET_*` is the same
  number. Leave it out of the CPU and cascade 1 (100 m) is 37 m away from what is on screen, with no error to say so;
  only `--verify` (the height read back from the texture against the query) finds it.
- **Trap 2.79-d: a module's compute shader needs `RD_GLSL`, not `GLSL_HEADER`.** `GLSL_HEADER` makes a raw string array
  and no `ShaderRD` class; the build passes and the first compile says the class name does not exist. Wrap it in
  `if "RD_GLSL" in env["BUILDERS"]:` as the renderer's own SCsub files do.
- **Trap 2.79-e: the sea looked mauve in the racing game because of the fog, not the water.** With the surface's
  albedo, emission and specular all zeroed it was still mauve; `render_mode fog_disabled` made it blue. Depth fog with
  `fog_aerial_perspective` takes its colour from the sky's radiance in the view direction, which below the horizon is
  the sky's ground colour. `WaterSurface3D.receive_fog` switches it off per node (a second shader, chosen by the node).
- **Trap 2.79-f: bake the random numbers into the mode, not into a stream.** The first spectrum drew its noise from a
  seeded generator laid out over the grid, so changing the quality changed every wave. A hash of (seed, cascade,
  lattice index) gives the same phase at any grid size; gameplay's buoyancy no longer depends on the graphics menu.
- **Trap 2.80-a: a compute shader's unused uniforms are still in its set.** The clouds' shadow pass reads three of the six
  textures that the trace declares, and `uniform_set_create` still asked for the other three ("Binding (3), set (2) was not
  provided"): the reflection keeps every declared uniform whether or not the code reads it. Bind them all in every mode that
  declares them, or declare each mode's own.
- **Trap 2.80-b: a framebuffer with the depth attached cannot also read it.** `color_only_framebuffer` carries the depth
  attachment, so a pass that blends into it and samples the depth fails ("same texture in framebuffer attachment and a
  uniform"). Build a framebuffer of the colour texture alone (`FramebufferCacheRD::get_cache(color_texture)`) and draw into
  that; it also works for the multisampled colour, whose depth has to be resolved first.
- **Trap 2.80-c: set 1 binding 40 of the scene shader is `SamplerLodBias`.** A second `layout(set = 1, binding = 40)` fails at
  the vertex stage with "trying to reuse location with different uniform type" for every scene shader at once. `grep
  "binding = 4"` the include and the C++ before taking a number; the cloud shadow map is 41.
- **Trap 2.80-d: a ray through a far, thin slab undersamples it, and the dither that hides the bands is a grain of its own.**
  A near-horizontal ray crosses 2.5 km of layer in 50 km, so with 64 steps they are over a kilometre apart and the cloud's
  fine octaves (a 750 m cell, the detail noise) alias into stripes; dithering the start of the ray turns the stripes into a
  fixed lattice that the temporal blend does not remove, because the variance clamp pulls the history back toward this frame's
  noisy neighbours. What worked: drop the fine noise octaves and the detail erosion with distance (`far_amount`,
  `detail_amount`), clamp the history to the mean plus or minus 2.6 sigma instead of the neighbourhood's min and max, and take
  half of the neighbourhood's average into the colour that is blended. Trace with the dither off to see the stripes it hides.
- **Trap 2.80-e: a thick cloud's shadow must not go to zero.** Beer's law through a 1 km cumulus gives a transmittance of
  about 1e-6, and the ground under it was black (the ambient light is the clear sky's). A real cloud passes some light, scattered
  many times; the shadow map holds `0.12 + 0.88 * exp(-optical depth)`.
- **Trap 2.80-f: the bake key reference needs an editor built with `webgpu=yes`.** `webgpu_tests/bake_key/run.sh` exports to
  the web, and an editor without `WEBGPU_SHADER_BAKER_ENABLED` has no web baker. Build `scons ... webgpu=yes` first, give
  `TEMPLATE=` any existing web template zip, and run it with `WRITE_REFERENCE=1`.
- **Trap 2.87-a: two SDKs with the same type names share template instantiations, and the linker merges them.** FSR 2
  (`thirdparty/amd-fsr2`) and the FidelityFX SDK 1.1.4 (`thirdparty/amd-fsr3`) both define a global `FfxResourceDescription`,
  `FfxResourceBinding` and `FfxGpuJobDescription`, with different layouts (32 against 28 bytes for the first). A
  `LocalVector<FfxResourceDescription>` in `fsr3.cpp` is the same symbol as the one in `fsr2.cpp`; the linker kept FSR 2's
  `reserve()`, which allocated 28 bytes an element for 32 byte writes: "realloc(): invalid next size" at the third resource,
  and nothing else wrong. AddressSanitizer on just the two translation units (`-fsanitize=address` in their `CCFLAGS`, plus
  `ASAN_ENABLED` and `linkflags=-fsanitize=address`) named it at once. `fsr3.cpp` wraps each type in a struct of its own
  before putting it in a container, and is the only file that includes the SDK's headers.
- **Trap 2.87-b: Godot's GLSL builder inlines an include wherever it is, and a file only once.** RCAS's header of the
  SDK includes `ffx_fsr1.h` in both branches of an `#if`; the builder took the copy in the branch that is not compiled and
  dropped the other, so the pass failed with "FsrRcasF: no matching overloaded function" and a "missing #endif" far down
  the generated text. An include belongs outside the `#if`s (`thirdparty/amd-fsr3/patches/0005`).
- **Trap 2.87-c: `wchar_t` is four bytes here.** The SDK's opaque context (`FFX_SDK_DEFAULT_CONTEXT_SIZE`) was sized for
  MSVC's two byte one and its static assert fails on Linux; the pipeline names inside it are the difference.
- **Trap 2.87-d: the SDK's GLSL declares `rw_luma_history` as `rgba8` and creates it as `R16G16B16A16_FLOAT`.** Another
  format than the image's is undefined in Vulkan, and it works on some drivers. Declarations follow the resources now
  (`0004`).

- **Trap 2.80-g: a sampled noise coordinate cannot be rotated when its origin is a fract().** The weather map was meant to
  be turned to break its axis-aligned lattice, but the origin is `fract(camera / tile)`, so rotating `origin + p` jumps by the
  rotated tile whenever the fract wraps. Only integer matrices keep a periodic texture periodic (`mat2(2, -1, 1, 2)` is a
  turn of 26.6 degrees and a scale of root 5); scaling the origin works only by an integer too (the curl lookup uses 12
  times the weather coordinate). Better still, warp the noise in its bake, where nothing wraps.
- **Trap 2.80-h: a noise's extra channels are free storage, and a cloud's cost is its lookups.** Curl noise needed no new
  texture or binding (trap 2.80-a) because the detail volume's three Worley octaves were only ever read summed. The first
  shape pass doubled the trace with six lookups a sample; the sun march, the weather lookup done before the curl so a
  clear sample leaves after one fetch, and reusing the sun energy of the last dense sample took it back to +5 to +12 %.

- **Trap 2.85-a: two passes of one material draw in no promised order.** The underwater pass is a multiply pass and an add
  pass (`next_pass`), both with `depth_test_disabled` and the quad at the camera, so they sort at the same distance. With
  the same `render_priority` the add pass ran first and its scattered light was multiplied by a transmittance near zero:
  the horizon was black, not teal. Give the later pass the higher priority (100, 101).
- **Trap 2.85-b: `return` is not allowed in a `fragment()`.** The shader compiler says so only at run time, and the dummy
  renderer of a headless run prints it too (`SHADER ERROR: Using 'return' in the 'fragment' processor function`), so
  every headless test of the water module shows it when the surface shader is wrong. Use `if/else`.
- **Trap 2.85-c: the waterline is where the CPU and the GPU disagree.** `get_height_at()` matches the waves on screen to a
  few percent of the wave height; a lens within that of the surface is under the mesh as often as the query says it is
  over it, and then rays that go down through the water reached the sea floor with no water drawn and no fog. The pass
  lifts its plane by `0.04 + 0.04 * wave_height` m, so the doubtful band counts as water.
- **Trap 2.85-d: Box3D rings where Jolt and GodotPhysics3D settle.** A light body (200 kg/m3) bobbing in and out of the
  water with `linear_drag` 0 grew its amplitude on Box3D (0.35 to 0.65 m in 10 s) and decayed on the other two: the same
  explicit force, a different integrator (Box3D's substeps feed energy into the spring). The drag is the only damping in
  volume mode, so it defaults to 3 per second; at 1 the box was still hopping after 25 s on Box3D (range 0.28 m, down
  from 0.31 m) and the Archimedes check read 0.98% off, a mean over a bounce; Jolt had settled to 0.02 m.
- **Trap 2.85-e: sampling the drop of a bobbing body once a second shows a slow wave that is not there.** A 1 Hz buoyancy
  spring read at 60 ticks aliased into a 12 second "period" and a decay that looked ten times too slow. Take the range
  over a window (`max - min` every 120 ticks), never single samples.
- **Trap 2.85-f: `root.add_child()` in a `SceneTree` script's `_initialize()` does not put the node in the tree yet.**
  `get_global_transform()` on it is an error and returns identity; `get_total_volume()` of a hull in a body built there
  used it. Use the local transform when `is_inside_tree()` is false.
- **Trap 2.85-g: a dev build is 50 to 100 times slower than a release one on the water queries.** One `get_height_at()` is
  about 100 us at `-O0` against 2.5 us optimised, so a 100 vertex hull costs 10 ms in the editor's dev build and the
  numbers of `webgpu_tests/buoyancy/perf.gd` mean nothing from it; time hulls in an optimised build.
- **Trap 2.85-h: a texel is a point, a texture lookup is a cell.** The FFT output's texel `i` is the sea at `i * tile / N`;
  `texture(t, i / N)` returns the blend of texels `i - 1` and `i`, half a texel (0.78 m on the 400 m tile) away, so a
  water shader that samples at `p / tile` draws the sea shifted from its own spectrum. Nothing that compares the GPU's texels
  with the CPU's modes can see it (`--verify` reads the texels, rms 0.053 m, and passed throughout), and trap 2.79-c's
  shift check only covered the cascade offsets. Compare the **drawn** surface: `buoyancy/surface_match.gd` renders a slab of
  the scene and finds the profile in the picture. Measure the picture, not the data behind it.
- **Trap 2.85-i: a boat in the ground capture is a shoal.** With `shore_waves` on (the default) and the default
  `shore_capture_mask` (all layers) every floating mesh is photographed as sea floor: the waves round it are damped to 15% and a
  shore wave stands next to it. It looks exactly like a body riding "invisible waves", and the height queries agree with
  it (they follow the shore), so no height check sees it. `NOSHORE=1` in `demo.sh` (shore_waves 0) is the quick test: if the
  slab or the flat patch goes, it was the capture.

120. **Two engine builds running one project deleted each other's shader caches** (2026-12-07, board task 123).
  `ShaderRD::initialize()` removed every cache group directory the running build would never ask for, so two worker
  builds testing copies that share `user://` (or an editor beside an exported run) pruned each other mid-run: dozens of
  `f.is_null()` errors at `shader_rd.cpp`'s cache save and a full recompile on every start, which looked like a bug in
  whichever branch was under test. A group is now pruned only when its newest file is a day old, and a save recreates a
  directory pruned under it.
121. **Ray traced passes must use the frame's jitter when they rebuild positions from depth** (2026-12-07, §2.70).
  `scene_data->view_projection` carries no TAA/DLSS/FSR 2 jitter (the renderer adds it when it writes the scene UBO,
  `RenderSceneDataRD::get_cam_projection()`), but the depth buffer was rendered with it. Positions came out up to half a
  pixel off, grazing floors started ambient occlusion rays inside themselves, and DLSS's jitter sequence turned that into
  a dip every ninth frame. `RaytracingEffects::FrameParams` takes `jitter` and `prev_jitter` now; any new pass that
  reconstructs from depth must go through the RT scene UBO, not its own matrix.
122. **A flicker that only Ray Reconstruction shows can be the content's, not the renderer's** (2026-12-07, board task
  125). A window in the racing game popped white for single frames under DLSS RR. A long bisect blamed each RT effect
  in turn; what it actually was: the game's `tower.gdshader` passed the instance seed through an ordinary (interpolated)
  varying, which arrives a few ULPs off per pixel and per jittered frame, and `fract(sin(x) * 43758.5453)` turned that
  into a different random number, so a "lit window" near its threshold speckled. It did so natively at 18 pops in 106
  frames; DLSS Super Resolution's history clamp hid it and RR, which keeps detail, showed it. `varying flat` fixed it.
  Before bisecting renderer settings, run the same capture natively without any upscaler and switch off the material
  terms (emission first) one at a time: a pop that survives with every engine effect off belongs to the content.
123. **A helper function put next to `fog_process()` is not there in the depth passes** (2026-12-07, §2.88).
  `scene_forward_clustered.glsl` has `fog_process()`, the atmosphere helpers and the cluster helpers inside one
  `#ifndef MODE_RENDER_DEPTH` block, so a function added beside them does not exist in the normal-roughness variant
  (`MODE_RENDER_DEPTH` + `MODE_RENDER_NORMAL_ROUGHNESS`) that the SSR and the ray traced reflections read. The error
  that shows is "no matching overloaded function found" followed by "missing #endif" at the call, which looks like a
  typing mistake, and every variant fails together. Put anything the normal-roughness pass calls above that block. To
  see what glslang saw, copy the dump after "ERROR: code:" out of the log, strip the line-number column and run
  `glslangValidator -V -S frag --target-env vulkan1.2` on it (`-E` shows the preprocessed text).

124. **Moving casters must not dirty the pages of a cached shadow clipmap's far levels** (2026-12-07, §2.89). A page of a coarse level covers
    a lot of world (35 m at level 4 of Medium, 560 m at level 9), and a shadow caster that moves dirties the pages it crosses in
    every level, so 152 racing craft parts made the first clipmap draw 9 million triangles a frame, four times the cascades'. Level
    count, page size and draw budget did not matter: the cost was the scene under the page, not the page. The fix is structural:
    moving casters live in a second, small layer of the near levels and are left out of the far ones. A cheap check that this
    stays true: `viewport_get_shadow_clipmap_info()` reports `pages_dynamic_drawn` and `passes`, and the capture's triangle count
    in a scene with movers should be near the cascades', not a multiple. Related: do not poll a shared scratchpad name; another session
    overwrote `build1.log` and the build looked like it had failed.

125. **A feature's scene-shader code must be guarded for every variant it lands in, and tested next to the other features** (2026-12-07,
§2.88, §2.89). Weather's functions compiled into the SDFGI voxelisation pass (`MODE_RENDER_SDF`), which has no
`weather_mask_texture`, and the shadow clipmap's into `shadows_disabled` materials, which have no `quick_hash()`. Every
check passed: each tier ran its own feature with the others off. The racing game found it at once (an abort on one track,
no first frame on another). Guard the definitions exactly like their only caller, and add the feature to
`webgpu_tests/scene_variant_guards/`, which turns the scene-shader features on together.
126. **A full-size native game window on Xvfb measures the copy, not the GPU** (2026-12-07, found by the racing game). Each
1080p frame copied from NVIDIA Vulkan to Xvfb takes about 70 ms, so the game runs at about 12 fps, the 4080 idles at about
210 MHz and `viewport_get_measured_render_time_gpu` reads about 5 times too high and noisy (22 to 25 ms for every arm, no
pattern between them). Keep the 3D at full size but show it small: root `content_scale_mode` VIEWPORT, `content_scale_size`
1920 x 1080, the window a quarter of that, then average every frame (skip the two after any readback). That gave 75 fps,
2805 MHz and 4.7 ms. Any GPU time measured under Xvfb at full window size before this is suspect (§2.76, §2.86, §2.89).
127. **A shader's defines must not change while its groups compile** (2026-12-07). The rare export-bake abort
(`free(): invalid next size` after a garbled "Error compiling", about 1 bake in 15) was a use-after-free: the shader baker
calls `ShaderRD::refresh_all_general_defines()` on the main thread to swap every shader's defines to the export target's and
back, and `set_general_defines()` freed the `CharString` that the editor's own background compiles
(`_compile_variant()`, worker threads) were still appending to a `StringBuilder` by pointer. An ASan editor
(`use_asan=yes debug_symbols=yes`) caught it on the first `bake_key` run. `set_general_defines()` and
`set_variant_define_text()` now wait for every version's compiles first; ASan then passed 10 runs of 10. Text that a
background compile reads by pointer is only replaced after `_compile_all_versions_ensure_finished()`.

## 4. Archive: completed work

One entry per phase or task arc, kept for cross-reference only. Round-by-round investigation trails,
exact diffs and every superseded hypothesis are in git history (`git log`, and §5's retired docs).
**All of this is `DONE` unless the entry says otherwise.**

**Legacy numbers**: source comments and test scripts still cite the old `Phase N` / `Task N.M`
identifiers. Each entry below names the phases and tasks it absorbed, so grepping this file for
`Task 12` or `Phase 15` still lands in the right place.

### 4.1 Phases 0-6: the original sprint (March 2026)

`webgpu` SCons option, driver registration, the four driver classes, Emscripten bootstrapping,
buffers/textures/samplers/bind groups/pipelines, 2D then 3D rendering, compute, timestamp queries,
push-constant emulation, export preset + HTML shell, build/browser/benchmark testing, then the
Mobile-renderer feature gaps (GPU skinning, SubViewport+SSAO+Bloom, `texture_get_data()` async
readback, reflection probes, omni shadow cubemaps). End state: ~6,800 lines across 9 files in
`drivers/webgpu/`, 278 shaders converting, 0 Tint failures, 0 Dawn validation errors. The
architectural decisions this produced (push constants at group(3)/binding(120), subpass flattening,
barriers as no-ops, shadow-copy buffer mapping, no 3-component formats, 256-byte copy alignment, max
4 bind groups, device import via `WebGPU.importJsDevice()`) are documented in `CLAUDE.md` and
`drivers/webgpu/README.md`, which are the live copies.

### 4.2 Phase 7: audit and hardening (April 2026)

22 audited items: fence signalling via GPU callback, `buffer_unmap` flush, dynamic buffer offsets,
format-aware bytes-per-pixel, 16-bit Unorm/Snorm remapping (a real bit-pattern bug, not just an
interpretation change), swap-chain format from the device's preference, sampler filter validation,
depth-fallback substitution (user-visible via Bokeh DOF), the `textureGather` hole in the
reclassification heuristic, sync-scope splitting, push-constant ring overflow, debug labels. MSAA
resolve, indirect-draw count buffers, swap-chain `LoadOp`, `command_render_clear_attachments` were
each investigated and closed as inactive/intentional/dead. Three entries survive as §2.13.

#### The last three TODOs: closed 2026-10-14 (old §2.13)

- **7.15, `WGUniformSet::temp_views`**: no leak. `uniform_set_free()` releases every entry, along
  with the `rw_shadow_*` views and textures, every cached rebind group and `handle`. Growth is bounded
  per set rather than per frame: the only place that appends during rendering is
  `_get_compatible_bind_group()`, reached once per (uniform set, target layout) pair because
  `rebind_cache` short-circuits every later call.
- **7.17, `WGPipelineWrapper::specialized_modules`**: no leak. There is one `pipeline_free()` for
  both pipeline kinds and it releases `specialized_modules[0..5]` after the handles.
- **7.8, `buffer_map()` returning a shadow copy**: inherent, and now documented where it bites.
  The *upload* direction is correct by design and already described on
  `API_TRAIT_BUFFER_MAP_RETURNS_SHADOW_COPY`. The *readback* direction has two mechanisms, and
  neither can block: `buffer_get_data_direct()` keeps a persistent staging buffer per buffer, hands
  back the previous frame's bytes and returns **false** on a first call (so it never passes off zeros
  as data); `buffer_map()`'s readback branch pumps `wgpuInstanceProcessEvents()`, then checks
  `wgpuBufferGetMapState()` directly and copies `getConstMappedRange()` if the JS side mapped even
  though the C callback had not fired. Only when both fail does it return the zero-filled shadow,
  which cannot be avoided, since completing a `wgpuBufferMapAsync()` needs a turn of the JS event loop
  that a synchronous `RenderingDevice` call in a single-threaded build cannot yield. **The contract is
  therefore: a readback is at best one frame old, and a first readback can come back empty.** That
  branch now says so once (`WARN_PRINT_ONCE`) instead of letting a caller chase the zeros.
  No per-frame render path depends on it: the engine's readback callers are all script- or
  editor-facing: `mesh_storage.cpp`'s surface and multimesh reads, `gi.cpp`'s VoxelGI octree save,
  `particles_storage.cpp`'s AABB. Those *are* observable to a game that calls
  `ArrayMesh.surface_get_arrays()` or `MultiMesh.get_buffer()` on the first frame, which is the
  honest limitation to document rather than fix.

### 4.3 Phase 8: Godot 4.7.2 upstream sync (September 2026)

Merge, not rebase (`14d2857f66` carries the conflict-resolution writeup). Driver adapted to the
interface changes. The sync's one real regression was `scene_forward_mobile.glsl`'s Tint crash: a
genuine Tint bug in `ConvertUserCall`'s texture-parameter propagation, triggered by 4.7's new LTC
area lights, worked around with a 13th SPIR-V pass rather than patching vendored Tint. Also fixed
here: `writeonly` storage buffers failing conversion, `inline_opaque_functions` silently no-op'ing on
real engine SPIR-V, pipeline-layout creation failing for `SceneForwardMobileShaderRD` (all 3D draws
silently dropped), depth textures bound with a `Filtering` sampler (both the layout and the runtime
bind), and a `DirectionalLights` buffer-size mismatch root-caused to `flatten_binding_arrays()` after
a spec-constant red herring.

### 4.4 Phase 9: Forward+ (Clustered) support (September 2026)

The largest arc in the project: 46 rounds against real hardware and the user's own project. Fixed,
among dozens: `cluster_render.glsl`'s two conversion crashes, subgroup support for the precompiler,
Sint/Uint/Float sample-type mismatches across SDFGI/VoxelGI/GI shaders, cluster-building and
framebuffer-attachment bugs, SSAO/SSIL via a pre-DCE SPIR-V capture pass, volumetric fog, the SDFGI
packed-format reinterpretation trick, read_write-storage splitting for the legacy spec-constant path,
cross-variant bind-group reuse, SDF voxelization pipelines with no attachment on either side, FSR1
and FSR2 end to end (formatless storage images, an FP16 Tint crash, a compute-pass intra-pass
sync-scope violation, a second unaudited `imageAtomicMin/Max` site, a `dilatedDepth` naming false
positive, and the render target's deliberate lack of `TEXTURE_USAGE_STORAGE_BIT`).

**The headline finding: the SDFGI brightness runaway (Rounds 29-46)**: `rgba16sint`/`rgba32sint`
lightprobe textures need `readonly-and-readwrite-storage-textures`, absent on the test adapter, so the
driver splits them into a write-only storage side plus a shadow texture refreshed by an explicit
per-bind GPU copy. **That copy's extent used `depth` (always 1 for a 2D-array texture) instead of
`layers`**, so only layer 0 of 30 was ever refreshed and every other layer read stale/zero data
forever. Confirmed by a synthetic repro reproducing the exact growth shape, then by a 300 s real-GPU
capture of the scene that had run away to white in every prior round: zero brightness change, zero
errors. Rounds 30-45 are a catalogue of disproved hypotheses (clamping, quantization damping, cache
staleness, texture identity, Dawn hazard races, push-constant delivery, parallelism): do not
re-litigate them. Also closed here: Task 9.15 moved vertex-stage read_write storage demotion to a
Tint IR transform, made the format-remap text passes memcpy-safe and removed a dead WGSL-text pass.

### 4.5 Phase 10: sweep, and the two toolchain tasks (September-October 2026)

- **Task 11 (the non-dlink export abort**: root-caused to a 4-byte heap overflow inside Emscripten
  4.0.11's vendored `emdawnwebgpu` (`new WGPUInstanceImpl(desc)`: 32 bytes allocated, 36
  zero-initialized), found with a clean ASan report after eight rounds of it masquerading as a Godot
  bug) the overflow lands on whatever allocation sits next, so it surfaced as four different
  symptoms depending on binary layout, and `variant/extensions_support` was never the real variable.
  One real independent bug was found and kept along the way: the device was imported via
  `importJsDevice()` with no `parentPtr`, so its async events were tracked under the wrong instance.
  **Closed 2026-10-14 on Emscripten 6.0.9. The abort is gone**, on two kinds of evidence, because
  a clean load alone would not have been enough (the overflow was heap-layout dependent, so "it
  works today" could just mean the stray bytes landed harmlessly again):

  1. **The mechanism no longer exists in the vendored port.** 6.0.9's `webgpu.cpp` has
     `wgpuCreateInstance()` call a static factory (`WGPUInstanceImpl::Create(descriptor)` →
     `AcquireRef(new WGPUInstanceImpl())`) whose constructor takes **no descriptor**, has an
     explicit member-init list (`EventSource(GetNextInstanceId())`) and a real body; the
     descriptor's state is *assigned* into the already-constructed object afterwards. The
     descriptor-taking constructor whose compiler-generated whole-object zero-init wrote 36 bytes
     into a 32-byte allocation is gone, and `grep "new WGPUInstanceImpl"` finds only that one site.
  2. **Two differently laid out non-dlink binaries load clean**, which is the axis that used to
     decide whether the stray write hurt: `webgpu_tests/test_project` exported with
     `variant/extensions_support=false` as **release** *and* as **debug** (the debug template is
     where a different stale-layout crash had reappeared before). Both print the banner,
     `WebGPU 1.0 - Forward+`, `Emscripten 6.0.9, single-threaded, no GDExtension support`, build the
     full shader-coverage scene and render. Zero aborts, zero `unreachable`, zero dlmalloc or
     `EventManager` assertions, zero WebGPU errors: the only `ERROR:` in either log is the
     fixture's own `look_at` misuse, which the dlink control shows too. The dlink control
     (`extensions_support=true`, with its 47 MB `index.side.wasm`) is identical but for the
     `GDExtension support` line, so the old "works with extensions, aborts without" correlation is
     simply absent rather than inverted.

  **Not repeated**: the ASan build that originally produced the diagnosis. An ASan web template
  relink costs far more than this result is worth now that the upstream code shape is gone, and ASan
  changes the very heap layout the bug depended on. The Round 6 `parentPtr` fix stays in the tree
  (`rendering_context_driver_webgpu.cpp` passes `instance` to `importJsDevice()`), still correct and
  still unrelated to this crash.
- **Task 12: threads**: `threads=yes dlink_enabled=no` (the common case) root-caused and fixed
  (`6893725f61`). `threads=yes dlink_enabled=yes` was then made to boot clean via the two Emscripten
  toolchain patches in `misc/emsdk_patches/`: `0001` an `ASM_CONSTS` initialisation race in the
  dylink+pthread glue (a hard hang for as long as the configuration existed), `0002`
  `-sEXPORT_ALL` re-exporting the `HEAP*` views eagerly (~11 `growMemViews` TypeErrors per load,
  silently dropping later `Module` exports on worker threads). Both are dlink-only and both need a
  pthread worker to fire. **Bug #1's structural consequence is permanent and worth knowing: WebGPU
  handles live in a per-thread JS table, so handle creation stays on the thread that imported the
  device.** Whether threading is worth shipping is §2.5.
- Tasks 10.1-10.4 (the sweep itself) were overtaken by `local_ci.sh` running green end to end
  (Task 42) and by the 4.8 interface audit; what is genuinely left of them is §2.13 and §2.14.

### 4.6 Phase 11: Box3D as the default 3D physics engine (September 2026)

`modules/box3d_physics/` implements `PhysicsServer3D` on official `erincatto/box3d` (`9e5a4cd`, MIT,
C17, vendored in `thirdparty/box3d`), registered as `"Box3D Physics"` with default priority. Chosen
over the `Stink-O/box3d-godot` GDExtension because that one only exposes its own nodes and cannot
back `RigidBody3D`/`CharacterBody3D`/`Area3D`. Validated by headless GDScript scenes run against
Box3D, Jolt and GodotPhysics3D with matching results. The structural differences that trip people up
(per-(object, shape) instances with baked transforms, `_custom_filter()` making every layer/mask and
area-monitoring decision because Box3D's filter bits are symmetric, areas as sensor shapes on a
static body, a hand-written narrow phase for `body_test_motion`, single-threaded on web) are in
`CLAUDE.md`. Remainders are §2.23.

### 4.7 Phase 12: light projectors and positional shadows (September 2026)

Verified against native Vulkan: mean absolute difference 0.007 with no pixel above 16 on the user's
project; spot-only and omni-only scenes 0.000 / 0.016. No defect found.

### 4.8 Phase 13: CI editor builds ship the WebGPU shader baker (September 2026)

CI editors were built without `webgpu=yes`, so they shipped no `WEBGPU_SHADER_BAKER_ENABLED` and no
`tint_convert_cli`; `tint_convert_cli` also had no Windows port. Both fixed: the tool now builds on
Windows via Git Bash + LLVM `clang++`, objects go in a per-OS `.build/<os>/` so a checkout shared
with WSL cannot mix ELF and COFF, and the CI editor artifacts ship the binary next to the editor
(inside `Contents/MacOS` on macOS).

### 4.9 Phase 14: specialisation constants as pipeline constants (September 2026)

`freeze_spec_constant_ops()` is now conditional: anything
`spirv_preprocess::spec_constants_overridable()` accepts survives into WGSL as `@id(N) override` and
is set at pipeline creation through WebGPU pipeline constants. One base module per shader, no runtime
re-conversion. Rejected cases (non-scalar constants, an `OpSpecConstantOp` Tint cannot lower,
spec-constant array sizes/composites/workgroup sizes) are frozen to defaults and go through the
legacy re-patch-and-re-convert path. All-or-nothing per shader. Premise was verified empirically
first: across all 196 real engine shader variants, **0** were unsupportable. Also in this phase: the
13 shaders missing from `SHADER_REGISTRY` added (sweep 196 → 274 modules, 0 failures), two wrong
stage declarations that had silently disabled two more, and an `EM_ASM` body split by the
preprocessor (now caught by a pre-commit hook needing no Emscripten).

### 4.10 Tasks 13, 29-37: export-time shader baking, end to end

One visible bake warning chased into seven defects. Final state
`{baked: 392, precompiled: 1, cached: 1, translated: 0, specialized: 0}` on a cold start with storage
cleared: **zero runtime shader translation**.

| task | what it was |
|---|---|
| 29 | `BuiltIn ViewIndex` from a multiview variant the XR-off editor still compiled; fixed in the baker *and* at source (`vrs.cpp` left `VRS_RG_MULTIVIEW` on) |
| 30 | `translated` conflated a real baking gap with spec-constant re-conversion; split into `translated`/`specialized`, proving all 37 were real |
| 31 | The baker compiled with the **editor's** device capabilities, not the export target's → 37 → 16 |
| 32 | Materials embedded in scenes are not enumerated by the baker (real gap, not the cause of the 16) |
| 33 | A stale `user://` shader cache permanently shadowed the export's baked cache, once defeating baking entirely (`baked: 0, translated: 193`); `res://` now searched first |
| 34 | A pathless `StandardMaterial3D` created during the first frame, reachable by no exporter walk; fixed by baking every live version instead |
| 35 | Monochrome glyph atlases expanded LA8→RGBA8 on every upload; now rasterised RGBA8 directly. Its follow-up: the fix made every glyph match the colour-glyph test, so **all text rendered white** until a per-glyph `color_glyph` flag replaced atlas-format sniffing in both text servers |
| 36 | Editor and template built from different commits → different `GODOT_VERSION_HASH` → the whole baked cache silently unreachable. Now warns at runtime |
| 37 | `RGB8 not supported by hardware` described an unconditional expansion as a per-GPU shortfall |

Task 13's own Phases 1-4 (a record-then-bake subsystem for spec-constant variants) were **removed**
as dead weight once Phase 14 landed, together with the bug surface they kept producing. The one thing
export-time baking structurally cannot cover is a shader that does not exist at export time
(`Shader.new()` + `set_code()`); the right answer there is persistence, not precomputation: a
per-viewer IndexedDB WGSL cache keyed by the SPIR-V hash `_spv_to_wgsl_cached()` already computes.

### 4.11 Task 14: load time and the loading bar

Cold stall on the user's project went **~9.2 s → ~1.0 s**, mostly from §4.10 plus turning
`verbose_stdout` off (~1.5 s) and glyph-atlas upload coalescing in `frame_pre_draw` (~800 ms, 41%;
66 → 31 MB uploaded before the first frame). Separately, the startup no longer runs as one unbroken
`callMain()`: it is split into frame-sized steps with per-phase progress pushed to JS, so the loading
bar covers the engine's own startup instead of stopping at "download complete" (~48 ms cost). Before
that, `godot-before-callmain` + two `requestAnimationFrame`s and a "Starting engine..." notice made
the freeze legible. Remaining wall-clock work is §2.4.

### 4.12 Task 24: anti-aliasing (MSAA 2D/3D, TAA, DOF)

Eleven distinct bugs from user reports of black screens, error spam and silently corrupted DOF, over
five rounds against the real project: MSAA sample-count clamping (WebGPU accepts only 1 or 4),
`copy.glsl`'s destination-format gap for TAA's 2-channel velocity buffer, `ClusterDebugShaderRD`
building an unused bind group every frame, a completely unimplemented `command_resolve_texture()`
(MSAA was never resolved at all), a depth/float sample-type fallback feeding fake zero depth to DOF,
an unclamped core sample-count table, an SDFGI/VoxelGI texture-array binding split that never worked
during export-time baking, a multisampled-depth reclassification gap, a regressed older depth/float
check, a missing Forward+ DOF-depth guard Forward Mobile already had, and a format-converting
compute-shader resolve fallback for the one case WebGPU's native resolve structurally cannot handle.
Commits `79ce22b0c1`, `0979f8238a`, `96e8ef446a` + a final round-5 fix.

#### The `_depth_alias` mechanism: removed 2026-10-14 (old §2.12)

Tint splits a mixed-usage depth texture into two globals (Depth at binding B and a Float alias at
B+1, named `*_depth_alias`) and the driver used to scan the generated WGSL for that name and
synthesise the extra BGL entry, merged-layout entry and bind group entry it implies, in five places.
All of it was dead, for a structural reason: Tint only emits the alias for an *ambiguous* (`depth = 2`)
`OpTypeImage`, and `spirv_preprocess.cpp:2008` rewrites every `depth = 2` image to `depth = 1` before
Tint ever sees the module, so one `texture_depth_2d` variable now serves both sampling modes. Checked
as well as argued: **0** occurrences of `_depth_alias` in `wgsl_precompiled.gen.h` and **0** across
all 216 baked shader containers of a real project's export. It had already cost one investigation
round by looking live, so a comment at the old declaration site records why it cannot come back.

The second half of that item (adding the reverse depth/float fallback to the plain
`UNIFORM_TYPE_TEXTURE` branch, which its combined-sampler sibling has) was **deliberately not done**.
It is robustness rather than a fix, and §4.14 is the record of it having actively hidden a hard Dawn
error behind quietly wrong pixels. Leaving the loud failure is the better default; if it is ever
added it should be behind something that still reports.

Regression check, after: smoketest 21/21 (swiftshader: the real GPU was unavailable, see §2.27),
driver unit 370/370, shader corpus 14/14, preprocessing 238/238, and a `dev_mode=yes` web build clean.

### 4.13 Tasks 38, 41: Firefox

Two independent blockers, both fixed and verified in both browsers. **38**: `enable subgroups` is
Chrome-only, so Firefox rendered **no 3D at all** (UI only). Fixed by
`spirv_preprocess::lower_subgroup_ops()`. **41**: `rgb10a2unorm` storage textures fail on Firefox. Fixed by promoting the three `texture-formats-tier2` storage formats when the device lacks the
feature (`rgb10a2unorm` → `rgba16float`), taking Octmap from 14 validation errors to 0.

### 4.14 Tasks 42-45: the test tiers became real

- **42**: first full green `local_ci.sh` (12 passed, 0 failed, 1 skipped), after two harness fixes.
- **43**: `create_local_rendering_device()` returned null with no diagnostic. Fixed, and the
  diagnostic immediately disproved this task's own premise (the scene was running OpenGL).
- **44**: **ten demo scenes were testing OpenGL, not WebGPU**, silently, because Godot picks the web
  driver from `rendering_method.web`. Fixing the harness exposed four real failures, all fixed: canvas
  SDF `R16_SNORM` → `R16_SFLOAT` (735 errors → 0), `depth_buffer` (group 1) excluded from
  `_reclassify_single_component_depth_textures()` (44 errors each → 0, `5f4b63c136`), the depth
  back-copy switched to `copy_depth_to_rect()`'s `r32f` variant instead of an `rgba16f`-declared one
  (49 errors → 0), and block-aligned compressed texture-to-texture copies (BPTC no longer black).
  Both bugs behind Godot's `DEPTH_TEXTURE` (proximity fade / refraction) were independent.
- **45**: `Gradient{Texture1D,Texture2D}::get_image()` regenerates instead of reading the GPU back,
  taking `demo_compute_heightmap` from the tier's last skip to a pass. The driver's readback cache is
  one-shot consume-and-requeue, so a *single* call can never see its own result.
- Also here: the CI scene-smoketest job had been testing nothing for as long as it existed; the
  octmap filter needs six storage images where WebGPU guarantees four (found by reproducing a
  CI-only failure locally with `CI=1`); and CI was shipping an unbaked template and saying so 274
  times.

### 4.15 Task 46: performance audit

**Landed**: the shader container no longer ships SPIR-V it will not use: `index.pck` 101.5 MB →
57.1 MB (−43.7%) with every behavioural counter byte-identical; SPIR-V is 66.8% of a baked container's
payload. A dead nested scan was removed from `command_bind_render_uniform_sets()`. The per-frame half
is **instrumented, not fixed** (`godotWebGPUFrameStats`): everything else found in the per-draw path
was already handled. Measured on swiftshader, which is how §4.17's Forward-Mobile-vs-Forward+ trap
was found and corrected: an export warning written on that wrong conclusion was removed again.
Open descendants: §2.6, §2.20, §2.22, §2.27.

#### §2.3: a dlink export under network throttling (closed 2026-10-14)

Every number this project had ever taken was over loopback, where a 40 MB download costs ~130 ms.
`profile_phases.mjs` now has `--throttle` (CDP `Network.emulateNetworkConditions`, named profiles)
and `--compress` (`Content-Encoding: gzip`, which every real host does and none of this suite's
servers did), so the question could finally be asked. All figures: `godot-demo-projects/3d/platformer`,
real GPU, cold profile, Chrome, time from navigation to `before-callmain` (the load phase: fetch +
instantiate + shell, excluding the engine's own CPU stall). This table is the **unbaked** export
(pck 1.09 MB) on purpose: with the wasm as ~97% of the payload it isolates the dlink term. The
representative baked configuration is the last bullet below, and §2.27.

| link | non-dlink | dlink | penalty |
|---|---|---|---|
| loopback | 0.51 s | 0.50 s | none |
| fibre, 100 Mbit | 4.05 s | 4.65 s | +0.60 s (+15%) |
| cable, 20 Mbit | 17.9 s | 21.3 s | +3.4 s (+19%) |
| dsl, 5 Mbit | 70.8 s | 83.8 s | +13.0 s (+18%) |
| cable + gzip | 6.17 s | 6.71 s | +0.54 s (+9%) |
| dsl + gzip | 21.8 s | 23.5 s | +1.6 s (+7%) |

**The premise was wrong.** The fear was ~20 s of download that could not overlap compilation. The
non-streaming `WebAssembly.instantiate` of the 45.3 MB side module measures **46-52 ms at every one of
those bandwidths**: constant, because it is compile time, and Chrome's baseline compile of 45 MB is
that fast. Nothing else is serialised: the penalty tracks bytes exactly. dlink's payload is 49.8 MB
against non-dlink's 42.0 MB (+19%), because dlink moves the whole engine into the side module
(`index.wasm` 40.7 MB → 1.3 MB, `index.side.wasm` 45.3 MB) and triples `index.js` (0.28 → 2.1 MB).
Gzip shrinks the *relative* penalty too, since the extra JS compresses well.

**The preload mitigation is refuted, not deferred.** A `<link rel=preload>` or early `fetch()` of
`.side.wasm` can only recover time when the connection would otherwise be idle, and it never is: the
side module's fetch begins within ~150 ms of the main module's finishing, and in a realistic export
the pck is downloading across that whole window anyway. Overlapping two downloads on one
bandwidth-limited link does not make them finish sooner. Do not implement it.

**What the numbers do say:**

- **Serve compressed.** 3.5× end to end (81.2 s → 23.5 s on the representative baked export at
  20 Mbit); brotli is another ~17% over gzip (9.5 vs 11.9 MB for the side module). Nothing in this
  repo mentioned it: see §2.22.
- **dlink also costs ~12% engine CPU**, not just bytes: identical work through the side module's PLT
  measures `containerCreateMs` 7419 ms vs 6615 ms non-dlink, same project, same build, both
  translating the same 355 shaders. Two non-dlink runs agreed to within 1% (6615 / 6560 ms), so the
  gap is well clear of the noise. Previously unmeasured, and the stronger reason to prefer a
  non-dlink export where GDExtension is not needed.
- On the **representative** configuration (baked, editor and template from the same commit, 20 Mbit)
  dlink's share falls to **+3.3 s raw / +0.7 s gzipped (+3-4%)**, because §2.27's 150 MB pck dwarfs it.

The whole exercise also produced §2.27, which is a much larger effect than the one it set out to
measure.

### 4.16 The Tint / SPIR-V arc

*Superseded 2026-10-25: Tint was replaced by SPIRV-Cross and deleted (§4.36). This entry is the history of the Tint
years; its pass and patch numbers refer to that tree (tag `pre-SPIR-V-Cross`).*

The pipeline was `GLSL → SPIR-V (glslang) → 12 binary-rewriting passes → WGSL (Tint, linked in) → GPU`,
with Tint vendored under `thirdparty/tint` (its patches were listed in `thirdparty/README.md`).

- **naga → Tint (May 2026)**: replaced the 1.1 MB prebuilt Rust/WASM naga blob with Google's Tint
  (C++20, BSD-3) specifically to make an upstream PR possible: Godot has no Rust dependency and no
  precedent for prebuilt WASM in-tree. The 6,500-line Rust preprocessor became
  `spirv_preprocess.cpp`; `naga_to_tint_debugging.md` (§5) mapped each regression back to the naga
  pattern that had already solved it.
- **Fixes with their own tasks**: 15 (`particles.glsl` ICE from the Dawn `db49a549` → `b975919d`
  resync (vendored Tint patch 0010), 16 (export fails to load when shader baking is on) patch
  0011), 17 (`rewrite_copy_logical`'s naive opcode swap produced invalid SPIR-V for real UBO struct
  copies), 18 (SPIR-V 1.4+'s `OpEntryPoint` interface-list rule triggering a real Tint reader bug),
  21 (the SPIR-V 1.3 downgrade turned out unnecessary: fixed properly in vendored Tint, removing two
  preprocessing passes), 23 (that removal regressed `eliminate_dead_resources()`, reintroducing "18
  samplers in the Vertex stage"), 19 (two more instances of Task 8.7's blanket-visibility bug on
  depth-alias entries).
- **The 154 export-time bake warnings**: Class 1 (100×, `OpSelect` condition/result vector-size
  mismatch) fixed by a new `broadcast_select_scalar_condition()` pass; Classes 2-3 (`ZeroExtend`
  needing SPIR-V 1.4, and generic Tint crashes) were root-caused in Tasks 22 and 26 to **WGSL
  language limits on variants WebGPU never selects**. All benign, bake-time only, never dispatched
  at runtime, and the baker now skips them up front instead of forking a doomed child. Task 29 closed
  the last one. Note Class 1's entry once claimed a fix that was not in the working tree: the code
  was written twice.

### 4.17 Phase 15: Godot 4.8 upstream sync (October 2026)

`webgpu-4.7.2` + upstream `e7cfa294a0b81bed7986be04a848cc1832a3f083`: 2,794 commits, 3,872 files, 109
conflicts. Box3D rewritten for 4.8's split physics headers; driver adapted and interface-audited.
Every container-runnable tier green (§1), `warnings=extra werror=yes` clean across 9 web and 600
native objects.

**Then the first real-hardware run found two black-3D regressions the whole green suite could not
see** (because swiftshader runs Forward Mobile, SSAO/SSIL are Forward+-only, and SDFGI voxelization
lives in `scene_forward_clustered.glsl`): SSAO's `RB_FINAL` kept this fork's old `RGBA8_UNORM`
override after upstream moved both `ssao_interleave.glsl` and the texture to `r8` (and one invalid
bind group invalidates the whole command buffer, so `Queue.Submit` dropped every 3D frame) and
4.8's new `STORAGE_ATOMIC` usage bit on SDFGI's geometry-facing texture was requested unconditionally
although WebGPU has no texture atomics. Both fixed and verified on an RTX 4080 SUPER: Chrome 0 errors
(was 6,658+), Firefox 0 real errors, both reporting Forward+, matching a native-Vulkan capture.
Trap 11 in §3 is this phase's main lesson.

### 4.18 Phase 16: the git lineage repair (October 2026)

A past history rewrite had detached this fork from upstream entirely (`merge-base` landed in November
2015), so an upstream sync wanted to replay ~85,000 commits instead of ~2,800. Diagnosed, then
**repaired** from the `backup/pre-claude-author-strip` branches: `webgpu-4.8`, `webgpu-4.7.2` and
`main` are grafted back onto upstream's real lineage with every tip tree byte-identical and no commit
invented (force-pushed 2026-10-05). Nothing special is needed any more: merge upstream normally. The
`git replace` refs and the superseded regeneration script are in this phase's history. **Do not
delete `backup/pre-lineage-repair/*` or `backup/pre-claude-author-strip*`.**

### 4.19 Phase 17: the Forward+ feature matrix (October 2026)

`webgpu_tests/forward_plus/`: 64 features, each rendered off and on, asserting the frame changed by a
calibrated amount with no driver errors. Thresholds are one third of the delta measured on **native
Vulkan** through the same fixture (`-- --fp-matrix=DIR`): never on WebGPU, which would bake in
whatever the port currently does, bugs included. 10 further features are listed in `features.mjs`'s
`UNCOVERED` with a reason each. Built because §4.17 shipped SSAO and SDFGI broken through a fully
green suite. **64/64 on real GPU** since 2026-10-14: WebGPU and native Vulkan agree closely across
the whole Forward+ surface.

Four bugs found on its first run: VoxelGI's `R8_UINT`/`R8_SINT`/`R8G8_UINT`/`R8G8_SINT` missing from
`texture_get_usages_supported_by_format()` although `_promote_storage_format()` always handled them
(`87d32a26c2` (same omission class as the `R16_UINT` pair fixed earlier for SDFGI); two *fixture*
bugs where the subject was built at runtime inside the measurement window (`VoxelGI.bake()`, and
`generate_lods()` which returns nothing on web) §2.15), now committed as baked assets; and the
uniform-set/pipeline-layout mismatch whose fix also explained proximity fade being ~10× too weak
(0.320 → 3.234 against Vulkan's 3.265: one root cause, two symptoms).

#### The residual (old §2.1): closed 2026-10-14, **64/64**

The last 2 errors per run were a **cache keyed on a pointer it does not own.**
`WGUniformSet::rebind_cache` maps a *target* shader's `WGPUBindGroupLayout` → a bind group rebuilt
against that layout, so one uniform set can be bound under any variant's pipeline. Those keys belong
to shaders the uniform set neither owns nor came from: RenderingDevice makes a uniform set depend
only on the shader it was **created** from (`rendering_device.cpp:5281`), while the scene's set 0 and
set 1 live for the whole frame and get adapted to dozens of variants. `shader_free()` releases the
dying shader's layouts; emdawnwebgpu's handles are heap objects, so the next
`wgpuDeviceCreateBindGroupLayout()` can land on the freed address, and from then on the cache hit on
the *recycled* pointer and bound a group built for the dead layout. Pointer equality said it matched;
Dawn compared contents and rejected the command buffer, naming the dead shader's variant
(`bgl:…:2:set0` under `plyt:…:18`). Fix: `_purge_rebind_caches_for_shader()`, called from
`shader_free()` before the layouts go, walks a new `live_uniform_sets` registry and erases (and
releases) every entry keyed on them.

That explains every property that made it undiagnosable: it needs shader churn, so it only appeared
partway through a long matrix run and never in a single-feature repro; it drifted between features
because which variant dies when is incidental; and the driver's own bookkeeping was *self-consistent*
at the failing draw, so no amount of checking the bind path could see it.

Found by elimination, with two instruments built along the way and kept:

- **`_reconcile_bind_groups()`**, called from every draw and dispatch. WebGPU validates every group
  in the pipeline layout, including ones the shader never reads, where Vulkan only cares about the
  sets a pipeline accesses, and RenderingDevice's rebinding is Vulkan-shaped, re-emitting binds only
  for sets the new pipeline declares a non-zero format for. This compares each slot against
  `WGShader::pipeline_group_layouts` (the exact array given to `wgpuDeviceCreatePipelineLayout`) and
  re-adapts a mismatching slot from the uniform set it came from, warning (budget 8) when it cannot.
  One pointer compare per group on the hot path. It has **never fired** (including across two full
  matrix passes with no reload) which is what proved the bind path was not the problem and sent the
  search to the cache. Kept as a canary and because that validation-scope difference is structural.
- **`WGCommandBuffer::BoundGroupState::{layout, source_set}`**: each slot now records the layout its
  group was built for and the set it came from, which is what makes the above decidable.

Two latent bugs fixed in passing: `command_next_render_subpass()` began a fresh encoder without
calling `invalidate_bind_groups()`, so the redundancy cache could skip a bind the new pass needed;
and neither it nor `command_begin_render_pass()` cleared `last_bound_state`, which the mid-pass
restart replays. `reset_bound_group_state()` now runs wherever a fresh encoder makes the slots
genuinely empty (render pass begin, next subpass, compute pass begin).

Verification, all on the real GPU (RTX 4080 SUPER, Chrome): matrix **64/64 PASS**; two full
back-to-back matrix passes with no page reload (256 configuration changes, the maximum shader churn
available) **0 errors, 0 reconcile warnings**; scene smoketest 21/21 on Chrome *and* Firefox;
resource lifecycle 6/6; screenshot comparison 8/8 (0.000% cross-browser); shader corpus 14/14;
driver unit 370/370; preprocessing 238/238; and a `dev_mode=yes` (`warnings=extra werror=yes`) web
build clean, since none of the above would catch a CI-fatal warning (§3).

### 4.20 Phase 18 (WebRTC web/native parity (October 2026)) CLOSED

Ten findings, nine resolved. Coverage: nine fixtures identical to native across three export variants
and two browsers (54 clean diffs), `MultiplayerAPI`/`@rpc`, a congestion tier under real bandwidth
pressure (netem in an unprivileged namespace, no root), and a validated two-machine run. Both tiers
run from `local_ci.sh`; the parity tier also gates GitHub CI. There was no feature to add:
`modules/webrtc/` is platform-agnostic and the web side is a JS library binding.

| finding | resolution |
|---|---|
| F1 | `get_max_packet_size()` 1200 (web) vs 16384 (native): fixed; `put_packet()` now reports send failures |
| F2 | Buffered packets destroyed on remote close (web only): fixed, `close()` keeps the queue |
| F3 | Silent drop vs unbounded queue on backpressure: fixed (buffer grows); a single burst had lost 435 of 500 packets |
| F4, F5, F7 | `is_negotiated` default; unset reliability values (-1 vs 0); pre-open `get_id()` (65535 vs 0): all fixed; all three trace to trap 13 in §3 |
| F6 | Upstream `webrtc-native` aborts the editor on first project scan (exit 134): **upstream's**; worked around in both tiers' `export.sh` |
| F8 | A `maxPacketLifetime` typo meant both unreliable transfer modes were **fully reliable on every platform**; found by code review, not by the harness |
| F9 | Web's data-channel send queue caps at ~16 MiB; native's does not: confirmed, benign, documented, no code change |
| F10 | After F8, web's unreliable modes delivered 13-25% where native delivered ~95%, with `put_packet()` returning `OK` every time. **Fixed**: default `unreliable_lifetime` 1 ms → 50 ms (`DEFAULT_UNRELIABLE_LIFETIME_MS`, hardcoded in two independent places before) |

F10 is worth understanding before touching this area: a 1 ms lifetime causes **no loss by itself**
(0% loss link: 100% on both platforms) because it governs *retransmission*, not first transmission.
It is therefore invisible on a loopback or clean LAN (including this project's own two-machine LAN
control) and hits players on wifi or mobile. `life50` is the control and agrees across platforms, so
the divergence was the lifetime *value*, not the mechanism. The fork now differs from stock Godot by
this one default (§2.7).

### 4.21 Toolchain upgrade, and the performance pre-history (May-September 2026)

**The emsdk upgrade (September 2026)**: Emscripten 4.0.11 → **6.0.9**, vendored Tint/Dawn resynced
`db49a549` → `b975919d` (10 patches, one of them a real upstream Tint bug found during the resync:
`atomics.cc`'s `TypeForAccess()` Matrix/Vector handling). Multi-draw-indirect adopted as a native
fast path; several magic-ordinal/JS-string feature-detection workarounds replaced with the named
enums the new headers provide. Verification was a full regression sweep plus the user's real project
over a 330 s real-GPU capture with the whole effect matrix stacked, and native Vulkan regression-free.
Two caveats recorded honestly at the time: the planned pre-upgrade baseline capture was never taken
(Phase 6 was diffed against written state instead), and the rollout phase's "open a PR" step was
never done, since this repo commits locally only. Four deferred feature-adoption items are §2.21.

**IPC and per-draw overhead (May 2026)**: the arc that made WebGPU competitive at all, and whose
conclusions should not be re-derived:

- The dominant cost was **not** Mojo IPC per call. Dawn's wire client already batches commands into a
  shared-memory ring buffer and flushes at sync points (`queue.submit()`, `encoder.finish()`); the
  real per-call cost is the **WASM→JS trampoline**, ~0.3 µs on an M3 Ultra, ~2.6 ms over ~8,700
  render-pass calls per frame: 11% of frame time on desktop and 20-45% on mobile.
- Landed: `firstInstance` dedup, instance batching, shadow-pass merging. Combined effect:
  per-frame WASM→JS crossings down **99.96%**, frame time from 3.25× native to near parity (the
  stress scene settled at ~1.44× before the last round of work).
- A full command-stream recorder (record commands into flat WASM memory, replay in one crossing) was
  designed in depth and **never implemented**: the per-call optimisations above closed enough of the
  gap first. The design is in git history (§5) if the remaining ~8,700 crossings ever matter again.

**Upload and creation stalls (May 2026)**, all fixed:

- **`buffer_unmap()` copied the entire 32 MB staging buffer to the GPU on every call**, even for 64
  written bytes: ~10 ms per texture upload, which is what made `Window.new()` 9-10 ms,
  `OptionButton.new()` 10-22 ms and `ImageTexture.create_from_image()` ~10 ms on web against <0.1 ms
  native. Dirty-range tracking fixed the whole class.
- **Batched `Texture2DArray` uploads** via opt-in API traits (all non-WebGPU drivers keep the existing
  transfer-worker path bit-identically): on a real project with ~1 GB of atlases, web
  `load_body_ms` 10,697 → 3,711 ms (−65%), `create_from_images` 2,877 → 240 ms (−92%), and ~300 MB
  less peak VRAM per tier.

**Abandoned approaches, recorded so they are not retried blind**: ASYNCIFY for synchronous buffer
readback (unacceptable cost; the experiment survives on branch `asyncify-experiment`), and a Tint Web
Worker for off-main-thread SPIR-V→WGSL translation (worked, never merged, then made obsolete by
build-time precompilation and Phase 14's `override` constants, which removed runtime conversion
entirely; branch `async_shader_pipeline`).

**Benchmarks (May 2026, M3 Ultra, macOS, Chrome 136)**: `webgpu_tests/benchmark/` has 7 scenes with
GDScript profilers printing `BENCHMARK_RESULT|…`. The Three.js comparison's fairness assessment is
worth keeping if those numbers are ever republished: Godot auto-batches same-texture `Sprite2D`
nodes while Three.js has no equivalent for individual sprites, so scene A is **not** a fair
comparison; the explicit-batching (`MultiMeshInstance2D` vs `InstancedMesh`), unique-material PBR and
instancing scenes are. All recorded numbers predate Forward+ and the current driver: §2.17.

### 4.22 build-linux.sh build-time trim (October 2026)

What a full `./build-linux.sh` run costs is 11 SCons invocations that share nothing by design (one
OBJSUFFIX per variant, ~3,000 objects each, ~33,000 compiles cold); nothing below changes that number:
only building fewer variants, or several at once in separate trees, would. What was trimmed:

- **The WGSL bake is no longer forced every run.** The script used to `rm wgsl_precompiled.gen.h`
  before the web loop because SCons could not see tint_convert_cli or vendored Tint as inputs.
  `drivers/webgpu/SCsub` now depends the table on a fingerprint `Value` (size+mtime of every
  `thirdparty/tint`, `spirv-tools`, `spirv-headers` and `tint_cli` source, pruning `.build/` and
  `__pycache__`; the hash of `bin/tint_convert_cli`; `glslangValidator --version`). Verified: a
  no-op web build is 9 s and does not bake; touching a vendored Tint file re-bakes (11 s including the
  host-tool rebuild) and settles on the next run. The guarantee now holds for a plain `scons` too.
  `--force-shader-rebake` keeps the old behaviour.
- **The bake itself is parallel**: `wgsl_precompile.py` fans glslangValidator out over a thread pool and
  splits `tint_convert_cli --batch` (strictly serial internally, one fork per module) into one chunk
  per core. 33 s → 3.2 s for 274 modules, output byte-identical. `WGSL_PRECOMPILE_JOBS` caps it.
- **Prerequisites are checked before being redone**: dpkg for the apt list, `scons --version`, and the
  activated `emcc --version` against the pinned 6.0.9, so `emsdk install` no longer re-extracts (and
  un-patches) the toolchain on every run.
- **Only the editor binary the run built is copied** to `builds/` and `editors/`; the old
  `bin/godot.linuxbsd.editor*` glob also shipped a 1.1 GB dev_build editor and a double-precision one.
- **mold/lld** for the native links, auto-detected. Measured honestly: with the default
  `debug_symbols=no` the editor links in ~6 s with ld.bfd and ~2 s with mold, so this is small here;
  it matters for a dev_build editor. (Earlier 4–8 min "link" times were contended recompiles.)
- **`--ccache` is opt-in**, via a symlink masquerade dir (not `c_compiler_launcher`, which would break
  `WhereIs("emcc")`-based toolchain detection; `emcc` itself is not shadowed for the same reason, so
  only em++ and native compiles are cached). SCons records the resolved compiler path as an implicit
  dependency of every object, so the first run with it (and the first run without it afterwards)
  recompiles every variant once (~4 min per variant on 24 cores). Worth it for branch switches and
  reverts, not for forward-only builds.
- `--skip-native-templates`, `--web-targets`/`--web-threads`/`--web-dlink` for iteration (default is
  still the full 8-variant matrix, with a warning when narrowed), and a per-step timing table.

Where the code lives: `build-linux.sh` (flags, `setup_ccache()`/`use_ccache_path()`, `NATIVE_LINKER_ARGS`,
`apt_packages_missing()`, the `scons --version`/`emcc --version` fast paths, `step()`/`print_timings`; `ccache` and
`mold` were added to `APT_PACKAGES`, so a run with install enabled now apt-installs both), `drivers/webgpu/SCsub`
(`_pipeline_fingerprint()`), `drivers/webgpu/wgsl_precompile.py` (`job_count()`, `_convert_spirv_chunk()`, the
two-phase main loop). No SConstruct, `detect.py` or engine change; a default run's outputs are identical to before,
except that `builds/` and `editors/` no longer receive the stray editor binaries.

Numbers behind the design (24 cores, 61 GB, Emscripten 6.0.9, SCons 4.10.1), as a baseline for the next
"is this slow?":

| What | Measured |
|---|---|
| Editor full compile (default `debug_symbols=no`, `-j24`) | 4 min 10 s wall, ~72 min CPU |
| Editor pure relink | ~6 s ld.bfd, ~2–3 s mold |
| Web variant, no-op `scons` read | 9–12 s |
| Web variant, one-file rebuild + link | 30–50 s non-dlink; ~3 min dlink (side-module link) |
| WGSL bake (274 stage-variants, 81 files, 189 unique, 56 validate-only) | 33 s serial → 3.2 s parallel |
| Fingerprint cost per `scons` read | ~31 ms |
| ccache coverage of a web variant | em++ objects only; ~520 C objects of ~2,950 stay uncached (`emcc` is not shadowed) |

Considered and not done: a parallel web matrix (needs per-variant `.sconsign` and a per-variant `.web_zip` staging
dir: an engine/SCsub change, declined), trimming the default matrix to four variants (declined; every export-preset
combination must have a template), `c_compiler_launcher` (changes the signed command string and, for `emcc`, the
toolchain detection), `fast_unsafe`/`implicit_cache` (correctness). Verification was stubbed dry-runs of the script
(scons/cp/zip/rm replaced, `--help`, filter validation, timing table, matrix order) plus real single-variant scons
checks of the fingerprint and the bake; the full `./build-linux.sh` has not been run end to end since the change.

Trap learned on the way (§3 trap 24): **two SCons runs in one tree poison each other** through
`modules/modules_enabled.gen.h`, whose content differs by `debug_features`. A release-variant probe
run alongside a template_debug build compiled `register_module_types.gen.*.o` against the wrong
header while sconsign recorded the right one; the release link then failed on
`initialize_objectdb_profiler_module` and the object looked up to date forever. Same mechanism as
Task 9.5 Round 15. Check `pgrep -ax scons` before building; if it happens, delete the objects of
every source that includes `modules_enabled.gen.h` compiled in the overlap window. The cleanup on 2026-10-16/17
removed 95 such objects (plus the five `register_module_types` ones) across 7 variants: 28 `linuxbsd.editor`,
3 `linuxbsd.editor.dev`, 6 `web.template_debug.nothreads`, 16 `web.template_debug.wasm32`,
10 `web.template_release.nothreads.dlink`, 16 `web.template_release.nothreads`, 16 `web.template_release.wasm32`.
The editor and the release/nothreads web variant were rebuilt and link cleanly; the other variants recompile their
handful on their next build. The editor objects were also rebuilt once with the plain `/usr/bin/g++` path after the
ccache experiments, so the tree matches the script's default (no `--ccache`).

### 4.23 Export-time bake: batched and parallel, a WGSL cache, a separate shader pack, cache prunes (October 2026)

Asked as "can the shader bake on export be cached reliably, to speed up re-exports and remote deploys during
development". The assessment found that the existing cache could not, and that caching was not even the main
lever; all of it was then built on 2026-10-17. Uncommitted at the time of writing.

**What an export cost before** (the user's `cameraSim` project, 24 cores): 27–31 s baked against 3.8 s unbaked, and
24 s of that was `tint_convert_cli`: 1,447 calls, 17 ms mean, run one at a time behind the fork-safety mutex in
`wgsl_bake_subprocess.cpp` (§3 trap 26). The baker's own cache under `.godot/exported/<hash>/shader_baker/` was
written every export and read only to append containers from earlier exports that this one did not enumerate
(shipping stale ones: the user's `builds/index.pck` carried 8 such, 2.3 MB), never to skip a bake; and its paths fold
in `GODOT_VERSION_HASH`, so every editor commit started a fresh directory: 42 of them, 2.3 GB, in that project.

**What changed:**

- **Batched, parallel bake.** `ShaderBakerExportPlugin` gained a second phase: with the platform's consent
  (`ShaderBakerExportPluginPlatform::uses_stage_batching()`) it keeps each variant's SPIR-V after glslang, hands
  every stage to a `ShaderBakerStageBatch`, then builds the containers on the pool. The WebGPU batch
  (`webgpu::WgslBakeBatch`, `drivers/webgpu/wgsl_bake_subprocess.{h,cpp}`) dedupes stages by SHA-256, screens
  the unconvertible ones, writes one temp directory, and runs ~4 chunks per core of `tint_convert_cli --batch`
  concurrently through `posix_spawn()` (no engine code runs in the child, so no lock). Results go to a
  process-wide table that `bake_wgsl_via_subprocess()` reads first; the old per-stage path remains as the
  fallback for a stage no batch covered, and as the Windows path inside a chunk (`OS::execute()` is fork-free
  there). Other baker platforms (Vulkan/Metal/D3D12) are unchanged. Progress bars: "Converting shaders",
  "Packing shaders"; cancel works. Cold export **7.8 s** (924 unique stages, 1.8 s of Tint across 96 batches);
  capped at 4 jobs still 8.6 s.
- **Content-addressed WGSL cache.** Entries at `<OS cache>/godot/webgpu_wgsl_bake/v1-<sha256 of
  tint_convert_cli>/<xx>/<sha256 of SPIR-V>.wgsl`, written temp-plus-rename, successes only (a cached failure
  would turn a one-off crash into a permanently unbaked shader), pruned after 30 days. The WGSL is a pure function
  of those two inputs, which is why this survives engine commits where the engine's own cache cannot; rebuilding
  Tint invalidates it through the tool hash. Warm export **4.2 s** (every stage from cache). `WEBGPU_BAKE_CACHE=0`
  disables, `WEBGPU_BAKE_CACHE_DIR` relocates, `WEBGPU_BAKE_JOBS` caps the batch concurrency.
- **Separate shader pack.** Web preset `shader_baker/separate_pack` (default on; off when the pck is encrypted,
  since the side pack is written plain). The baker hands its files to the platform
  (`ShaderBakerExportPluginPlatform::uses_separate_pack()`, `take_separate_pack_files()`) instead of
  `add_file()`; `EditorExportPlatformWeb::_save_shader_pack()` writes them sorted with `PCKPacker` to
  `<name>.shaders.pck`, lists it in `fileSizes`, the PWA cache and the shell config (`shaderPack`); `engine.js`
  preloads it beside the main pack; `ProjectSettings::_setup` mounts `<main pack>.shaders.pck` after the main pack
  (also for a native `<exe>.pck`). `index.pck` 14.9 MB, `index.shaders.pck` 35.6 MB with the same md5 across every
  export of the same shaders. The exporter warns when the template's `index.js` lacks `shaderPack`.
- **Prunes.** `EditorExportPlatform::_prune_stale_export_caches()` removes `.godot/exported/<hash>` siblings not
  touched for 7 days at the start of an export. `ShaderRD::_initialize_cache()` removes every group directory under
  its own shader name that is not in `group_sha256`: in the editor (`.godot/shader_cache`, 1,107 → 80 group dirs on
  the project copy) and in exported games (`user://shader_cache`, which on web is IndexedDB and used to grow across
  deploys). Strict by design: alternating two engine builds over one user directory recompiles on each switch.

**Verified:** all 163 containers of a pre-change export are byte-identical by content hash in the new output; four
exports (cold, warm, warm, warm with prunes) produce the same `index.shaders.pck`; the rebuilt nothreads template
loaded in system Chrome fetches `index.wasm`, `index.pck` and `index.shaders.pck` and reports
`baked 747 / translated 0` on Forward+. The unconvertible-stage screen and the `WEBGPU_BAKE_DEBUG_DUMP` hooks
behave as before; the batch summary is one verbose line
(`WebGPU shader baker: N stages -> U unique to convert (...); C converted, R rejected by Tint, ...`).

**Not done:** `file_cache`'s re-shipping of containers from earlier exports within one hash directory (upstream
behaviour) is unchanged; §2.27's variant pruning is still the open size question; the seven other web templates
need a `build-linux.sh` run before their presets export with this editor; no TASKS §2 entry was closed because none
existed for export time.

Code: `drivers/webgpu/wgsl_bake_subprocess.{h,cpp}`, `editor/export/shader_baker/shader_baker_export_plugin.{h,cpp}`,
`editor/shader/shader_baker/shader_baker_export_plugin_platform_webgpu.{h,cpp}`, `platform/web/export/export_plugin.{h,cpp}`,
`platform/web/js/engine/{engine,config}.js`, `core/config/project_settings.cpp`, `editor/export/editor_export_platform.{h,cpp}`,
`servers/rendering/renderer_rd/shader_rd.cpp`.

---

### 4.24 Loading screen: per-stage text and visibility from the export preset, flex layout (October 2026)

Asked as "I want the loading screen text to be editable from the export screen, each stage with a text field
prefilled with the current value and tickboxes for the spinner and the text, and the chrome spaced evenly under
the logo like a flexbox". Built 2026-10-17.

**Export side** (`platform/web/export/export_plugin.cpp`): `web_loading_screen_stages[]` lists the 16 stages a
player can see (`initializing_webgpu`, `downloading`, `starting_engine`, the 12 engine startup phases
(`initializing_engine` … `rendering_first_frame`) and `compiling_shaders`) each with its old hard-coded string as
the default. `get_export_options()` emits `loading_screen/<stage>/text`, `/show_text` and `/show_spinner` per stage
(the inspector renders the nested path as a "Loading Screen" section with a subsection per stage), and `_fix_html()`
serialises them as the new `$GODOT_LOADING_SCREEN` placeholder, a JSON object keyed by stage. Documented in
`platform/web/doc_classes/EditorExportPlatformWeb.xml`.

**Shell side** (`misc/dist/html/full-size.html`): `showStage(key, suffix)` replaces the scattered
`setStatusLabel()`/`setBusyLabel()` calls and sets text and spinner explicitly on every transition; the download
percentage and the shader-compile count are the only suffixes. The `STARTUP_PHASES` table's third column is now a
stage key. A download progress callback that lands after `godot-before-callmain` (the preloader's final report)
no longer pulls the text back to the download stage. Layout: `#status` is a flex column (`gap: 1rem`, centred) holding splash, spinner, label, bar, notice
in that DOM order. The chrome used to be absolutely positioned at `bottom: 10%` and the DOM order had the bar
first. A hidden label/spinner keeps its box (`visibility`), so the bar never jumps between stages; one that no
stage ever shows gets `.unused` (`display: none`) so the column closes up. The full-size splash is `width: 100%;
height: auto` plus flex shrink, not `height: 100%`: with `height: 100%` the image box filled the viewport and
the letterboxed picture left the chrome floating far below the logo. What remains under the logo with the default
splash is that image's own margins (`main/splash.png` is 800×600 with the logo in the middle).

**Verified** against a stub `Engine` (scratch copy of the shell with the placeholders substituted) in Chrome:
stage order, custom text, hidden text reserving its line, unused spinner removed, no console errors; and
end-to-end on the user's project through `html/custom_html_shell`. A custom shell written before this change keeps
working as long as it does not reference `$GODOT_LOADING_SCREEN`; the stock template needs a rebuild (the shell
is packed into the template zip by `platform/web/emscripten_helpers.py`).

### 4.25 Per-variant generated sources (October 2026)

Asked for as "concurrency safety" after the pros/cons in §3 trap 24 were weighed. Built 2026-10-17.

Six generated files had one shared path each while their **content depends on the build options**, so two builds in
one tree overwrote each other's copy:

| File | Varies by |
|------|-----------|
| `modules/modules_enabled.gen.h` | the enabled module list |
| `modules/register_module_types.gen.cpp` | the detected module list |
| `modules/modules_tests.gen.h` | the enabled modules' test headers |
| `platform/register_platform_apis.gen.cpp` | the registered platform APIs |
| `core/disabled_classes.gen.h` | `disable_classes` |
| `scene/theme/default_theme_icons.gen.h` | `target` (editor/template_debug add the remote-debug icons) |

Each variant now writes its own copy under `gen/<variant>/` (`env["GEN_DIR"]`, named by the same suffix the objects
use), and that directory is **prepended to `CPPPATH`** so the existing `#include "modules/modules_enabled.gen.h"`
spelling resolves per build: none of the 55 files that include these had to change. `methods.gen_path()` builds the
path; the six `SCsub` call sites pass it instead of a bare filename.

**Measured** on `web.template_release.wasm32.nothreads`: building the linuxbsd editor in between invalidated **30**
objects before the change and **0** after. Both variants' trees coexist under `gen/` and differ by 9 modules
(`betsy`, `camera`, `cvtt`, `lightmapper_rd`, `objectdb_profiler`, `openxr`, `raycast`, `webxr`, `xatlas_unwrap`) and
3 theme icons (101 vs 98).

**The gotcha this exposed**, and the reason it is not a pure build-system change: a generated source may no longer
spell its own includes relative to the directory it used to live in. Three did (`register_module_types.gen.cpp`'s
`#include "register_module_types.h"`, and `register_platform_apis.gen.cpp`'s `#include "register_platform_apis.h"`
plus its per-platform `#include "{p}/api/api.h"`) and all three now use the project-root spelling the rest of the
engine already uses. Nothing enforces that rule, so a future generator can reintroduce it; it fails at compile time,
not silently.

**One-time cost:** adding a `CPPPATH` entry changes every compile command, so every variant recompiles once (§3 trap
25 is the same mechanism). Worth folding into the same sitting as any ccache decision, to pay it once.

### 4.26 ccache on by default, with a free opt-out (October 2026)

Follow-on from §3 trap 25, which had just cost a day's worth of confusion: a near-total rebuild that reads as tree
corruption is almost always the ccache flag being toggled, because SCons signs every object with the resolved
compiler path and `--ccache` swapped `em++` for a masquerade symlink.

`build-linux.sh` now defaults `USE_CCACHE=yes` and takes `--no-ccache` instead of `--ccache` (the old flag still
works). The part that matters: **`--no-ccache` does not remove the masquerade directory from `PATH`.** It exports
`CCACHE_DISABLE=1`, so ccache hands straight off to the real compiler while the path SCons signed the objects with
stays identical. Opting out, and back in, therefore costs nothing, which is what made the flag a trap before.
`ccache -C` is the way to actually discard the cache.

**Verified end to end through the script**: a `--no-ccache` run recompiled the editor in full (3046 objects: the
one-time cost of the masquerade entering `PATH`), and the very next run *with* ccache on recompiled **0**. That pair
is the property that matters: the flag no longer decides what gets recompiled. On
`web.template_release.wasm32.nothreads`, dry runs with `CCACHE_DISABLE=1`, without it, and with the masquerade
removed from `PATH` all report 0 stale.

One loose end, recorded rather than guessed at: the first web build after the masquerade appeared recompiled 2221
objects, but a later dry run with the masquerade *removed* reports 0 stale, so for web objects the masquerade is
evidently not what the signature turns on (`platform/web/detect.py` makes every source depend on
`get_compiler_version()`, a parsed version dict, and `env["CXX"]` stays the bare name `em++`). The 2221 was not
attributed. It is one-time either way, and it coincides with the recompile §4.25 forces.

Only the first run after this landed pays the one-time recompile of all 11 variants, and it coincides with the one
§4.25 forces anyway, so a single `./build-linux.sh` settles both.

### 4.27 Shader-bake reporting, and a stale installed editor (October 2026)

Reported as 28 export-time warnings: "leaving one shader stage unbaked (tint_convert_cli: Tint crashed (likely
TINT_UNIMPLEMENTED))". On the user's `sewer-shift` project. The three browser-console items in the same report are
§4.28.

**The 28 were already fixed; the editor running them was stale.** Re-exporting that project with a current editor
gives **0 rejected by Tint, 0 tool failures**: 2317 stages, 558 duplicates, 913 from the WGSL cache, and 846 caught
up front by `_wgsl_unsupported_reason()` and reported at `print_verbose`, not WARN. The pre-check was extended in
`d862f8f0ed`, so an editor older than that still forked Tint and let it abort. The reason the installed editor was
older is its own bug: `build-linux.sh` installed it with `cp`, which fails with `ETXTBSY` against a binary that is
currently executing, and a headless editor left running from another session is enough. `set -euo pipefail` then
aborted the run *before any template was built*, and the previously installed editor stayed in place. It now
installs via a temp file plus `rename()`, which swaps the directory entry atomically and leaves a running process
on its own inode.

What the 846 actually are, now that the messages name them:

| Reason | Stages | Shaders |
|--------|--------|---------|
| `gl_ViewIndex` (multiview), which WGSL has no equivalent for | 836 | `SceneForwardClusteredShaderRD` vertex + fragment, 418 each |
| 16-bit integers | 6 | FSR2 / volumetric fog compute |
| image atomics (`OpImageTexelPointer`) | 4 | FSR2 compute |

All three are genuine WGSL limitations on variants the WebGPU renderer never requests, which is the case
`_wgsl_unsupported_reason()` exists for.

**Both messages now name the shader.** `bake_wgsl_via_subprocess()` takes an optional context string, filled at the
call site from the container's `shader_name` and `RDC::SHADER_STAGE_NAMES[stage]`, and all six per-stage reporting
sites use it. "one shader stage" 28 times was unactionable; `[SceneForwardClusteredShaderRD (Fragment stage)]` is not.

### 4.28 Console hygiene on web: a warning channel, a verbose readback note, pointer lock (October 2026)

Three items from one console paste of the user's `sewer-shift` export. The shader-bake half of that
same report is §4.27. The theme is that **a web export's console had no way to say "this is fine"** --
everything the engine printed arrived as `console.error` -- so three harmless messages read as three
failures, and the one real question (is anything actually broken?) could not be answered by looking.

**Web now has a real warning channel.** `OS::print_error()` hands warnings and errors alike to the
logger, `StdLogger` writes both to stderr, Emscripten routes stderr through `Module.printErr`, and
every shell logs that with `console.error()`. A `WARN_PRINT` was therefore indistinguishable from a
crash. `WebLogger` (`platform/web/os_web.cpp`, installed in place of the plain `StdLogger` in
`OS_Web::initialize()`) overrides `log_error()` and routes `ERR_WARNING` -- and only that -- through a
new binding `godot_js_os_print_warning()`, which calls the page's `onPrintWarning` config callback or
`console.warn()`. It emits the same two lines `Logger::log_error()` would have, script backtraces
included, as one console entry. `ERROR`, `SCRIPT ERROR` and `SHADER ERROR` are untouched, so nothing
that is a genuine fault got quieter.

Details worth keeping:

- The binding is deliberately **not** `__proxy: 'sync'`. A warning can be raised on the separate
  render thread (§2.5) while the main thread is blocked inside `callMain()`, which is exactly the
  shape that deadlocks; `console.warn` is available on a worker, so there is nothing to proxy for.
- `onPrintWarning` is plumbed the way this fork's other callbacks are: `config.js` (jsdoc + `parse` +
  `getGodotConfig`) → `GodotConfig.on_print_warning` in `library_godot_os.js`. `iframe.js` sets it
  with the same force-quit guard its `onPrintError` has. A page that sets nothing gets `console.warn`.
- Verified in the linked template, not just in source: `_godot_js_os_print_warning` survives DCE and
  carries the `GodotConfig.on_print_warning ... else console.warn(text)` body.

**The readback message is `print_verbose`, not `WARN_PRINT_ONCE`.** Handing back the zero-filled
shadow is the documented contract of an asynchronous readback (§2.13), not a fault, and it fires on
the first read of any buffer. Combined with the above it was the worst case: a routine event, printed
as a warning, rendered as an error, with a wasm backtrace attached. To see it now, add `--verbose` to
`GODOT_CONFIG['args']` in the exported HTML.

**Pointer lock no longer logs an unhandled rejection.** The same console carried `WrongDocumentError:
Failed to execute 'requestPointerLock'`. Mouse capture itself works, confirmed by the user, so this
was only an unhandled promise rejection: `GodotDisplayCursor.lockPointer()` called
`canvas.requestPointerLock()` and ignored the promise Chrome 113+ returns. A rejection there is
routine -- no user gesture, a request inside the browser's own unlock cooldown, or a canvas momentarily
out of the document -- so it is now swallowed with the same `if (promise) { promise.catch(...) }` idiom
`requestFullscreen` in that file already used, and `releasePointer()` is wrapped to match. Nothing
about capture behaviour changes. If capture ever *does* fail to engage, `WrongDocumentError` is the
thread to pull: it means the canvas was not in the lock's document at that instant.

**The `ws://127.0.0.1:6007` failure is Chrome's, and cannot be demoted.** It is the browser's own
network-stack log for a failed WebSocket handshake, emitted from `new WebSocket()` inside
`_godot_js_websocket_create`; it is not an exception, never passes through an engine print path, and no
JS can suppress or re-level it. It also only appears in a run whose debugger host is unreachable:
one-click deploy bakes `--remote-debug ws://<host>:<port>` into the exported HTML's `args`
(`export_plugin.cpp:183`), so a `tmp_js_export` tab reloaded after the editor's debug session ended
retries it forever. A plain export carries no debug host at all -- verified by grepping one for the
port, where the only hit is a GL enum. Untick *Deploy with Remote Debug*, or stop reloading a stale
one-click tab, and the line is gone.

### 4.29 Forward+ parity sweep: analysed against native Vulkan, not against the notes (October 2026)

Asked for "a final sweep … 100% feature complete and parity with native Forward+", done by reading the driver,
the shaders and the spec and then measuring every feature against native Vulkan, not by trusting §1's "no
known-broken shipped feature", which turned out to be wrong (§3 trap 28). Everything here is uncommitted on
`webgpu-4.8` at the time of writing; what is left is §2.31.

**The parity tier.** `run_forward_plus.mjs --parity` renders every arm natively first (`--fp-matrix`, the same
`fp_scene.gd` on Vulkan) and fails an arm whose WebGPU frame differs from native by more than
`PARITY_TOLERANCE` (0.05 mean per channel, with per-feature `parityTol` for SDFGI's atomics and FSR2's fp16). Both
sides run at a fixed 60 fps with a 240-frame settle and a frozen capture frame; see trap 28 for why each of those
was needed. Arms that only make sense as parity checks (`sdfgi_camera_move`) are `parityOnly`. New arms:
`omni_shadow_cube`, `sdfgi_camera_move`, `depth_texture`, `mipmap_bias`, `texture_array`, `shader_builtins`,
`point_coord` (71 arms). `local_ci.sh` runs it as a stage; `--console` echoes the page's console for triage.

**What was wrong, and the fix (WebGPU vs Vulkan mean diff, before → after):**

| feature | cause | fix |
|---|---|---|
| SDFGI while the camera moves (25.1 → 0.025), static (1.77 → 0.028) | `command_clear_color_texture` cleared only slice 0 of a 3D texture; buffer→texture and clear uploads went through `wgpuQueueWriteTexture`, which runs before the encoder's earlier copies | clear every z-slice; uploads recorded as encoder copies (`clear_zero_buffer`, `flush_from_shadow`); 3D z offsets in texture↔texture and texture→buffer copies |
| volumetric fog (2.05 → 0.001) | shadow atlases are depth textures in a float slot (trap 29), read as 0 | renamed to `*_depth_atlas`, own nearest `depth_sampler` (binding 22), `texture_linear_depth()` gather helper |
| omni cube shadows (missing → 0.015) | `API_TRAIT_FORCE_OMNI_DUAL_PARABOLOID` forced every omni light to dual-paraboloid | trait 0; `cube_to_dp`'s source renamed to `source_depth_cube` so the reclassifier sees it |
| `DEPTH_TEXTURE`, refraction, proximity fade (→ 0.002) | `copy_depth_to_rect` sampled the depth buffer in a float slot | `COPY_MODE_SIMPLY_COPY_DEPTH_FORMAT` (`SOURCE_IS_DEPTH_FORMAT` in `copy.glsl`) |
| contact shadows (→ 0.003) | relied on a border colour of 0 | `read_depth()` emulates the border |
| soft / transmittance shadow reads | the fork had replaced 7 linear depth reads with NEAREST | `textureLod_linear_depth()` (gather + bilinear weights): soft shadows now exact |
| mipmap bias (TAA/FSR's -0.5, FSR's scale bias) | WebGPU samplers have no LOD bias; silently dropped | `apply_sampler_lod_bias` pass + `SamplerLodBias` UBO (set 1, binding 40) from `MaterialStorage`; 0.003 |
| texture arrays (VoxelGI > 1 probe, lightmaps > 1, SDFGI's read-only `src_occlusion`, particle colliders) | `flatten_binding_arrays` collapsed every array to element 0 | `expand_binding_arrays` pass, layout in `spirv_binding_layout.h`, per-stage budget (trap 30) |
| `isnan`/`isinf`, `textureQueryLod`, `POINT_COORD`, `early_fragment_tests` in user shaders | Tint ICE: the wasm instance aborts | `lower_wgsl_unsupported_ops` pass |
| FSR2 | `OpImageTexelPointer` on the reconstructed depth (Tint ICE, so the pass was skipped), wave ops in SPD | `NO_IMAGE_ATOMICS` storage-buffer form, `SPD_NO_WAVE_OPERATIONS` (`thirdparty/amd-fsr2/patches/0004-…`); 0.55 residual, §2.31 |
| a material reading `POINT_COORD` without writing `POINT_SIZE` (drew nothing; upstream bug, D3D12 too) | `POINT_COORD` sets `uses_point_size`, so where point size is emulated the mesh is drawn as six vertices per point, but the quad expansion was behind `POINT_SIZE_USED` alone: six coincident vertices, degenerate triangles. Natively it drew 1-px points with `POINT_COORD` pinned to 0.5 | both scene `_inc.glsl` files define `POINT_SIZE_USED` when `POINT_COORD_USED` is set; new `point_coord` arm. Found by the parity run itself: no error anywhere, only an empty frame |
| constant-alpha blending (`BLEND_FACTOR_CONSTANT_ALPHA`) | WebGPU has one RGBA blend constant and no constant-alpha factor; the alpha factors read the colour's alpha | emulated: the pipeline remembers it, `_apply_blend_constants()` broadcasts alpha into the constant |
| depth clamp (cluster light volumes crossing near/far) | ignored | `depth-clip-control` requested, `primitive.unclippedDepth` |
| `sample_mask`, `limit_get()` gaps (index, framebuffer/viewport dims, per-stage, stride, UBO alignment), texture/attachment limits left at defaults | — | filled from the device; `engine.js` raises 1D/2D/3D dimension, array layers and `maxColorAttachmentBytesPerSample` to the adapter's |

Also recalibrated: `glow_map` (10.4 → 0.7) and `proximity_fade` (1.09 → 0.19), whose floors had been set on the leaky fixture (trap 28). Native and web agree on both to 0.003. Also: a spurious "This export ships a baked shader cache…" warning on native `--path` runs of an unexported
project (the editor's own `.godot/shader_cache` from another build looked like a shipped cache) is now limited to
export templates.

**Tests added:** preprocessing tests 24-27 (`wgsl_unsupported_ops.frag`, `binding_arrays*.{frag,comp}`, each output
validated with `spirv-val`); `driver_unit_tests/test_binding_layout.mjs` (binding-layout invariants against the header,
every engine texture array fits, binding 40 agrees across both scene shaders and `MaterialStorage`); the six matrix
arms and the parity tier above; `self_test_forward_plus.mjs` covers the parity judge.

### 4.30 Web audio: Sample playback brought to parity with AudioServer, and a parity tier (October 2026)

Asked for a tip-to-tail review of web audio against native. The Stream path (AudioWorklet / ScriptProcessor feeding
`AudioServer`'s own mix) is the native mixer and was fine apart from the items marked *stream* below; the Sample path
(the web default) re-implements the mixer on a Web Audio graph and had drifted in many places (§3 trap 32).

| area | was | now |
|---|---|---|
| surround | `GodotChannel` indexes one off (C read the LFE gain, SR read past the vector); output always stereo | volume vector index *i* → output channel *i*; the context uses the device's channels in the layouts where Godot's order is Web Audio's (2, 5.1, 7.1), like the native drivers |
| loops | ping-pong and backward played as forward loops | unrolled into the buffer exactly like `AudioStreamPlaybackWAV` (mirror at `loop_end`, backward from the start position); IMA ADPCM loops forward, as natively. Rendered from a non-looping copy of the WAV |
| volume | `AudioParam.value` jumps (zipper clicks on every 3D move) | ramps over one 512-frame mix block; a new bus starts at full volume; a dropped bus, stop and pause fade over one block; resume fades in |
| buses | single solo, mute honoured while soloing; sends to earlier buses kept; new buses from `set_bus_count` unconnected; `move_bus` always inserted at `to - 1`; `add_bus` ignored -1 | `AudioServer::_mix_step()`'s rules: solo chains (several soloed buses, mute ignored), invalid sends → Master, `move_bus`/`add_bus` indexing identical |
| `set_bus_layout()` | synced sample buses inside the rebuild loop: `get_bus_index()` read **freed** `Bus` pointers, and sends to later buses resolved to -1 | synced once after the loop (`servers/audio/audio_server.cpp`) |
| 3D | attenuation high shelf ignored for samples | new `AudioDriver::set_sample_playback_highshelf_params()`; a `BiquadFilterNode` matching `AudioFilterSW` at and above the cutoff (Web Audio's shelf slope is fixed at S = 1, Godot's Q = 1: up to ~1 dB apart in the transition) |
| positions | a worklet per playback posting one message per 128-frame quantum; pitch clamped to 4 in it | computed from the context clock and the playback rate (no worklet; `audio.position.worklet.js` and its export/PWA plumbing removed) |
| polyphonic | sample streams ignored `pitch_scale`; `is_stream_playing()` stayed true forever after a sample stream ended on its own (upstream) | both fixed in `audio_stream_polyphonic.cpp` |
| memory | the whole decoded sample copied into a new `AudioBuffer` on **every play**; registered samples never freed | playbacks share the stream's buffer; streams whose `AudioStream` was freed are unregistered on the next registration (and every 64 starts) |
| marshalling | every call turned 64-bit ObjectIDs into strings both ways; volumes/pitch crossed into JS every frame (JS-side skip) | integer handles; unchanged volumes, pitch and high-shelf params are skipped in C++; registration/activity answered from C++ maps. 3D platformer audio glue **0.029 → 0.002 ms/frame** (`tests/web_audio_profiling.mjs`) |
| *stream* | output truncated to 16 bits (`>> 16`); a mono microphone fed to Godot as if stereo (double speed); the nothreads capture ring buffer dropped data on wrap (`subarray(high, to_write)`) | full-precision conversion; the worklet up-mixes its input to two channels; wrap fixed |

Shared-code edits (all no-ops on native): `AudioDriver::set_sample_playback_highshelf_params()`, the
`set_bus_layout()` sync, the polyphonic fixes, and dropping the duplicate sample pitch update in the 2D/3D players
(`set_playback_pitch_scale()` already routes samples).

**Tests.** `webgpu_tests/web_audio/run_tests.mjs` (no build, ~10 s): 40 checks rendering the real driver in an
`OfflineAudioContext` against ports of `AudioStreamPlaybackWAV::mix()`, `AudioFilterSW` and the bus rules. The loop
modes are compared sample for sample. `run_e2e.mjs` (after `./export.sh`): the same GDScript natively and in both web
exports (finish times, positions through loops/seeks/pitch/pause, bus edits, 3D, polyphonic) 18/18 on nothreads
(served without COOP/COEP) and threads. Scene smoketest 21/21 on the new nothreads template.

**Not reproducible on the Sample path:** bus effects, and streaming (a sample is decoded whole on its first
`play()`). Those need `playback_type = Stream`, which is the native mixer; in a thread-enabled export it mixes on its
own thread. Defaults are unchanged; the options are §2.32, and both gaps are now warned about (below).

**Follow-up the same day (smoketest coverage, warnings).** The fixture became a self-checking suite (`main.gd` prints
`[AUDIO-CHECK] PASS`/`FAIL`) with Ogg/MP3 samples, seek and pitch changes mid-play, polyphony, a 2D player, and Stream
playback through a capture effect, a bus meter, a generator and a randomizer; it is the smoketest's `audio_parity`
scene (Chrome and Firefox; new `click_to_start` and `timeout_ms` scene options) and `local_ci.sh` runs both audio tiers.
Writing it found:

| found | fix |
|---|---|
| a stream's loop settings and data were captured when it was first registered as a sample: turning `loop` off later still looped forever on web (`finished` never fired) | the WAV/Ogg/MP3 setters emit `changed` (they mostly did not); the web driver listens and renders the stream again on its next start |
| every non-sampleable stream (generator, microphone, script streams) warned "cannot be sampled" on each `play()` on web, though only `Default` was asked for | warns only when Sample is requested explicitly |
| **upstream**: `AudioServer::finish()` never freed the playback list, so a sound playing or fading out at quit leaked its playback and stream ("ObjectDB instances were leaked at exit") | `finish()` frees the list and the bus-details graveyards once the drivers stopped |
| bus effects and long samples silently did nothing / hitched | warnings at export and at runtime (§2.32) |

### 4.31 Editor: one drag-and-drop behaviour for every list (October 2026)

Asked for: dropping several files from the FileSystem dock onto list-like UIs (e.g. AudioStreamRandomizer's streams)
did nothing, while `Array` properties took them: make every array/dictionary-like UI behave the same, as flexibly as
possible. An inventory of the editor (every `ADD_ARRAY` user and every custom list panel) found multi-file drops only in
`EditorPropertyArray` (resource and node arrays only), SpriteFrames, ResourcePreloader and the TileSet source lists.

**One resolver**, `editor/inspector/editor_collection_drop.{h,cpp}`: dragged files/folders, a resource or nodes become
values for a slot of a given type. Resources (class and script class checked, *any* of a hint's classes; the old array
code required all of them), nodes, relative NodePaths, or paths (a `uid://` for `@export_file`, `res://` otherwise,
absolute for the global hints, folders for the dir hints, extension filters honoured); untyped slots take resources and
NodePaths. Then:

| UI | before | now |
|---|---|---|
| `EditorPropertyArray` | resource/node arrays only; untyped arrays and `Array[String]`/`PackedStringArray` (file paths) refused; drop only on the header and Add button | every array type the resolver covers; the expanded list takes drops too |
| `EditorPropertyDictionary` | no drops | entries per item: as values keyed by name (deduplicated) or next int, or as keys with default values when the values hold plain data |
| `EditorInspectorArray` (property arrays: the audio streams, MultiplayerSpawner scenes, ItemList/OptionButton/TabBar items, ...) | only its own reorder drags | appends an element per item into the element property that takes it, sets `name`/`text`; header, list and Add button; one undo step (count-property arrays append; move-function arrays insert last-first at the end so the recorded undos stay valid). An empty array's element properties come from a probe instance of the class |
| Project Settings > Autoload | accepted any drag, then added nothing | scripts and scenes become autoloads; reordering only takes its own drags |
| Project Settings > Localization | reorder only | translations, remaps, remap options and POT sources take files through the same add functions as their file dialogs |
| Audio bus effects | reorder only | `AudioEffect` files/resources append |
| Animation Library dialog | none | library files add libraries, animation files dropped on a library add to it |

**Test**: `tests/editor_drop/run.sh`. Real drags (`Control.force_drag()` + pushed mouse events) in a windowed editor
under Xvfb: 32/32 (headless cannot work: its editor viewport is 2x2). Not covered: the Animation Library dialog.

### 4.32 AccessKit prerequisite no longer re-downloaded (October 2026)

`misc/scripts/install_accesskit.py` (called by `build-linux.sh`, `build-macos.sh`, `build-windows.ps1` and the CI
workflows) deleted and re-downloaded the AccessKit archive on every run. The `version` file it writes as the last step
of an install now marks a complete one: when it names the pinned version (`ac_version`, 0.23.1) the script exits
without a download, another version is replaced, and `--force` reinstalls. Bumping `ac_version` is all an upgrade takes.

### 4.33 Braced GDScript (`.gdb`) 1.0 (October 2026)

GDScript written with `{ }` blocks in `.gdb` files, with `//`/`/* */`/`///`/`/** */` comments, `else if`,
`c ? a : b` and arrow lambdas, loaded by the same `GDScriptLanguage` (so `.gd` and `.gdb` mix freely), plus one
engine formatter and editor support. Built on 2026-10-18 on branch `gdb/m0` in a worktree, merged into
`webgpu-4.8` with the tag `gdb-1.0`. Every phase of the plan is done; nothing has been tried by hand in Rider or
the Godot editor yet, which is what is left. The plan, `webgpu_notes/Braced GDScript (.gdb) — Implementation
Plan.md`, is gitignored and only on disk; `docs/braced_gdscript/` is the maintained description.

| area | what landed | evidence |
|---|---|---|
| Engine | tokenizer brace mode (D2/D3), Tier A and B syntax, `.gdbc` binary-token export (D8/D9), analyzer/LSP/class cache for `.gdb`, `gdscript_braces=no` | 9 `.gd`/`.gdb` twin tests share their `.out`; every upstream test converted to `.gdb` prints what it printed, in text and binary-token mode |
| Formatter | presets `godot`/`js`, `.editorconfig`, line wrapping, trailing commas, alignment (off by default), `--check --diff`, `--range`, `--stdin`, `--gdscript-format-server` (~0.3 ms per request) | idempotent over 703 scripts in both presets and at 40 columns with every rule on; 300,000 fuzzed inputs clean |
| Converter | `.gd` ⇄ `.gdb`, CLI and the FileSystem dock (paths in other files updated) | round trip of every upstream test prints what it printed |
| Godot editor | per-path comments and Auto Indent, `}` unindents, Reformat Code (selection or file, Ctrl+Alt+L), reformat on save, New Script and templates | unit tests of the hooks |
| Rider plugin 1.0.0 (`../godot-gdb-rider`) | `.gdb` as a dialect of Rider's GdScript language (completion, navigation, rename, inspections offline), generated code braced, inspections, intentions, postfix, docs, breadcrumbs | 43 tests; PSI identical to the `.gd` twin's for 459 of 500 corpus files, the rest explained; Plugin Verifier compatible |
| VS Code 1.0.0 (`../godot-gdb-vscode`), tree-sitter (`../godot-gdb-tree-sitter`) | formatter through the server, Format Selection; a grammar with highlight/fold queries | grammar parses all 515 `.gdb` files |
| Tests and CI | `tests/braced_gdscript/run.sh`, fuzzing, a `.gdb` project in the web scene smoketest (passes in Chrome and Firefox as `.gdbc`), CI quick tier and a `gdscript_braces=no` build | |

Web templates built before this merge cannot load `.gdb` scripts: rebuild them (and the editor) from this tree.
`build-linux.sh` passes `gdscript_braces` to every build of a run (`--no-gdscript-braces` for a standard editor and
templates), so a braced editor never exports `.gdb` scripts for templates that cannot load them, and ends by building
the Rider plugin and the VS Code `.vsix` into `builds/<version>/editor_plugins/` (`--skip-editor-plugins`, or `--plugins-only` for just
those; a failure there only warns). The syntax version (`--gdscript-braces-version`, 1) is mirrored by the Rider lexer and the
tree-sitter grammar; `docs/braced_gdscript/internals.md` says when to bump it. The ES6 `.gdj` alternative was
assessed and rejected (`webgpu_notes/ES6 language (.gdj) — Assessment.md`; its conclusion is also in
`docs/braced_gdscript/faq.md`).

### 4.34 Editor: per-project default folders for new files (October 2026)

Asked for: extend the per-project default script folder (`editor/script/default_script_folder`, added 2026-09-28) to
materials, shaders, scenes, settings and resources, and give the create dialogs a check box (off by default) that makes
the chosen folder the new default. Models and audio were dropped from the request: they are imported, not created.

**One helper**, `editor/file_system/editor_default_folders.{h,cpp}`: the `editor/default_folders/{scripts, materials,
shaders, scenes, settings, resources}` project settings, the category of a resource type (Script, Shader/ShaderInclude,
Material, PackedScene, the configuration types Environment/CameraAttributes/Compositor/Theme/AudioBusLayout/Shortcut/
InputEvent/PhysicsMaterial, then every other Resource; a script-class resource falls under its native base), and the
"Make this the default folder for ..." check box, whose tooltip names the current default. Ticking it writes the setting,
saves `project.godot` and shows a toast. The old script setting is moved to `editor/default_folders/scripts` when a
project is opened (in memory; it reaches disk with the next settings save).

| Dialog | proposes the default folder | check box |
|---|---|---|
| Create Script (`ScriptCreateDialog`) | as before, unless opened from a FileSystem dock folder | under Path, hidden for built-in scripts |
| Create Shader (`ShaderCreateDialog`, new `use_default_folder` argument; its `config` binding now names all six arguments) | unless opened from a FileSystem dock folder | under Path, hidden for built-in shaders |
| Create New Scene (`SceneCreateDialog`, FileSystem dock only) | no: it creates in the dock's folder | yes |
| Save Scene As (`EditorNode`'s shared `file` dialog) | for a scene saved the first time | yes, as a `FileDialog` option |
| Save Resource As (`EditorNode::save_resource_as()`: inspector, resource picker, script/shader/theme editors, FileSystem "New Resource") | for a resource that is not a file yet, unless a folder was given | yes, by the resource's category |

`EditorNode`'s `file` dialog serves every scene/resource open and save, so each popup sets or clears the option
(`_set_file_default_folder_option()`), which also resets it to unticked.

**Test**: `tests/default_folders/run.sh`. An editor plugin drives the real dialogs (menu items, OK button, check
boxes) in a windowed editor under Xvfb and checks the proposed paths, the settings and `project.godot`: 30/30.

### 4.35 CI: editors that start, and manual editor builds (October 2026)

Asked for: why the macOS editor does not run on an M2 MacBook Pro, and workflows to build each platform's editor on
demand. Cause and fix: §3 trap 41 (permissions lost in `upload-artifact`; Linux had the same problem). The release
draft and README now also say how to get past Gatekeeper the first time (ad-hoc signed, not notarized: System
Settings → Privacy & Security → *Open Anyway*, or `xattr -dr com.apple.quarantine`).

Manual builds: `editor_linux.yml`, `editor_macos.yml`, `editor_windows.yml` (Actions → Run workflow, optional extra
SCons flags) and `editor_all.yml` (all three in parallel). Each is the release editor job of its platform's
`*_builds.yml` cut down to the editor (same flags, no tests or Visual Studio project files) and uploads the same zip a
release ships. They are separate files rather than an input on the release workflows because a matrix of `include`
entries cannot be filtered by `exclude`, and an `if:` on every step of three workflows would be worse. Keep their
flags in step with the release jobs. Only the Linux half of `package-editor` was run locally (a zip of non-executable
files comes out `-rwxrwxr-x` and the unpacked editor starts); the macOS and Windows halves first run on GitHub.

### 4.36 Tint → SPIRV-Cross: the converter swap (October 2026) *(was §2.35; work tasks 00–19)*

**What changed.** SPIRV-Cross's WGSL backend ([Ludicon/spirv-cross-wgsl](https://github.com/Ludicon/spirv-cross-wgsl),
vendored as `thirdparty/spirv-cross-wgsl`, its own namespace beside Metal's `thirdparty/spirv-cross`) now does every
SPIR-V → WGSL conversion after the unchanged `run_pipeline()` passes: the runtime (`spirv_to_wgsl.cpp` →
`spirv_cross_wrapper.cpp`), `wgsl_precompile.py`, the export-time bake and every test tier. Tint is deleted
(`thirdparty/tint`, 830 files; `tint_wrapper.*`, `tint_ir_transforms.*`; the temporary `webgpu_wgsl_backend` SCons
option), ~204k lines in all. The host tool is `bin/wgsl_convert_cli`, built by `drivers/webgpu/wgsl_cli/build.sh` (C++17
now, ~210 objects instead of ~570); `WGSL_DEBUG_DUMP_PREPROCESSED`, `WGSL_CONVERT_CLI` and `--skip-wgsl-cli` replace the
`TINT_*` names and `--skip-tint-cli` (the old env var and flag still work for one release). The tag `pre-SPIR-V-Cross`
marks the tree before; the user's decision and the evaluation it was made on are §2.35. It ran 2026-10-25 as one lead
and parallel workers on a work board (`webgpu_notes/work/`, retired afterwards; its `results/` are in git history).

**The bar** (user, 2026-10-25): Forward+ at parity with native Vulkan, no test tier worse than at `pre-SPIR-V-Cross`,
cameraSim by eye, and Firefox desktop and Chrome for Android working *and as fast as with Tint or faster*. Every part
held:

| check | Tint | SPIRV-Cross |
|---|---|---|
| Forward+ `--parity`, Chrome desktop (4080 SUPER) | 71/71 baked | **71/71** unbaked (every stage converted at runtime) and baked; fsr2 0.142, fog 0.001 |
| Firefox desktop (Linux, wgpu/Vulkan): parity, smoketest, naga | 69/71, 23/23 | **69/71, 23/23**. The same two SDFGI arms, 0.277, Firefox-only (§2.40); naga 276/276 engine variants, 2564/2566 project stages on both |
| cameraSim (Ava MetaHuman), 5 views vs native Vulkan | MAD 0.00–0.03 | **MAD 0.00–0.03**: run-to-run noise; user: "Matches"; `baked 1570 / translated 0` |
| desktop Chrome GPU, heavy Forward+, median ms/frame | 1.47 | **1.43**; perf_guard scenes equal, benchmark_postfx +0.014 ms (+2%) |
| Firefox desktop GPU, heavy, ms/frame | 3.88 | **3.82**; postfx +10% fps; shadows/pbr ~1.8% fewer fps at ~1000 fps, CPU-side, GPU equal |
| Razr 60 (Mali-G615, Chrome 155) GPU ms/frame: fp / heavy / postfx / platformer / stress | 16.9 / 73.8 / 23.3 / 29.6 / 28.8 | **16.8 / 71.3 / 23.2 / 28.7 / 28.1** with patch 0019; fp_check Look set (34 frames) identical to Tint's |
| fp_check `index.shaders.pck` raw / gzip -9 | 29.6 / 4.43 MB | 34.8 / **3.70 MB** (−17% compressed) |
| release nothreads wasm | — | −1.6% raw, −2.0% gzip (SPIRV-Tools stays) |
| converter CLI, clean build (-j12) | 63 s | **44 s** (368 → 7 converter objects; both compile SPIRV-Tools' 199) |
| web template: converter + driver objects cold + precompile, no link | 41.9 s, 380 TUs | **10.7 s, 20 TUs**: ~31 s per variant, ~4 min over `build-linux.sh`'s 8 (small with a warm ccache: 121 vs 102 s relink) |

Firefox for Android was ruled out of scope by the user. Every engine variant converts per module several times faster
(§2.35's table; the bake was never converter-bound, §3 trap 26).

**What it took, by task** (each merged as `Merge work/<n>`, `git log --first-parent pre-SPIR-V-Cross..`):
- *00* foundation: vendored backend, `spirv_cross_wrapper`, the CLI building either converter, `smoke.sh`.
- *01, 15, 06, 12*: the four SPIRV-Cross patches (`thirdparty/README.md`): **0001** barrier/load/barrier on a workgroup
  variable → `workgroupUniformLoad` (FSR2's luminance pyramid failed barrier uniformity); **0015** uniform compute builtins
  reach the inner entry point as parameters, not `var<private>` (screen-space contact shadows failed it the same way);
  **0006** 16-bit norm storage formats (CanvasSdf's r16snorm); **0019** never emit WGSL `for` (§3 trap 58).
- *02* the driver's WGSL reads moved into `wgsl_text_scan.{h,cpp}` (~1,500 lines of `strstr` replaced); found SSR's
  `source_depth` that SPIRV-Cross's output shape would have sent to the blank fallback (§3 trap 64).
- *03* the in-engine converter on SPIRV-Cross: `-fwasm-exceptions` on its translation units and the link only, the
  rest of the engine stays `-fno-exceptions`; a throw is a failed conversion. All 8 web variants link.
- *04, 14* specialisation constants: `spec_constants_overridable()` unchanged on evidence (93 of 276 variants keep 216
  overrides, none frozen); `wgsl_convert_cli --spec-info`/`--raw`, `run_spec_ops.sh`; `freeze_spec_constant_ops()` now
  evaluates CompositeExtract/Insert, VectorShuffle and vector ops on constant composites and SRem/SMod (it folded them
  to 0, with Tint too), and warns with `OpConstantNull` where it cannot.
- *05* real projects: fp_check, sewer-shift, cameraSim and the smoketest projects, 2,566 unique stages, all converted
  with Tint-identical interfaces, output 1.09–1.14× Tint's size (`spirv_cross_eval/project_export.sh`, `project_eval.py`).
- *06* every offline tier on the converter of choice (backend-neutral assertions); the fuzzers, broken before the swap,
  fixed and ported.
- *07, 16* Forward+ parity; the baked "fog race" was the capture landing on two jitter phases (§3 trap 56).
- *08, 11, 12* GPU timing on desktop Chrome, Firefox and the Razr 60 (rotated launch order, ≥3 launches, medians;
  `perf_guard/frame_time.mjs`, `phone_bench.mjs`, `firefox_prefs.mjs`, `WEBGPU_AUDIT=<file.jsonl>`). A `var<private>`
  candidate for SPIRV-Cross's module-scope `const` arrays (SSIL, §2.30) measured no different and was not applied.
- *13* `run_pipeline()` validates its input (SPIRV-Tools, Vulkan 1.2, ~2.3 ms a module) and rejects malformed SPIR-V
  instead of asserting; every optimiser pass runs `check_ir_preconditions()` first; `rewrite_copy_logical` capped (a
  valid 1e8-element copy took 6.2 GB / 51 s); fuzzers instrument the passes (~5,000 edges, all 27 passes, 10 min each
  clean). The lead made full validation opt-out for the engine's runtime (`e99b18555e`): its input is glslang's, and on
  the web it would be pure load time (§3 trap 65).
- *17* FSR2's softness on WebGPU was a dropped view swizzle (amd-fsr2 patch 0005, §3 trap 55); `drivers/webgpu/SCsub`
  now also fingerprints the FSR 1/2 shader sources; `run_forward_plus.mjs` refuses a stale export (§3 trap 57).
- *18* cameraSim by eye (above). *19* is §4.37, done on the same board.
- *09* Tint removed, the CLI renamed, CI keys/artifacts renamed (`wgsl-cli`, `wgsl-convert-cli`; not yet run on GitHub,
  §2.38). Verified with the editor and all 8 web variants built `dev_mode=yes`, smoke 276/276 against the stored
  references, shader_corpus 14/14, preprocessing 291/0/1, driver unit 379/0, spec_constant_overrides 5/0 offline,
  determinism, fuzzers, `local_ci.sh --dev-mode --no-safari` 28/1/5 (the one failure, web audio e2e nothreads in a
  headless page, fails identically on a 2026-10-23 Tint-era export).

**Interface references.** With no Tint to compare against, `webgpu_tests/spirv_cross_eval/interface_reference.json`
(bindings, kinds and override ids of the 276 engine variants, as Tint emitted them at `7f2bf18eb2`) and
`webgpu_tests/wgsl_text_scan/scan_reference.txt` (the driver's text-scan facts for the same variants, both modes) are
what the smoke check and the text-scan tier compare with; SPIRV-Cross matched 276/276 and 552/552. After a deliberate
interface change, regenerate (`compare_interface.py --write`, `WRITE_REFERENCE=1 run_tests.sh`) and say why in the
commit.

**Renamed after the merge** (the user's choice): `lower_tint_unsupported_ops()` → `lower_wgsl_unsupported_ops()` and
the fixture `tint_crash_inputs.frag` → `wgsl_unsupported_ops.frag`. Pass rationales keep their Tint history in past tense. Browser
Tint (Chrome/Dawn compiling our WGSL) is unrelated and untouched. `spirv-headers`' broad `unified1` extraction stays
for SPIRV-Tools; whether `spirv.hpp11` can return to the vulkan-sdk pin was not tried.

### 4.37 Web export: a screen that stays on, its orientation, fullscreen on the first tap (October 2026) *(was §2.36; work task 19)*

Asked for (user, 2026-10-25): signal performance, keep the screen awake, lock the export panel's orientation. Merged
`6d8a3e6dc0`.
- *Screen awake:* `DisplayServerWeb::screen_set_keep_on()` takes a Screen Wake Lock and re-requests it on every
  `visibilitychange` to visible (the browser drops it when the page is hidden); the constructor applies
  `display/window/energy_saving/keep_screen_on` as X11/Wayland/Windows do; released at exit. `FEATURE_KEEP_SCREEN_ON`
  is true where `navigator.wakeLock` exists (not in insecure contexts).
- *Orientation:* `screen_set_orientation()` / `screen_get_orientation()` map to `screen.orientation.lock()`, requested
  at once and on every fullscreen entry, since Chrome for Android allows it only in fullscreen. `FEATURE_ORIENTATION`
  needs `lock()` **and** `(any-pointer: coarse)`: desktop browsers have `lock()` and always reject it. Export option
  `html/orientation` (default Project Setting): any other value is written into the exported `project.binary` as
  `display/window/handheld/orientation` (`get_custom_project_settings()`, as iOS does). No `GODOT_CONFIG` key, so
  custom shells get it too. The PWA manifest follows the same value; `progressive_web_app/orientation` is hidden and
  honoured only for old presets. The manifest's `display` clamp read past its array; fixed.
- *Fullscreen on the first tap* (user decision): `html/fullscreen_on_first_tap`, default on (Engine config
  `fullscreenOnFirstTap`, default off for hand-written shells). Where the **primary** pointer is coarse, the canvas
  enters fullscreen on the first tap's `touchend` (§3 trap 63), retried until it succeeds and never again once the
  page has been fullscreen; entering it fires the orientation lock. Desktops, touchscreen laptops included, are
  unaffected.
- *Performance:* every adapter request already asked for `powerPreference: 'high-performance'` except the worker
  capability probe in `engine.js`, which now does. The web has no stronger signal (`powerPreference` is a hint; the
  Compute Pressure API only observes).
- Refusals (no API, hidden page, lock outside fullscreen, desktop) print only with `--verbose`, never as warnings.

**Behavior change:** a project that never set `display/window/handheld/orientation` has the default, Landscape, so on
a phone the export now locks landscape when it enters fullscreen and an installed PWA's manifest says
`landscape-primary` instead of `any`: what native Android does with the same project. Set Sensor for free rotation.
**Known edge:** a feature-tag override (`display/window/handheld/orientation.web_android`) still beats
`html/orientation` at run time, because the export writes the base key only.

**Verified:** Razr 60, Chrome 155: first tap → fullscreen and `landscape-primary` / `portrait-primary` as exported,
with the option off a tap stays windowed; screen awake 60 s untouched against a 30 s system timeout, dozing 30 s after
the tab closed. Desktop Chrome and Firefox: no errors, features reported unsupported where expected. Lead: editor +
release template built, smoke OK, driver unit 379/0, fixture export clean with `fullscreenOnFirstTap: true`.

### 4.38 Occlusion culling on the web: the raycast module (Embree) in web templates (October 2026) *(was §2.45; work task 22)*

Merged `b13c7bee24` (work/22: `10fe02ea56`), default decided in `508f4ed3b2`. The text below is §2.45 as it stood when
it closed; only its last line (what is still open) was updated.

**Decision (user, 2026-10-26):** on by default in every web template (`module_raycast_enabled` defaults to yes in
`platform/web/detect.py`; `build-linux.sh --no-web-raycast` leaves it out), with a Web export option
`rendering/occlusion_culling` (default on). Off overrides `rendering/occlusion_culling/use_occlusion_culling` to false
for that export, so it saves the per-frame cost; it cannot shrink the download, since presets share one template. A
script that sets `Viewport.use_occlusion_culling` itself still enables culling (the fixture and occlusion_bench both do,
so neither can test the option). Checked with a minimal project that relies on the project setting: option on, 0 of 20
occluded boxes drawn; off, 20 of 20. The measurements below are from before the decision.

Web templates leave out the raycast module, as stock Godot does (`platform/web/detect.py`, upstream GH-70621: memory
and binary size), so the web had no occlusion culler and the Forward+ matrix's `occlusion_culling` arm was KNOWN
(29 -> 29 objects); `features.mjs` now marks it `needsRaycast`, KNOWN only against a template without the module. It is a build option, not a port problem: `module_raycast_enabled=yes` (or
`build-linux.sh --web-raycast`) builds Embree under Emscripten 6.0.9 with no Embree patch (its SCsub already passes
`-msimd128` and the SSE defines on web, and patch 0003 already reads the thread count from the browser).

**One engine fix was needed, and it is an upstream bug**: `RaycastOcclusionCull::Scenario::update()` commits the
Embree scene on a `Thread`, and in a `threads=no` build `Thread::start()` is an empty stub, so the scene was never
committed nor swapped in and nothing was ever culled. Fixed by committing synchronously without `THREADS_ENABLED`
(`modules/raycast/raycast_occlusion_cull.cpp`; §3 trap 69). Embree itself gets `threads=1` on the web
(`get_processor_count()` is capped at 2), so it never spawns pthreads of its own.

Measured (RTX 4080 SUPER, Chrome, release templates built at one commit, only the module differing):

| | nothreads | threads |
|---|---|---|
| .wasm raw / gzip / brotli | +1.00 / +0.23 / +0.17 MiB (40.99 -> 41.99 raw) | +1.03 / +0.24 / +0.17 MiB |
| heap at startup and with 576 occluders active | no change (138 / 166 MB, heavy scene 286 / 412 MB) | no change |
| load to first `_ready` (5 loads each) | 5186 vs 5186 ms | — |
| matrix arm | 29 -> 8, parity 0.002, as native; 82/82 `--parity` and `--parity --baked` | (fixture exports nothreads) |
| scene smoketest | 23/23 Chrome, 23/23 Firefox | — |

`webgpu_tests/occlusion_bench/` (24x24-block city, 20k props with their own materials, uncapped, main-thread ms per
frame in a nothreads export = the whole engine frame):

| view | culling off | on (default 900 rays) | on, `rays=4096` |
|---|---|---|---|
| street (mostly occluded): ms / objects / fps | 7.85 / 6229 / 107 | 5.00 / 3334 / 147 | 3.03 / 1381 / 147 (off run: 8.87) |
| top (nothing to cull): ms | 19.0 | 21.1 (+2.1) | 21.7 (+1.7) |

The occlusion buffer is `rays per thread x WorkerThreadPool threads`, clamped to at least one ray per 32x32 px: a
nothreads export gets 900 rays (40x22 at 1280x720) where a 24-thread desktop gets 12 288, so it culls less than native
(street 6229 -> 3334 here, native 2329 -> 257 in the light scene) but costs less. A threaded export renders on its own
thread (§2.5); there the render thread's measured CPU time went 7.44 -> 2.36 ms on the street and 9.94 -> 10.54 ms on
top. The cost when nothing is occluded is the per-instance HZ test, ~0.1 us per object in frustum. GPU time was not the
limit in any case on this card (street 0.81 -> 0.35 ms).

Open: upstreaming the nothreads fix (stock Godot has the same bug; §3 trap 69).

### 4.39 Forward+ matrix to 82 arms (October 2026) *(work task 21)*

Merged `4f39eb0e58` (work/21: `fa048a8f22`). Eleven arms were added to `webgpu_tests/forward_plus/` (71 → 82), and
`UNCOVERED` shrank to what WebGPU cannot have: `multiview_xr`, `vrs`, `msaa_2x_8x`. New arms, native Vulkan delta
(every one within 0.004 of native under `--parity` on Chrome and Firefox alike; `lightmap_gi` off-frame 0.018):

| arm | native delta | what it renders |
|---|---:|---|
| `skeletal_animation` | 1.995 | the skin deforms (mesh now under its `Skeleton3D`) |
| `particle_trails` | 7.247 | own `GPUParticles3D`, `RibbonTrailMesh`, billboard Y to velocity |
| `lightmap_gi` | 12.62 | `lightmap_room.tscn`, baked by `bake_lightmap.sh` (the editor's Bake Lightmaps pressed by a throwaway plugin under Xvfb) |
| `fog_volume` / `fog_volume_shader` | 5.17 / 5.67 | `FogVolume`, with and without a fog shader |
| `stencil_outline` / `stencil_xray` | 0.957 / 3.70 | the stencil material modes |
| `bent_normal` | 0.675 | bent normal map |
| `smaa` | 0.243 | SMAA |
| `compositor_effect` | 20.95 | `fp_compositor_effect.gd`, GLSL compute on the colour buffer, compiled at run time |
| `occlusion_culling` | render info | an `ArrayOccluder3D` wall with 20 boxes behind it; native 29 → 8 objects, frame identical |

Harness additions: render-info counts per frame (`[FP] INFO` on the web, `<id>_<o>.info` natively) and the arm keys
`maxDelta` and `infoDrop`, so an arm can be judged on what was drawn rather than on pixels; `knownFail` (a documented
failure reports KNOWN, and one that starts passing reports XPASS and fails the run); `needsRaycast` (KNOWN only against
a template whose wasm lacks Embree, a normal arm otherwise, §4.38); `--feature a,b` runs a subset. Because the new
materials and shaders are built in GDScript at run time and can never be baked, the baked run's translated-stage
ceiling went 80 → 130 (measured 117); §2.39 has why that is looser, not fixed.

Results: 81/82 on the lead's full run 2026-10-26, unbaked and baked, with `occlusion_culling` KNOWN (web templates had
no culler); **82/82** unbaked and baked once the raycast module was in the templates (§4.38). The same day the parity
fixture's stale native shader cache was found to move native SDFGI by 7 points; `run_forward_plus.mjs` now deletes
`fp_check/.godot/shader_cache` before rendering the native reference (`8acda4dfa9`, §3 trap 68).

### 4.40 README rewritten, and the GitHub wiki (October 2026)

`README.md` was rewritten (`6b82ff35aa`, then `bb3745b71f`, `33955ddabf`, `508f4ed3b2`): what the fork does and how,
browser support, a native / WebGL / WebGPU compatibility table, rendering features, performance, web audio, engine
additions, Box3D, braced GDScript, building, testing, and links into the wiki. Its performance table sits between the
`<!-- perf-table:begin -->` / `<!-- perf-table:end -->` markers and is generated by
`webgpu_tests/benchmark/readme_perf_table.py --write` from a `run_ramp.sh` result: never hand-edit it, re-run the
benchmark and regenerate.

The wiki, https://github.com/Shane-Gadsby/godotwebgpu/wiki, is the user documentation: **Braced GDScript** (7 pages:
overview, language, formatting and conversion, editors, mixing and exporting, FAQ, internals), **Box3D Physics** (6:
overview, project settings, feature support, differences from Jolt, web and threading, internals) and **Engine
Additions** (12: overview, editor default folders, drag and drop onto lists, script editor input, web export options,
shader baking, threaded rendering on the web, web platform, web audio, MetaHuman importer, building, notable fixes),
plus `Home`, `_Sidebar` and `_Footer`. Its local clone is `/mnt/109313D2109313D2/godot-editors/godotwebgpu.wiki`, a
separate git repository (branch `master`), committed and pushed on its own: the user allows pushing the wiki; this
repository is pushed only when the user says so. A user-visible change in those three areas updates the wiki page too.
`docs/braced_gdscript/` stays the developer reference; facts the wiki's writer found missing there were added to it.

### 4.41 MetaHuman strand NaN and the bokeh DOF black hexagon (October 2026) *(work task 26)*

User report (2026-10-26): a black hexagon over Ava's face in camera-sim at exactly 4.80 m / 1.63–1.64 m, native Vulkan
on the 4080 too, with the user's own findings (the `eyelashes_strands` mesh, the DOF's `NaN × 0`, the clamp that hides
it, and an unproven value). Merged `0f0dfd50fe`.

- **Source, proven:** Ava's eyelash groom has a width of exactly 0 at every strand tip (1574 vertices; brows and scalp
  hair have none), so `v_coverage` is 0 there and interpolates to -1.07e-9 beside them; `pow(-1.07e-9, 0.5)` is NaN on
  NVIDIA and lavapipe. Proven by read-back, not a probe (§3 trap 70): a read-only `CompositorEffect` before DOF found one
  pixel, (621, 338), NaN in all four channels, so `ALPHA` was NaN, which rules out the anisotropic lighting; an additive
  same-vertex material found the -1.07e-9 fragment there, one of 92 overlapping lash fragments.
- **Fixes:** `HAIR_STRANDS` clamps `v_coverage` before `pow()`; the importer's opaque and hashed variants replace a
  shared `HAIR_STRANDS_ALPHA_LINE` and print an error if it stops matching; `HAIR_SHELL`'s binormal normalise has a
  floor. The bokeh DOF's `dof_finite()` (`bokeh_dof_inc.glsl`) counts a non-finite colour as black, tested on the
  exponent bits with a select: once per pixel in Forward+'s compute `GEN_BLUR_SIZE`, per tap in Mobile's raster passes;
  about 4 ALU ops each, finite frames bit-identical. A deliberate divergence from upstream (an upstream sync may
  conflict in `bokeh_dof*.glsl`).
- **Numbers:** the user's 42-position sweep (4.70–4.90 m × 1.55–1.75 m), native: 3 failures before, 0 after; with the
  DOF fix alone the NaN is still at the same 3 positions but no black reaches the face. WebGPU (Chrome, real adapter,
  Forward+): 0 before and after (the NaN does not occur there).
- **Tests:** `webgpu_tests/dof_nan/run.sh` (Forward+ compute and Mobile raster, every bokeh mode: 18/24 failed before,
  24/24 after; lead rerun 0 failures), Forward+ matrix arm `dof_nan` (84 arms with §4.42's; WebGPU FAIL 1.068 → PASS 0.001, parity
  0.003), `webgpu_tests/metahuman/nan_check.gd` in `run.sh` (lead rerun: verify and nan 0 failures, after a fresh
  import, §3 trap 71). Smoke on the merged tree: 276 modules, 0 invalid.
- **Open:** glow, SSR and auto-exposure would still spread a NaN; whether to guard them too is the user's call (default
  no, until a report). The user's camera-sim needs a **Reimport** of `scenes/Ava/head.dna` for the strand clamp; the
  DOF fix alone already prevents the hexagon.

### 4.42 Camera white balance on CameraAttributes (October 2026) *(work task 24)*

User request (2026-10-26): a White Balance attribute on `CameraAttributesPhysical` and `CameraAttributesPractical`, as on
a real camera. Merged `449f085aa6`. Added on the shared base `CameraAttributes` (both inherit it, and exposure already
lives there): `white_balance_temperature` (Kelvin, 2000–10000, default 6500) and `white_balance_tint` (-150..150,
default 0), plus `RenderingServer.camera_attributes_set_white_balance(rid, temperature, tint)`. User wiki page: Engine
Additions → Camera White Balance.

- **Model** (`camera_attributes_storage.cpp`): camera semantics, the temperature is the illuminant the camera is set
  for. Illuminant on the Planckian locus with the Krystek approximation `Light3D` already uses for
  `light_temperature`, tint along the isotherm at 1/3000 Duv per unit, so ±150 is ±0.05 Duv (the extent of Unreal's
  `WhiteTint` at ±1; Lightroom-style numbers; positive = magenta image, as in Lightroom), von Kries adaptation in Bradford cone space onto the same model's 6500 K / tint 0 white. So
  the default is exactly the identity, and a light of temperature T under a white balance of T renders exactly like the
  default 6500 K light.
- **Plumbing:** `RendererCameraAttributes::white_balance_compute_gains()` computes three cone gains on the CPU; the
  shaders apply linear sRGB → LMS, the gains, LMS → linear sRGB with constant matrices, so only 12 bytes cross. Forced
  by the Forward+ tonemap push constant, 112 bytes against Vulkan's 128-byte guarantee: a 3x3 does not fit, the gains
  do (**now exactly 128, no headroom**, with a `static_assert`). Applied in linear scene-referred colour after exposure,
  FXAA and pre-tonemap glow, before tonemapping; the softlight glow is balanced on its own. Skipped at exactly 6500 K /
  0: Forward+ push-constant flag bit 7; Mobile spec constant 18 `use_white_balance` (`TONEMAP_MOBILE_ADRENO_BUG` moved
  to bit 19); Compatibility a `vec4` in the Tonemap UBO behind a uniform branch, at both exposure sites in `scene.glsl`
  and in `sky.glsl`.
- **Interface references regenerated on purpose:** the only change is override id 18 in the `tonemap_mobile` fragment
  variants (lead check: the scan reference's 1,743-line diff is renumbering; per module, only that fact is new).
- **Verified:** default bit-identical to the pre-change editor in all three renderers on the 4080 SUPER and lavapipe
  (0 of 57,600 pixels); 3200 / 10000 K and ±75 tint (±0.5 before task 29) within 1/255 of the model in all three and on WebGPU; WebGPU
  frames pixel-identical to native Vulkan; Forward+ arm `white_balance` (3200 K, tint 30; tint 0.2 before task 29, the same frame); smoke 276/276 on the merge.
- **Known gap:** Compatibility does not white balance a `BG_CANVAS` background (copied with exposure only).
- **User decisions** on the hand-offs page (`wb-tint-units`, `wb-model`, `wb-range`, `look-white-balance`): first
  shipped with the defaults (-1..1 at 0.05 Duv, Planckian everywhere, 1000–15000 K); then the user picked
  (2026-10-26) Planckian everywhere, **2000–10000 K** and tint **-150..150** keeping the physical extent (±150 = ±0.05
  Duv, 1/3000 Duv per unit), and judged the look "like a camera". Work task 29 (merged `add69b409d`) changed the
  inspector hints, the clamp in `white_balance_compute_gains()`, the scale constant `WHITE_BALANCE_DUV_PER_TINT`, the
  class docs and the Forward+ arm (tint 0.2 → 30, frame unchanged: 0 of 230,400 px). The old units were never
  released, so nothing converts them.

### 4.43 Bake isolation: the baker's capability answers stay inside the baker (October 2026) *(work task 27)*

User report (2026-10-26): exporting camera-sim for the web with FSR 2 on logged "Mismatch uniform type ... Expected
'Image', supplied: 'StorageBuffer'" for four FSR 2 passes, over and over. Proven to be the *editor's* frames during the
bake, not the web runtime (§3 trap 73): reproduced exactly (same four messages, same "left out 4455 shader group(s)")
with the editor of the time on a scratch copy of camera-sim. Merged `756b99bf6f`.

- `RenderingDevice::has_feature()` applies the bake's target answers only inside `RD::ShaderBakeFeatureOverrideScope`
  (per thread; opened in `_begin_customize_resources`, `_customize_resource`, `_customize_scene`). Outside a bake it
  costs one thread-local read. `shader_bake_feature_override_is_active()` still means "a bake is running".
- FSR 2's capability variants became shader groups with bake requirements (four groups for depth clip, reconstruct and
  lock: atomics × FP16; two for the luminance pyramid; FP16 groups for accumulate, autogen reactive and TCR autogen),
  only the selected one enabled; `FSR2Effect::Device::use_image_atomics` records the answer the resources and bindings
  follow. The WGSL of the groups WebGPU enables is byte-identical, so the precompiled table and stored references are
  unchanged. Checked for the same split everywhere else that reads `has_feature()` (list in the task's `for-tasks.md`):
  none.
- Numbers: `bake_isolation/run.sh` FAIL on the old editor (4 mismatches, 7 FSR 2 stages in the editor's flavour), PASS on
  the merge (8 editor frames drawn during the bake, 0 errors, 8/8 FSR 2 passes baked for WebGPU); fixture export FSR 2
  cache misses 7 → 0 and stages translated at load 2 → 0; camera-sim (dlink nothreads) 64 mismatches → 0, 1275 baked,
  0 translated in Chrome and Firefox; `--parity --feature fsr2,taa` PASS unbaked and baked (fsr2 0.142, taa 0.006, as
  before); smoke 276/276.
- New tier `webgpu_tests/bake_isolation/run.sh` (~1 min, Xvfb + Vulkan, no browser). CI runners may lack Vulkan under
  Xvfb.
- Note for the user: camera-sim's `project.godot` lost FSR 2 (`scaling_3d/mode=2`) at 16:56 the same day, presumably
  because of these errors; with this fix it can go back on.

### 4.44 NaN guards for glow, SSR and auto exposure (October 2026) *(work task 28)*

User decision 2026-10-26 (hand-offs `nan-guards`: "Guard all three now"), the follow-up §4.41 left open. Merged
`287109ddfd`. The bokeh
DOF's guard moved to a shared include, `servers/rendering/renderer_rd/shaders/effects/finite_inc.glsl`
(`finite_or_zero()` / `finite_or_zero3()` / `finite_or_zero4()`, `is_non_finite*()`; distinct names because WGSL has no
overloads), and every effect that reads the scene colour now passes it through once, where it is read:

- **Glow:** Forward+ `copy.glsl` `MODE_GLOW` first pass, the four `local_cache` loads per thread (inside the existing
  `FLAG_GLOW_FIRST_PASS` branch); Mobile `blur_raster.glsl` `MODE_GLOW_GATHER`, its four samples. Later levels read
  that output.
- **Auto exposure:** `luminance_reduce.glsl` `READ_TEXTURE` (once per pixel) and `luminance_reduce_raster.glsl`
  `FIRST_PASS` (once per texel read). The raster path only runs where storage is unavailable; Mobile does not
  apply auto exposure at all (its own warning), so it is guarded but not observable there.
- **SSR:** its input is `RB_LAST_FRAME`, made by `copy_to_rect(..., sanitize)` and `make_mipmap()`, which upstream
  already sanitised: inf (|x| > 3e10) and NaN (`notEqual(color, color)`) to 100. **That NaN test never fired on the
  4080** although glslang emits the correct `OpFUnordNotEqual` (the driver assumes no NaN). It is now
  `finite_or_zero4()`: NaN counts as black, infinity is still 100 from upstream's line. The SSR shaders themselves are
  unchanged. Side effect: every other `make_mipmap()` user (screen-texture mips for refraction/`SCREEN_TEXTURE`,
  runtime texture mip generation) now turns a NaN into 0 instead of (in intent) 100, and actually catches it.
- **Bokeh DOF** uses the shared helper; same code as before (`dof_finite()` is gone).

Numbers (4080 SUPER, native Vulkan and WebGPU Chrome real adapter; before = base `2eca8b0cf5` built in the same tree):

| Check | Before | After |
|---|---|---|
| `dof_nan/run.sh` Forward+ glow additive / softlight (pixels changed) | 59,791 / 6,434 (a blob at the luminance cap: NVIDIA's `min()` drops the NaN) | 4 / 4 |
| `dof_nan/run.sh` Mobile glow additive / softlight | 1,591 / 200 | 4 / 4 |
| `dof_nan/run.sh` SSR roughness 0 / 0.4 (black pixels) | 212 / 23,812 (the second after the first's NaN persisted) | 4 / 4 |
| `dof_nan/run.sh` auto exposure, Forward+ (mean brightness) | 0.4001 → 0.0000, whole frame | 0.4001 → 0.4001 |
| Tier total | 7 failures | 0 (all 24 DOF cases still pass) |
| Matrix `glow_nan` / `ssr_nan` / `auto_exposure_nan`, native delta | 1.261 / 28.684 / 97.513 | 0.005 / 0.004 / 0.003 |
| Same arms, WebGPU (unbaked) | FAIL 1.261 / 28.685 / 97.514 | PASS 0.005 / 0.004 / 0.003, parity ≤ 0.003 (baked too) |

Finite frames bit-identical natively: `glow`, `glow_map`, `ssr`, `ssil`, `refraction`, `auto_exposure`, `dof_far`,
`dof_near`, `dof_nan` and the off frames of the new arms, 0 differing pixels before vs after. WebGPU `--parity` on
the 10 guarded/new arms passes unbaked and baked (translated 133, under the 150 gate). Interface references unchanged
(smoke: 276/276 identical, 552/552 scan facts, 0 invalid).

Cost: an AND, a compare and a select per component (12 ALU ops per vec4): Forward+ glow first pass 48 per thread at
half resolution (~12 per scene pixel), Mobile gather 48 per quarter-resolution fragment, auto exposure 9 per pixel,
the last-frame copy +4 per pixel over upstream's test. Once per frame each; well under a microsecond at 1080p on the
4080, not separable from noise, so not measured with `gpu_time.mjs`.

Tests: `webgpu_tests/dof_nan/run.sh` now covers glow (additive, softlight), SSR (roughness 0, 0.4; Forward+ only, a
reported SKIP on Mobile) and auto exposure as well (`ONLY=dof,glow,ssr,exposure` narrows), gated also on changed
pixels (glow ≤ 64, SSR ≤ 256) and auto exposure on mean brightness (≤ 2 %). Forward+ matrix arms `glow_nan`,
`ssr_nan`, `auto_exposure_nan` (`maxDelta` 0.05; 87 arms).

### 4.45 The editor's update check looks at this fork's releases (October 2026) *(work task 30)*

User request (2026-10-26): "Check my fork's releases for the 'new version' checks". Merged `4b4bd00e62`.

`EngineUpdateLabel` (`editor/project_manager/engine_update_label.{h,cpp}`, the project manager's "Update available"
link) asked `godotengine.org/versions.json` and compared stock Godot's versions with 4.8.dev, which told this fork's
users about the wrong product. It now asks `api.github.com/repos/Shane-Gadsby/godotwebgpu/releases`
(`EngineUpdateLabel::FORK_RELEASES_REPO`; an empty string restores upstream's check, whose code is left intact).
Every change is tagged `// WebGPU fork`. User decisions pending on the hand-offs page (`update-newer-rule`, default
commit date, implemented; `update-repo`, default `Shane-Gadsby/godotwebgpu`).

- **Which release:** published releases only (drafts never; the unauthenticated API does not list them anyway).
  Prereleases only under *Check Newest Preview* (and *Auto* on a non-stable build, which this fork always is: 4.8.dev).
  The engine version is read from the release's asset names (`godot-webgpu-export-templates-<v>.tpz`,
  `godot-webgpu-editor-<v>-<os>.zip`): another major version is never offered, *Check Newest Patch* keeps the minor
  version, a release whose assets name none is not filtered. Newest by `published_at`.
- **Newer how:** the release's commit comes from its `main-<sha>` tag (or a full SHA in `target_commitish`). If it is
  the build's own `GODOT_VERSION_HASH`, the build is up to date. Otherwise a second request
  (`/repos/.../commits/<sha>`) gets the release commit's committer date, which is compared with
  `GODOT_VERSION_TIMESTAMP` (the build commit's committer date, `methods.py`): later = update available. An unknown
  time (a build without git) never reports an update. Chosen because releases carry no machine-readable fork version
  (it is only in the hand-written title) and the binary has none, so a version compare would need `version.py`, the
  release workflow and the naming habit to change; the commit date needs nothing new and is right for every case
  that matters (older build: told; the release's own build: not told; a later webgpu-4.8 build: not told). Its one
  blind spot: a build from a branch committed after the release but not containing it (webgpu-4.8 before a fix
  only on `main`) is not told. Two requests per check against GitHub's 60/hour unauthenticated limit.
- **The label** shows the release title without the "Godot WebGPU " prefix ("Update available: 4.8.dev 1.5.1 - OSX
  fix.") and opens the release's GitHub page. Network mode, offline label, error/retry, settings are unchanged.
- **Testing:** `tests/editor/project_manager/test_engine_update_label.cpp` (3 cases, `--test --test-case="*EngineUpdateLabel*"`).
  A dev build (`DEV_ENABLED`) reads `GODOT_UPDATE_CHECK_AS=<hash>:<commit UNIX time>` to pose as another build
  against the live API, so the label's states can be seen without building an old commit; release editors ignore it.

### 4.46 CI: `main` green after the 2026-10-26 merges (October 2026)

Asked for (user, 2026-10-26): find why PRs to `main` fail and fix everything until it passes, pushing `webgpu-4.8` and
merging to `main` directly, with the 🧪 WebGPU Tests runs those PRs start cancelled to save runner time.

- **#20's merge, 📊 Static checks failed** (run 40311774904), so no build ran. Fixed in #21 (`efa411b92a`): six
  shebang scripts made executable; ruff in `webgpu_tests/benchmark/readme_perf_table.py` (a regex with backslashes
  inside an f-string expression, moved into a variable, same output) and `sharpness.py` (variable `l`), plus ruff
  format; codespell and file-format fixes in `webgpu_notes/work/`; clang-format of
  `webgpu_texture3d_array_inc.glsl` (macro continuation spacing only). §3 trap 75.
- **#21's merge, the GCC sanitizer editor failed to link** (run 40315006599; every other job green): the SCU build
  never compiled `tests/editor/project_manager/test_engine_update_label.cpp`. Fixed in #22 (`f11d75f5d4`) by adding
  `"/editor/project_manager"` to the tests unit in `scu_builders.py`. §3 trap 74.
- **#22's merge: all green** (run 40321431357), release drafted as `main-41def1729690f515f19130b4a4dc099b80c80416`.
  The #21 run drafted `main-7509fee2ab8bd18b08a07075771712d621ad9fa9` too, since `draft-release` does not wait for the
  sanitiser editors (#20's design); its artifacts are the same.
- The 🧪 WebGPU Tests runs for #20 (a repeat), #21 and #22 were cancelled by request; the last complete one passed on
  #20 earlier the same day. Neither fix changes anything that workflow exercises (formatting, a benchmark
  report script, the SCU folder list).

### 4.47 Camera grain on CameraAttributes (October 2026)

User request (2026-10-28): noise grain as a practical and physical camera attribute, realistic, correct at every game
resolution, with a strength control and a type selector defaulting to the most realistic type. On the shared base
`CameraAttributes`: `grain_enabled` (off by default), `grain_type` (`GRAIN_TYPE_FILM` default, `_FILM_MONOCHROME`,
`_DIGITAL`), `grain_intensity` and `grain_size` multipliers; the ISO is `exposure_sensitivity`, now shown in the
inspector while grain is on even without physical light units. `RenderingServer.camera_attributes_set_grain()`.

- **Model** (`camera_attributes_storage.cpp`, comment block above `camera_attributes_set_grain()`): a 36x24 mm frame
  as in `CameraAttributesPhysical`. Film: Kodak diffuse RMS granularity fitted as `8 * (ISO/100)^0.23` (T-Max
  100/400/P3200, Portra 400), sqrt(density) growth around D = 1 at middle grey, 6 um clumps growing with
  `(ISO/100)^0.4`, density noise applied as stops of exposure through the negative's gamma 0.6 *before* the tonemapper
  (the tonemapper plays the print); colour film is 65% shared + 35% per-layer noise (a look choice, documented as
  such). Digital: 6 um photosites, 1400 e-/um² at ISO 100, scene 1.0 = saturation, shot + read noise (1.5 e- pre-gain,
  8 e- post-gain), Bayer weights 2 / sqrt(2) / 2, auto exposure treated as gain (auto ISO).
- **Resolution:** Selwyn's law. The shader gets the grain's own amplitude and its cell size in output pixels: cells
  below a pixel give white noise scaled by the cell size, larger ones cellular noise (nearest of a 3x3 jittered
  lattice). A first version interpolated a lattice and renormalized per pixel; that made per-pixel variance exact but
  inflated low-frequency power ~30% once cells passed a pixel, i.e. a 4K image looked grainier than a 1080p one.
  Measured after the fix (numpy port and native renders box-downsampled to a common grid): within ~10% from 360p to
  2160p, and 720p vs 1440p->720p within a few percent per luminance band in all three renderers.
- **Plumbing:** one packed `uint` (type, log cell size, two log amplitudes, 8-bit frame seed from
  `get_frame_number()`; layout in `camera_grain_inc.glsl`), because the Forward+ tonemap push constant was exactly 128
  bytes after §4.42: it takes the former `pad`. Mobile push constant 80 -> 96 bytes; Compatibility a `uint` in the
  Tonemap UBO, applied in `effects/post.glsl` (a copy of the include in `drivers/gles3/shaders/effects/`), and grain
  forces the post pass. Zero means off: a uniform branch, no new flags, spec constants or variants, so the interface
  references are unchanged (smoke 276/276, 552/552, 0 invalid). Not drawn in debug draw modes or reflection probes.
- **Verified:** native Forward+ (4080 SUPER, Vulkan), Mobile and Compatibility (llvmpipe) on a -7..+5 stop ramp and a lit
  scene; WebGPU Forward+ in Chrome (lovelace, 48 textures) matches native per band within 0.02 code values with a
  pixel-identical no-grain baseline. No Forward+ matrix arm: the grain is random per frame, so the parity check cannot
  compare it.
- **Known limits:** with FSR 1 or SMAA the grain is drawn at the 3D resolution and upscaled; Compatibility's post pass
  loses a little deep-shadow detail compared with its inline path (the same as glow, SSAO or adjustments); Mobile and
  Compatibility have no auto exposure, so no auto-ISO noise there. The seed repeats every 256 frames.

### 4.48 Camera LUTs on CameraAttributes, and a .cube importer (October 2026)

User request (2026-10-28): camera LUTs as a physical and practical camera attribute. Decisions (Hand-offs board
`lut-input`, `lut-cube-import`, `lut-with-env`): both display and camera-log inputs, selectable; a `.cube` importer;
with an Environment LUT too, both apply, camera first. On the shared base `CameraAttributes`: `lut_enabled`,
`lut_texture` (Texture3D), `lut_input` (`LUT_INPUT_DISPLAY` default, `_ARRI_LOGC3`, `_SONY_SLOG3`, `_PANASONIC_VLOG`,
`_CANON_LOG3`, `_RED_LOG3G10`, `_ACESCCT`), `lut_strength`; `RenderingServer.camera_attributes_set_lut()`.

- **Model** (`camera_lut_inc.glsl`): a display LUT takes the tonemapped image sRGB-encoded, after tonemapping and
  post-tonemap glow, before the Environment's adjustments and colour correction. A log input converts scene-linear
  Rec.709 to the camera's gamut and log curve (code values over 0-1, full range) and the LUT replaces the tonemapper,
  for the scene and the softlight glow alike. LUTs are sampled at texel centres (input 0 and 1 on the first and last
  entries, as .cube defines them; the Environment's own LUT path does not). Gamut matrices come from colour-science
  0.4.6 (Bradford to the ACES white for ACEScct); all six curves were checked against its encodings (exact; Canon Log 3
  is v1.2: the v1 coefficients are 0.12 off). Strength blends with the tonemapped image in sRGB-encoded values.
- **Plumbing:** Forward+ packs enable, input and strength into push-constant `flags` bits 8-23 (the push constant has
  no room left) and binds the LUT at set 3 binding 1; Mobile a `uint` in the former padding and set 0 binding 4;
  Compatibility a `uint` in the Tonemap UBO, `USE_CAMERA_LUT` in `effects/post.glsl` on texture unit 4, and the LUT
  forces the post pass. The renderers bind the default 3D texture when there is no LUT and only enable it for a real
  3D texture. **Interface references regenerated on purpose:** the only change is the new sampler + `texture_3d`
  pair in the four `tonemap` and two `tonemap_mobile` fragment variants (scan reference diff is additions plus
  renumbering).
- **`.cube` importer** (`ResourceImporterCubeLUT`, `editor/import/resource_importer_cube_lut.cpp`): 3D, 1D, and a
  1D shaper followed by a 3D table; `DOMAIN_MIN/MAX`, Resolve's `LUT_1D/3D_INPUT_RANGE`. A 3D table over 0-1 is kept
  exactly; anything else is evaluated on a grid (max(3D size, 33), 65 for 1D). Written straight to a
  `CompressedTexture3D` file, uncompressed RGBA half floats: a first version saved an `ImageTexture3D`, which saves by
  reading its data back from the RenderingServer, so a `--headless` import wrote an empty texture, and three files
  imported on worker threads hung the import. Unit tests in `tests/editor/import/` (folder added to the SCU tests
  unit, trap 74); not run here (needs a `tests=yes` editor).
- **Verified:** an identity LUT under each log input shows the encoding itself, compared with colour-science on a
  7-hue x 12-stop grid; display inverts (3D and 1D) against 1 - sRGB. Forward+ native (4080 SUPER, Vulkan): all
  within 0.61/255. Mobile: within 2.6/255 up to scene value 1.44; above ~2.0 its RGB10A2 scene buffer clips before the
  LUT, so log LUTs lose the brightest highlights on Mobile. Compatibility (llvmpipe), against its own post-pass
  baseline: log within 2.4/255, display within 5/255 (its approximate sRGB encode, shared with its Environment LUT).
  WebGPU Forward+ in Chrome (lovelace, 48 textures): pixel-identical to native Vulkan in every case. Smoke after the
  reference regeneration: 276/276, 552/552, 0 invalid.
- **Known limits:** display LUTs are SDR (HDR output clips at 1.0); LUT output is treated as sRGB, not BT.1886;
  the Mobile highlight clip above; `.cube` files with both tables and `DOMAIN_*` apply the domain to the 1D table.

### 4.49 Camera3D autofocus and handheld shake (October 2026) *(work task 38, camera batch)*

Camera realism batch (work board `camera-batch.md`, tasks 33-38). Scene side only (`scene/3d/camera_3d.*`, no renderer
change), merged `c2d0987359`. **Autofocus:** Manual / Single (`autofocus_trigger()`) / Continuous, on a tracked Node3D
or the nearest physics-ray hit of normalised screen points (collision mask); a servo in diopters with a time constant
(exact per-frame solution, frame-rate independent) and optional hunting overshoot; drives
`CameraAttributesPhysical.frustum_focus_distance`, or moves CameraAttributesPractical's near/far distances and
transitions keeping the band's diopter width; signals `focus_acquired` / `focus_failed`; runs in the editor preview,
with editor-save hooks that store the user's value. **Handheld shake:** seeded band-limited sinusoid sums per axis
(rotation, position, breathing) with exact RMS and spectrum; stabilization removes the set fraction above ~0.5 Hz
(first-order high-pass per partial); optional focal-length-referenced amplitudes; applied in
`_get_adjusted_camera_transform` so `transform` is untouched while `get_camera_transform()` and picking include it.
Verified (lead, merged tree): `results/38-camera3d-af-stabilization/tests/run.sh` OK at 30/60/144 fps (AF error after
one time constant 0.3679 = e^-1; shake RMS within 0.6%, spectrum within 0.7%, IS model within 0.0002), the windowed
editor check, and shake-off renders pixel-identical to the pre-merge editor in Forward+, Mobile and Compatibility; smoke
276/276, 552/552. Limits: AF writes into the attributes resource (cameras sharing it share focus); ray points not with
`physics/3d/run_on_separate_thread`; shake with physics interpolation untested. User answer `shake-in-editor`: shake
in the editor only behind a tick box, default off (`shake_visible_in_editor`, §4.55). §3 trap 78.

### 4.50 Camera finish pass: in-camera noise reduction and sharpening; Camera3D monitoring overlays (October 2026) *(work task 37, camera batch)*

Merged `ffda7ef1d3`. A **camera finish pass** after the 3D image is complete (after tonemapping, FSR/SMAA, debug draw and
compositor effects), at output resolution, before 2D; skipped entirely when nothing in it is on.
- **CameraAttributes:** `noise_reduction_{enabled,strength,chroma_only}` (bilateral on display Y'CbCr, Tomasi-Manduchi
  1998; chroma range sigma 2x luma's) and `sharpening_{enabled,amount,radius,halo}` (unsharp mask on luma, radius in
  pixels of a 1080-line frame, halo = CAS-style clamp to the 3x3 range). Model in `camera_attributes_storage.cpp`
  ("Camera finish").
- **Camera3D, Monitoring group:** `monitoring_visible_in_output`, zebras (95 IRE; optional second zebra as a ±5 IRE
  window at 70), focus peaking (Sobel on display luma), false colour (ARRI ALEXA bands), histogram (luma/RGB, 256 bins,
  GPU compute). Sent to the server only in the editor or with Visible in Output, so a game with editor-only overlays
  runs nothing; `CameraData::monitoring` carries them to the renderer.
- RD `effects/camera_finish.*`, `camera_finish.glsl` + `camera_histogram.glsl`; Compatibility `GLES3::CameraFinish`
  (everything but the histogram: no compute). Single-view only (XR skipped).
- **Verified (lead, merged tree, all three renderers):** default 0 px vs the pre-merge editor; zebra coverage = fraction
  above level (0.0470/0.0469); false colour 100% of pixels on the band table; histogram bars exact vs a CPU histogram
  (Forward+, Mobile); peaking IoU 1.0 vs CPU Sobel (0.997 Compatibility, which has no DOF); NR at ISO 6400 luma sigma
  5.6 -> 1.95 at strength 1, chroma-only leaves luma; sharpening overshoot within 0.6/255 at 1080p, halo width doubles at
  2160p (peak ~10% under a dense Gaussian there: taps stride 2 px, documented); Visible in Output off = 0 px in a game
  run, overlays drawn in an editor run. Worker: WebGPU pixel-identical to native except the animated zebra phase.
- Not yet: a by-eye check in the real editor (Preview check box, inspector preview); questions `zebra-colors`,
  `zebra2-window`, `peaking-source` on the hand-offs page (defaults built).

### 4.51 Camera motion blur from the shutter, and rolling shutter (October 2026) *(work task 34, camera batch)*

Merged `4a96bd2ae6`. CameraAttributes `motion_blur_*` (enabled, shutter_angle 180°, strength, max_length 0.05 of frame
height) and `rolling_shutter_*` (enabled, readout_time 20 ms); `CameraAttributesPhysical.motion_blur_use_shutter_speed`
(default on) takes the exposure time from `exposure_shutter_speed`. ProjectSettings
`rendering/camera/motion_blur/motion_blur_quality` (8/16/32 taps). Blur = motion per frame x exposure time / frame
time; rolling shutter shows row y at readout x (y/H - 0.5). Pass `effects/camera_motion_blur.*` (own push constant):
prep (velocity + depth; the sky gets camera motion from depth) -> tile max -> neighbour max -> gather (rolling shutter by
fixed-point iteration, then McGuire et al. 2012's reconstruction with Jimenez 2014's weights). After DOF, before auto
exposure and glow; Forward+ turns motion vectors on (and resolves them under MSAA) whenever it is on. **Forward+ only**
(desktop and web); Mobile and Compatibility ignore it (documented). Two fixes to McGuire's published filter, found by
measuring: its weights stepped a moving edge (0.39 -> 0.87 instead of a ramp through 0.5) and its tap spacing shortened
every blur to S/(S+1). Verified: blur length within 0.3% of speed x exposure at 720p/1080p (worker; lead reproduced
0.9997 at 1080p 1/50 s), skew within 1.1% geometry / 0.5% sky (lead: sky 0.995), WebGPU 1.000 at 165 Hz, MSAA 0.998;
off bit-identical in all three renderers (lead, merged tree). Trap for measuring it: the test square wraps around the
frame, and a capture whose exposure spans the wrap measures short (frames=60 at 1/50 s read 0.82). User answer
`motion-blur-editor`: in the editor only behind tick boxes, default off (`motion_blur_visible_in_editor`,
`rolling_shutter_visible_in_editor`, §4.55).

### 4.52 CameraAttributes lens optics and the CameraEffects uniform buffer (October 2026) *(work task 33, camera batch)*

Merged `779120b64e` (conflicts with 34/37 resolved by applying task 33's diff onto the merged side and checking it adds
and removes exactly task 33's lines). Sensor formats (replacing the hard-coded 36x24; grain now uses the sensor
height), physical vignetting (cos⁴ + pupil overlap; practical strength/falloff), Brown-Conrady distortion (automatic per
focal length, auto-crop), lateral chromatic aberration, anamorphic squeeze (Camera3D keeps the horizontal FOV), ND
filters and T-stops, Airy diffraction softening and focus breathing; Forward+, Mobile, Compatibility and WebGPU.
- **CameraEffects uniform buffer** (`camera_effects_inc.glsl`, `CameraEffectsUBO` in `camera_attributes_storage.h`):
  std140, 512 bytes: `uvec4 header` (x lens bits, y glare bits, z exposure-automation bits, w free), `vec4 lens[8]`,
  `glare[6]` (task 35), `exposure[2]` (task 36), `reserved[15]`. Forward+ tonemap set 1 binding 1, Mobile set 0 binding
  5, Compatibility UBO binding 16 behind `USE_CAMERA_EFFECTS`. Filled per pass by
  `RendererCameraAttributes::camera_attributes_fill_effects_buffer()` (`_fill_effects_lens/_glare/_exposure`), owned
  per viewport (`CameraEffectsBufferRD`), uploaded only when it changes; a shared all-zero buffer when nothing is on;
  Mobile skips the subpass and Compatibility forces the post pass when in use. **New users of it add their bits to
  `camera_attributes_uses_effects_buffer()`.**
- Order in the pass: lens resample (distortion, CA, diffraction) at the first read, FXAA following the lens, glow read
  where the lens maps the pixel, vignetting after pre-tonemap glow, then white balance, grain, tonemapping, LUT.
- Fixed on the way: Compatibility's fast-sRGB round trip was off by up to 6.8/255 near black (exact inverse now).
- **Verified (lead, merged tree):** defaults pixel-identical to the pre-merge editor in 9/9 renders (3 attribute kinds x
  3 renderers); vignetting vs cos⁴ x pupil overlap within ~0.01; distortion dots within 0.035 px of Brown-Conrady
  (0.12 px Compatibility) over displacements up to 34 px; CA spread/radius 0.00500 at 540p and 1080p; Airy sigma
  2.455 px vs 2.465 at 4K (Compatibility ~5% narrower, documented). Worker: FOV for all 7 formats within 2e-6°, WebGPU
  pixel-identical to native on 8 cases. Interface reference: the UBO in the six tonemap fragment variants only.
- Not tested: ND/T-stop on screen, MSAA, XR, scaled viewports. Follow-ups: a Forward+ matrix arm `lens_optics`;
  longitudinal CA in the DOF pass. Questions `breathing-default`, `ca-aperture` on the hand-offs page.

### 4.53 Auto exposure metering modes and auto white balance (October 2026) *(work task 36, camera batch)*

Merged (no conflicts). CameraAttributes (both kinds) `auto_exposure_metering_mode`: Average (default, untouched),
Center-weighted (Nikon's 75% of the weight in a 12 mm circle), Spot (size in % of frame, UV point), Highlight-weighted
(a percentile exposed to 1.0); auto white balance (speed, temperature range; manual temperature/tint stay on top as a
bias, neutral = display white). Both on the GPU without readback in a new `CameraMetering` effect
(`camera_metering.glsl`, 7 compute variants); the AWB gains reach the Forward+ tonemapper at set 1 binding 2, gated by
`header.z` bit 1. Forward+ only (auto exposure already was); Mobile and Compatibility keep Average and manual white
balance, documented, so `camera_attributes_uses_effects_buffer()` is not extended. Metering uses the arithmetic weighted
mean (like Average), not a log-average. **Upstream bug found, not fixed:** Godot's Average reduction drops the right 20%
of a 1080p frame (and the bottom 27% at 720p) because each level rounds its size down; left as is so defaults stay
identical. **Verified (lead, merged tree):** defaults 18/18 renders pixel-identical in all three renderers; centre and
spot (centre and off-center) within 0.0005 EV of a Python reference from the AE-off HDR frame at 1080p and 720p,
highlight within 0.03 EV. Worker: AWB brings a grey card under 3200 K from r/g 1.94, b/g 0.38 to 1.0000/1.0002;
WebGPU pixel-identical (metering) / within 1/255 (AWB); +0.05 ms per feature at 1080p. Questions `metering-statistic`,
`average-dropped-edges`, `awb-neutral` on the hand-offs page.

### 4.54 Bokeh shapes, tilt-shift, starburst, halation; Environment lens flare, veiling glare, diffusion (October 2026) *(work task 35, camera batch)*

Merged `ec882a87c2` (conflicts with task 36 resolved by applying task 35's diff onto the merged side, checked to add and
remove exactly its lines; `tone_mapper.cpp` by hand, `CameraAttributes.xml` element by element).
- **CameraAttributes:** aperture blades (count, curvature, rotation; override the project's bokeh shape per camera),
  cat's eye bokeh, starburst (2 spikes per blade for odd counts, 1 for even, stronger stopped down), halation.
  **CameraAttributesPhysical:** tilt-shift (Scheimpflug hinge rule: each pixel's own focus distance in the DOF).
- **Environment:** lens flare (ghosts on the line through the centre), veiling glare, diffusion filter (+ black variant).
- **Glare chain:** an unthresholded RGBA16F mip chain built with glow's passes, bound to the tonemap pass (Forward+ set 2
  binding 2, Mobile set 0 binding 6); parameters in the CameraEffects `glare[6]` region / `header.y`. Bokeh push
  constant now exactly 128 bytes. Compatibility gets none of it (no DOF; its post pass sees light clipped near white),
  documented. Mobile: RGB10A2 clips highlights, so glare from bright sources is ~20x weaker.
- **Verified:** worker (native vs independent models): blade vertex angles within 0.1-3°, cat's eye ratios within ~0.04
  of the two-circle model, tilt band at row 339 vs 344.5 predicted, spikes 6/14/8 for 6/7/8 blades, flare ghosts within
  1.6 px of the line, veiling glare 0.00212 vs 0.00212, WebGPU repeats native (halation ~12% tighter, spikes ~30%
  brighter: Chrome's filtering). Lead (merged tree): defaults 9/9 identical; halation sigma 13.47 / 54.17 px vs 13.44 /
  53.76 predicted, no blue; diffusion leaves a flat field unchanged. A `-Wenum-conversion` in
  `_glare_requested_bits()` fixed at integration (would have failed werror).
- **Upstream problem found, not fixed:** Mobile's DOF ignores CameraAttributesPhysical (`bokeh_dof_raster()` never sets
  the physical flags), so a physical camera on Mobile has no DOF; fixing it changes existing Mobile renders.
- Not run: Practical-blur bokeh shapes and cat's eye on Mobile; GPU cost (the starburst is the expensive part).
  Questions `starburst-default-strength`, `halation-min-size`, look `look-bokeh-glare` on the hand-offs page.

### 4.55 Camera follow-ups from the user's answers; handheld shake presets (October 2026) *(work task 39, camera batch)*

Merged. From the hand-offs page: **zebra colors user-selectable** (`monitoring_zebras_color` default black,
`monitoring_zebras_second_color` default white; new `RS.camera_set_monitoring_zebra_colors()`; the camera finish push
constant is now a full 128 bytes); **editor tick boxes, default off**: `CameraAttributes.motion_blur_visible_in_editor`
and `rolling_shutter_visible_in_editor` (one per group: each group's enable check box hides the rest of its group) and
`Camera3D.shake_visible_in_editor` (unticked, shake does no work in the editor; a running game is unaffected; autofocus
unchanged). **Handheld shake presets** (user request): `Camera3D.shake_preset` with Custom (default, today's values) and
Handheld, Handheld Stabilized, Handheld Walking, Running, Shoulder Rig, Gimbal, Tripod in Wind, Vehicle Mount, sources
cited in the code; editing any shake value switches to Custom; saved scenes keep their preset. Verified (lead, merged
tree): `results/39-*/tests/run.sh` OK (68 checks: defaults and default-colored zebras pixel-identical in all three
renderers, zebra colours within 1/255, tick boxes in editor vs game runs, presets' measured RMS within 5% and band
centres within 2.4% over 120 s); task 38's `tests/run.sh` OK after ticking `shake_visible_in_editor` in its editor test.

### 4.56 Web loading screen: progress bar toggle and colours (October 2026) *(work task 42; §2.49)*

User request. Web export options `loading_screen/progress_bar/enabled` (default on) and, shown only while it is on,
`border_color` / `background_color` / `fill_color` (defaults `#b2b2b2` / `#efefef` / `#0075ff`, Chrome's own colours).
Both default shells hide the bar when off and style it (CSS custom properties, `::-webkit-progress-*` /
`::-moz-progress-bar`, the indeterminate sweep) only when a colour differs from its default, so at defaults every browser
keeps its own look and exports made before look the same. Custom shells get a sibling placeholder `$GODOT_PROGRESS_BAR`
(`enabled`, three CSS hex colours, `customColors`), so shells walking `$GODOT_LOADING_SCREEN` are unaffected. Verified:
default export HTML differs only by the new shell code; default rendering pixel-identical in Chrome and Firefox for both
shells; 14/14 real exports (7 presets x Chrome and Firefox) start without errors with the expected colours and hiding;
every run through one launch helper that asserts the adapter (the first, flagless runs were discarded, §3 trap 79);
dev_mode build and smoke OK (lead, merged tree). Not done: Safari; a by-eye check that unticking the toggle hides the
three pickers in the editor's export dialog. Wiki: Web Export Options updated.

### 4.57 Longitudinal chromatic aberration; Mobile depth of field for physical cameras; camera arms in the Forward+ matrix (October 2026) *(work task 44)*

Merged. **Longitudinal CA** (user answer `ca-aperture`: lateral stays physical, longitudinal in the DOF pass):
`CameraAttributes.longitudinal_chromatic_aberration_enabled/_strength` + an RS setter, in the DOF pass on Forward+ and
Mobile, off by default. Model: an achromat's red and blue focus 1/2200 of the focal length behind green (Smith;
Kingslake and Johnson); Practical cameras use a ±2.7% blur scale. It uses the bokeh push constant's last free word (still
128 bytes). Measured on a defocused edge (strength 10): fringe 2.10 px vs 2.13 modelled at f/1.4, about half at f/2.8;
green behind focus, magenta in front. **Mobile physical DOF** (user answer `mobile-dof-physical`: Fix it):
`bokeh_dof_raster()` now takes the physical model as the compute path does; before, a CameraAttributesPhysical camera had
no blur at all on Mobile (edge radius 0.00 px), now 8.15 / 4.16 px vs Forward+ 7.89 / 4.03 and the model 7.81 / 3.91;
existing Mobile scenes with a physical camera now blur. **10 Forward+ matrix arms** (87 -> 97, category `camera`):
lens_optics, bokeh_shape, longitudinal_ca, tilt_shift, starburst, halation, lens_flare, veiling_glare_diffusion,
camera_lut, in_camera_processing; worker: full matrix 97/97 unbaked with --parity, the 10 new arms baked too, WebGPU within
0.003 of native. Interface references: only `(3,120)` added to the Mobile DOF composite fragment (it now reads the push
constant). **Lead (merged tree):** dev_mode editor and web template_release builds clean (0 warnings, 292 precompiled),
smoke OK, and lens_optics / longitudinal_ca / camera_lut pass `--parity` (native diff 0.002-0.003).

### 4.58 Average meters the whole frame; log-average metering; sharper halation; starburst default 20 (October 2026) *(work task 40)*

User answers on tasks 35/36. **Average auto exposure now meters the whole frame** (`average-dropped-edges`: Fix it):
Godot's Forward+ `luminance_reduce.glsl` rounded each level's size down and dropped the right ~20% of a 1080p frame and the
bottom ~27% at 720p; each 8x8 block now writes its sum, levels round up, the last divides by the pixel count. Existing
auto-exposed Forward+ projects change (test scene: -0.07 EV at 1080p, +0.32 EV at 720p), documented; Mobile's raster
path already covered the frame and never applies auto exposure. **`auto_exposure_metering_log_average`** (`metering-
statistic`: arithmetic default, log-average option): Reinhard's exp(mean(log(v + 1e-4))) for Average, Center-weighted
and Spot (Highlight is a percentile, unchanged). **`halation_high_quality`** (`halation-min-size`: option, current
default): a full-resolution first level for the Forward+ glare chain (radius 1: 3.38 px vs 3.36 model, 3.95 without; +0.18
ms at 1080p). **`starburst_strength` default 20** (`starburst-default-strength`). Verified (lead, merged tree): dev_mode
build clean, smoke OK; 16/18 default renders pixel-identical to the pre-merge editor in all three renderers, the two
others the intended Average change (Forward+ auto-exposed scenes); Average now reads the whole-frame mean (1.0280 / 1.0215
vs 1.0276 / 1.0211 at 1080p / 720p; before 0.978 / 1.278). Worker: log-average within +0.0005 EV of a Python reference,
WebGPU pixel-identical for metering. §3 trap 80. Question `glare-lod-calibration` on the hand-offs page.

### 4.59 Micro shadows on Environment (October 2026) *(work task 49; survey §2.48, `pp-micro-shadows`)*

`Environment.micro_shadows_enabled` (off) / `micro_shadows_opacity` (1.0), RS `environment_set_micro_shadows()`. Each
directional light is multiplied by `mix(1, saturate(N.L + 2*AO^2 - 1), opacity)` (Brinck and Maximov 2016, HDRP's
`ComputeMicroShadowing`), left alone where N.L < 0; N the normal-mapped normal, AO the material's own (before SSAO and
`ao_light_affect`); not with per-vertex lighting. Forward+ and Mobile carry the opacity in the scene UBO's former `pad`
word (no new bindings or variants, references unchanged); Compatibility has its own copy and one more vec4 in its scene UBO.
Worker: per-pixel factor vs the formula on an AO-gradient quad at 5 light elevations, mean error <= 1e-4 (max 0.0009
Forward+, 0.002 Mobile, 0.035 Compatibility near black); off / opacity 0 / no AO map bit-identical in 27 comparisons;
full Forward+ matrix 98/98 at parity, new arm `micro_shadows`. Lead (merged tree): dev_mode editor and web template clean,
292 precompiled, smoke OK; `micro_shadows` and `omni_light` at parity. Cost not measured (a few ALU per pixel per
directional light behind a uniform branch). Wiki: Engine-Additions-Micro-Shadows.

**Fixed 2026-12-05:** Forward+ declared `micro_shadow_ao` inside the `AMBIENT_LIGHT_DISABLED` GI block and read it in
the directional light code outside it, so any material with `render_mode ambient_light_disabled` failed to compile on
Forward+ (Mobile and Compatibility declare it outside). Found by chance; nothing compiled every render mode.
`tests/render_modes/run.sh [editor]` now does: each spatial render mode from `shader_types.cpp` on its own, with a
shadowed sun and an omni light, on Forward+ and Mobile under Xvfb (~1 min), failing on any compile error.

### 4.60 Build scripts: the no-threads, no-dlink web templates first (October 2026) *(work task 50; §2.50)*

User request. Every `build-*` helper builds and installs `web_nothreads_{debug,release}.zip` right after the editor (and
`wgsl_convert_cli`), prints "Ready to export", then the rest. `build-linux.sh`: editor -> wgsl_convert_cli -> emsdk
patches -> the pair -> Linux templates -> the other web variants; the narrowing flags still apply (a filter excluding
threads=no or dlink=no skips the pair with a warning); the timing table gains a "ready to export" line; new `EDITORS_DIR` /
`TPZ_COPY_DIR` overrides. `build.sh` / `build-macos.sh` / `build-windows.ps1` gained the non-dlink pair first and **no
longer install their dlink pair as `web_nothreads_*.zip`** (§3 trap 81); native template builds use the PATH from before
`emsdk_env`. The pair reaches the editor at once because `builds/<version>/templates` is a symlink to the export templates
folder on the user's machine; the ready line warns when they differ. Verified: one narrowed `build-linux.sh` run (ready at
2:18, total 6:03, exit 0), `bash -n` / shellcheck / the PowerShell parser clean, smoke OK; not run: the Linux native
template step after the pair, the dlink variants, macOS/Windows end to end (the next full run confirms it: "Ready to
export" about 2-3 minutes in).

### 4.61 Web Start button screen (October 2026) *(work task 51; §2.51, camera-sim spec + user styling)*

`html/start_button/enabled` (off) and, shown only while ticked: `text`, `background_color` (#3a3a3a), `text_color`,
`border_color`, `border_width`, `border_radius`, `font_family`, `font_size`, `padding`, and `custom_state_colors` with
`hover_color` / `pressed_color` (otherwise 15% / 30% darker). Passed in `$GODOT_CONFIG` as `startButton` (documented in
`config.js`; the config JSON now escapes `<`). Both default shells get a `'start'` mode; the old startup branch is
`startEngine()`, run on press; the missing-features check stays at page load; the button is never focused by script;
`cursor: pointer`, focus ring, Enter/Space. Nothing of the engine runs before the press. Worker: default export differs only
by the config key and shell code, game pixel-identical in Chrome and Firefox; `start_test.mjs` (cross-origin iframe) 15/16:
before the press `engine.rtenv` unset, no canvas width, only index.html / index.js / splash requested, no parent scroll; up
in 5-10 s after; styles, focus, keys OK; the one miss is Firefox not showing `:active` while Space is held. Lead (merged
tree): dev_mode editor and web template clean, smoke OK, launches audited. Not done: a windowed-editor check of the
dialog; Safari. Questions `start-button-*` on the hand-offs page. Preload is task 53.

### 4.62 Web `DisplayServer.window_set_size()` resizes the game (October 2026) *(work task 52; §2.52, camera-sim)*

`godot_js_display_desired_size_set()` resized the canvas synchronously, so the next `process_events()` size check saw
no change: the root `Window` never emitted `size_changed`, the viewport kept the old size and the WebGPU surface was
never reconfigured ("surface texture differs from configured"); under the render thread the OffscreenCanvas was not
resized at all. It now returns whether the canvas changed, and `DisplayServerWeb::window_set_size()` then runs the
browser-resize path (`_canvas_size_changed()`). Canvas resize policy 0 (None) no longer consumes a pending page resize.
Worker: `results/52-web-window-set-size-signal/resize_test.mjs` under policies 0/1/2, nothreads and threads. Lead
(merged tree): dev_mode editor and web template clean, the test passes under all three policies (nothreads), 0
warnings. The shell's `fitCanvasToViewport()` refit after an engine-driven resize went to task 54. §3 trap 82.

### 4.63 Web start screen downloads the game while it waits (October 2026) *(work task 53; §2.51, camera-sim spec)*

`html/start_button/preload` (on) and `html/start_button/preload_progress` (on; shown only while `preload` is), both
shown only with `html/start_button/enabled` and passed as `GODOT_CONFIG.startButton.preload` / `.preloadProgress`. New
`Engine.prototype.prefetch(onProgress)` fetches through the `Preloader` exactly what `startGame()` will ask for (the
wasm, the main pack, the shader pack, the shader extras at low priority, and the texture pack `pickTexturePack()` picks
from the adapter's features), with no wasm compile and no GPU device; `startGame()` reuses every download and its
progress continues from what is loaded. The `Preloader` keys downloads by URL, forgets a failed one so the next
request retries it, frees buffers once the files are in the engine's file system, and no longer hangs forever on a
connection cut mid-body. `Engine.pickTexturePack` is public. Both default shells prefetch on the start screen unless
Save-Data is on, showing "Downloading N%" then "Ready". Worker: 18/18 runs (9 scenarios, Chrome and Firefox headed,
adapter asserted; cross-origin iframe, baked Forward+ project with both texture families): each file requested once,
engine idle before the press, press-to-game 0.89 s (Chrome) / 0.73 s (Firefox) against a warm-cache export, a
throttled download's bar never goes backwards, Save-Data fetches nothing early, a failing main pack is refetched on the
press. Lead (merged tree, with 46): dev_mode editor and web template 0 warnings; `ready`, `savedata`, `fail` and `auto`
pass in Chrome and Firefox. Not done: Safari, a real network, the windowed-editor dialog. The `webgpu-full-size.html`
shell's own device request asks for 16 textures per stage, so it runs Forward Mobile (pre-existing). §3 trap 83.
camera-sim can drop its `window.fetch` wrapper for `prefetch()` (results/53-web-preload-before-start/for-tasks.md).

### 4.64 Screen-space light shafts (October 2026) *(work task 46; survey §2.48, `pp-light-shafts`)*

`DirectionalLight3D.light_shafts_enabled` opts a light in (the first that does is the sun); `Environment.light_shafts_*`
(intensity, threshold, decay, tint) and `rendering/environment/light_shafts/quality` (16/32/64 samples). Mitchell's
radial blur (GPU Gems 3 ch. 13) as an exponentially weighted mean of the sky mask on the way to the sun, in frame
heights, with a lengthwise prefilter over one march stride, so the result is the same at every resolution and sample
count. RD (Forward+, Mobile, web): four quarter-resolution raster passes (`RendererRD::LightShafts`) added to the
scene light before DOF and tonemapping, own push constant, no tonemap binding. Compatibility: `GLES3::LightShafts` +
`post.glsl` `USE_LIGHT_SHAFTS` (texunit 6), single view. Worker: defaults bit-identical (6/6), render vs an
independent numpy model correlation 0.997-0.999 native and 0.990-0.9996 WebGPU, WebGPU within 0.5-3% of native
energy, +0.07 ms GPU on WebGPU at 1152x648. Lead (merged tree): defaults 0 px against the pre-merge editor in all
three renderers; model correlation 0.998 Forward+, 0.997 Mobile, 0.972 Compatibility, 0.990 WebGPU; WebGPU shaft
energy 0.987 of native. §3 traps 84, 85.

### 4.65 Environment colour grading (October 2026) *(work task 45; survey §2.48, `pp-grading`)*

A **Color Grading** group on `Environment` (`grading_*`, 28 properties, off by default): colour filter, hue shift,
vibrance; lift/gamma/gain; shadows/midtones/highlights with ranges; channel mixer; split toning; eight `Curve` curves
(master, R, G, B, hue-vs-hue, hue-vs-sat, sat-vs-sat, lum-vs-sat). RS `environment_set_color_grading()` and four more.
Display-referred, in URP's LutBuilderLdr order (`servers/rendering/storage/color_grading.cpp`, sources cited), baked
on the CPU worker threads into one 33³ RGBA16F LUT of lattice points only when a grading value changes (1.5 ms median
with everything on, 4.6 ms single-threaded as a no-threads web export pays). Forward+ / Mobile / web: the LUT uses the
existing colour correction slot (no tonemap binding or interface change); a 2-variant compute shader
(`effects/color_grading.glsl`) composes it with the user's `adjustment_color_correction` LUT and outputs linear for HDR
viewports; the tonemap samples it at lattice points (§3 trap 86). Compatibility: post-pass `USE_COLOR_GRADING`
(texunit 5) before the user LUT. Vibrance is clamped at full desaturation (below -0.5 it inverted saturated colours).
Worker: 25 cases against an independent numpy reference (729 lattice + 512 off-lattice patches): Forward+ within
1/255 of the baked-LUT model and 0.65/255 of the exact math; Mobile 1-3/255; web pixel-identical to native in 31
captures; defaults 0 px (12 renders). Lead (merged tree with 46 and 47): defaults 0 px against the pre-merge editor in
all three renderers (off, off-chart, user 3D LUT alone); six cases within 1/255 of the LUT model in Forward+, 1-2/255
in Mobile and Compatibility (Compatibility measured on its post-pass input, `compat_check.py`); web pixel-identical to
native Forward+ in all seven compared cases. Questions `grading-hdr`, `grading-look`. No Forward+ matrix arm yet.

### 4.66 Panini projection (October 2026) *(work task 47; survey §2.48, `pp-panini`)*

`CameraAttributes.panini_enabled / panini_distance / panini_vertical_compression` (Sharpless, Ballestrem and Thomas
2010) in task 33's lens resample of the tonemap pass (header bit 32, free `lens[2].zw`, `lens[4].zw`, `lens[7].zw`; no
layout change, no new binding), all three renderers and the web, off by default. The image is scaled so no border
shows: the horizontal FOV is kept, the vertical one narrows (to 2/3 of its tangent at 120°, d = 1). Vertical
compression is this fork's definition: 1 = the paper's projection, 0 = horizontal lines straight. The math lives in
`servers/rendering/panini_projection.h`, shared with Camera3D, whose `unproject_position`, `project_ray_normal`,
`project_local_ray_normal` and `project_position` follow it (orthogonal cameras and XR skip it; lens distortion is
not followed, documented). Worker: dots within 0.39 px of an independent numpy model in every renderer and the web;
Camera3D unproject 6e-6 px from the model; verticals straight; spheres round at d = 1, s = 1. Lead (merged tree):
off 0 px against the pre-merge editor in all three renderers; dots within 0.29 / 0.29 / 0.37 px (Forward+ / Mobile /
Compatibility) and 0.36 px on the web (baked export). The worker's web captures had soft edges against native even
with Panini off (an unbaked headless export; not seen in the lead's baked one). Not tested: MSAA, scaled 3D, frustum
offsets. Questions `panini-vertical-compression`, `panini-fov`, `panini-look`. §3 trap 87.

### 4.67 Web: the embedding page drives the game's fullscreen (October 2026) *(work task 54; §2.53, camera-sim)*

`html/embed_fullscreen/enabled` (off) and `html/embed_fullscreen/allowed_origins` (comma-separated, shown only while
enabled; empty = any parent), passed as `GODOT_CONFIG.embedFullscreen`. A page on another origin cannot fullscreen the
game's canvas (its click is not user activation in a cross-origin iframe), so it fullscreens the iframe and says so
with `postMessage`: parent → game `{type: 'godot:fullscreen', on}` on every `fullscreenchange` and in answer to game →
parent `godot:ready`; game → parent `godot:exit-fullscreen` (`window_set_mode(WINDOWED)` while the parent holds it;
the mode changes on the parent's answer, `godot_js_display_fullscreen_exit()` returns 2) and `godot:request-fullscreen`
(`window_set_mode(FULLSCREEN)` once a protocol parent is known; canvas request after 1 s without an answer).
`GodotDisplayScreen.isFullscreen()` counts the parent's fullscreen, so the existing sizing path draws at iframe size x
DPR and fires `size_changed`. Only `event.source === window.parent`, only listed origins; the parent's echo of the
game's own canvas fullscreen is ignored; option off or not framed = no listener. `full-size.html` refits from a
`ResizeObserver` on the canvas (task 52's leftover). Worker: `embed_test.mjs` on two origins, all 8 points in Chrome
and Firefox; task 52's `resize_test.mjs` with a scale check under policies 0/1/2. Lead (merged tree with 48): dev_mode
editor and web template 0 warnings; Chrome all checks pass; Firefox 59/59 on a rerun after a first run where the
parent's own fullscreen request was ignored 6 times (§3 trap 88); resize test passes under all three policies. Not
done: threads template, Safari, the export dialog by hand. Question `embed-request-option`. camera-sim's switch-over
steps are in `results/54-web-embed-fullscreen-messages/for-tasks.md`.

### 4.68 GTAO as an SSAO method (October 2026) *(work task 48; survey §2.48, `pp-gtao`)*

`rendering/environment/ssao/method` (ASSAO default, or GTAO) and `RS.environment_set_ssao_method()`. `effects/gtao.glsl`
ports XeGTAO (Intel, MIT; Jimenez et al. 2016) and writes the same AO texture ASSAO does, so the scene shader and the
SSAO debug view are unchanged; §2.34's RT AO can be a third method writing it too. Reuses the Environment's SSAO
settings (default intensity and power give XeGTAO's reference). Quality levels 2x2, 3x2, 3x3, 9x3 and 9-18x4 slices x
steps (XeGTAO's two lowest presets darken open ground without TAA). Forward+ and web only (Mobile has no SSAO,
Compatibility keeps its own). With TAA the noise changes per frame (XeGTAO's design; slight shimmer, question
`gtao-taa-noise`). Worker: against a numpy ray-traced reference, GTAO Medium MAE 0.028 / correlation 0.90 / creases
+0.05 too light, against ASSAO's best 0.037 / 0.83 / +0.15; web within 0.001 of native; Medium at half size 0.31 ms at
1080p (ASSAO default 0.29 ms), High full size 2.0 ms (native). Lead (merged tree with 54): default method AO buffer and
final image 0 px against the pre-merge editor; the reference numbers reproduce (gtao q2 full 0.0275 / 0.902, web
0.0275 / 0.902); smoke OK with the five GTAO modules added to the interface references; **full Forward+ matrix 99/99
at parity, unbaked and baked** (new arm `gtao`). §3 trap 89.

### 4.69 Glare chain calibrated per lod (October 2026) *(work task 55; user answer `glare-lod-calibration`: Recalibrate)*

Halation, the diffusion filter and the lens flare blur now have their modelled size at every resolution. Three faults,
measured from HDR captures (§3 trap 80): (1) the chain's blur per lod is sigma² = A + B·4^L lod-0 texels² (Forward+
half resolution A -1.233, B 5.181; full resolution -1.556, 5.182; Mobile -0.157, 0.440), not 2.68·2^L, which matched
only at 720p; (2) the sampler's blend between mips is not linear (§3 trap 90), so `camera_glare_fetch()` reads the two
integer lods and blends them with a closed-form weight whose best-fitting Gaussian has the requested sigma; (3)
Mobile's raster levels drift on odd sizes (§3 trap 91), corrected in the glare fetch. CameraEffects `glare[5].z`
(A/B) and `.w` (raster flag) taken, `glare[2].w` now the diffusion's base sigma; the glare block is full. Floors in the
class docs: about 4 px standard, 1.9 high quality, 2 on Mobile. Existing glare looks change by up to ~10% in size (the
user's choice). Worker: Forward+ halation within 3.2% at every height (720-2160) and radius, was -22% to +9%;
diffusion within 3.9%; flare ghosts -9% to +8% (unexplained, was -26% to +28%); WebGPU halo sigma within 1-3% of native.
Lead (merged tree): defaults 0 px against the pre-merge editor (24 captures, 3 renderers); Forward+ halation at 1080
and 2160 within 2.6% from radius 1 up (centred and nine-point sources); Mobile nine-point within 3.4%, a single
centred point up to +8% at radius 4 (sub-texel phase of the raster chain; was +15%); smoke OK apart from task 57's
then-unregenerated bindings. Lead, web (merged tree with 56-58): halo sigma within 3.3% of native at radius 4 and 1.2% at radius 16 (the high-quality radius-1 halo 8%, 8-bit quantization of a 3 px halo). Blended reads double the glare's texture reads (up to 48 per pixel for the flare), **not timed: the halation cost in the class docs (0.25 / 0.42 ms) and the wiki (0.08 / 0.26 ms) predate it and disagree; re-time and settle one pair.**

### 4.70 Custom tonemapper (October 2026) *(work task 56; survey §2.48, `pp-custom-tonemap`)*

`Environment.TONE_MAPPER_CUSTOM` with `tonemap_custom_slope / toe / shoulder / black_clip / white_clip` (Unreal Film's
parameters and defaults 0.88 / 0.55 / 0.26 / 0 / 0.04) and `RS.environment_set_tonemap_custom()`, all three renderers
and the web. An analytic curve (no Unreal code): a straight line in log10, tanh toe and shoulder, 0.18 maps to 0.18;
per channel in Rec.709, clips at 1.0 (questions `custom-tonemap-gamut`, `custom-tonemap-hdr`). Its parameters live in
the first **Environment-owned tonemap buffer**, `EnvironmentEffects` (std140, 256 bytes; header x = tonemap bits, the
rest reserved for later Environment post parameters such as an HDR grading mode): Forward+ set 3 binding 2, Mobile set
0 binding 7 plus spec constant 19 (ADRENO_BUG moved to bit 20), Compatibility 12 floats in `TonemapData`. Uploaded
before the render pass, so Mobile's subpass tonemap works. Worker: Forward+ within 0.64/255 of an independent numpy
model (13 cases, 768 samples each), web pixel-identical to native, Mobile 97-99.6% within 1/255 (its 2.0 cap limits
output to 0.86 with the defaults, documented), Compatibility checked for consistency only (its chart readback follows
no model for any tonemapper, pre-existing); existing tonemappers 0 px in 42 renders; matrix arm `tonemap_custom`
(delta 29.6). Lead (merged tree with 57): the same numbers reproduce; existing tonemappers 0 px against the pre-merge
editor in all three renderers; web identical to native on all 13 charts (lit scenes max 1/255); `tonemap_custom` passes
`--parity`. §3 trap 92 (gles3 includes, fixed).

### 4.71 Local exposure (October 2026) *(work task 57; survey §2.48, `pp-local-exposure`)*

A **Local Exposure** group on `CameraAttributes` (both kinds, off by default): Unreal's Bilateral method (highlight
contrast 0.6, shadow contrast 0.8, detail strength 1.0, middle grey bias, blurred luminance blend 0.6, kernel size 50%
of the frame width; `middle_gray`, not "gray", because codespell rewrites the docs) and two RS setters. A bilateral
grid (Chen, Paris and Durand 2007) of 16 square cells down the frame x 32 bins of 1 EV, so the result is the same at
every resolution: `RendererRD::CameraLocalExposure` (build + blur compute) and the Forward+ tonemapper samples it at
set 1 binding 3 right after exposure. CameraEffects `header.w` bit 0 and `local_exposure[2]` (the former
`reserved[0..1]`). Forward+ desktop and web only: Mobile (RGB10A2 caps at 2.0), Compatibility (no pre-tonemap post)
and XR do not apply it (class-doc notes, one-time editor warning). Worker: within p99 0.0015 EV of an independent
numpy model at 720p/1080p/1440p, 11 controls plus auto exposure and physical units within p99 0.0032 EV; edge halos
equal the model's; 12/12 defaults 0 px; WebGPU 0.17 ms at 1080p (build 0.04, blur 0.12, tonemap +0.013); matrix arm
`local_exposure` (delta 11.39). Lead (merged tree with 56): defaults 0 px against the pre-merge editor in all three
renderers, and on = off in Mobile and Compatibility; model within p99 0.0015 EV, max 0.0027 EV at all three
resolutions; WebGPU's effect (on minus off) equals native's (mean |delta| 11.899 vs 11.898 at the defaults, 35.306 vs
35.303 strong; away from edges p99 1/255). Questions `local-exposure-defaults`, `local-exposure-blend`,
`look-local-exposure`. Follow-ups, optional: a separable blur (0.12 ms → ~0.03), Exposure Fusion as a second method in
the grid's last slice. §3 trap 93.

### 4.72 `run_spec_ops.sh`'s invalid FConvert probe dropped (October 2026) *(was §2.44; work task 58)*

`spec_op_probes.py`'s `op_FConvert_f32` converted f32 to f32, which the vendored validator rejects (§3 trap 94). A valid
FConvert needs f16 or f64; WGSL has no f64 and no engine or user shader declares an f16 spec constant, so the probe is
gone, with the reason in the generator. `spec_op_check.mjs` finds Playwright from a worktree and refuses a fallback
adapter. `run_spec_ops.sh`: override path 42 pass / 6 expected, legacy path 47 pass / 1 expected (`op_SMod`), 0 unexpected.

### 4.73 Swizzled texture views audited; the driver warns when it drops one (October 2026) *(was §2.43; work task 58)*

Every non-identity swizzle that can reach `RenderingDeviceDriverWebGPU` was traced (table in
`results/58-small-web-correctness/for-tasks.md`). **RGBA4444 and RGB565 image textures failed outright on the web**
(no packed 16-bit formats in WebGPU; `texture_create()` errored), now converted to RGBA8. The RA-as-RG normal-map formats
always decompress on the web; zero/one swizzles that only restate a channel the image lacks are reset to identity on the
web; decompressed DXT1 gets alpha 255 as the swizzle did; an opaque viewport's texture no longer asks for alpha 1 on the
web (else every web game warned). `_warn_dropped_swizzle()` in `texture_create()` / `_shared()` / `_shared_from_slice()`
warns once per (view format, swizzle) for what is still dropped: a `Texture2DRD` over R8/RG8 and user `RDTextureView`
swizzles. New Forward+ arm `image_formats` (L8, LA8, RGBA4444, RGB565, R8, RG8 against RGBA8-expanded copies). The user
then answered both of the task's questions with the non-default option (Texture2DRD over R8/RG8 reported as R8/RG8 on
the web; opaque viewports write alpha 1 on the web): work task 60.

### 4.74 FSR2 accumulate and scene binding 24: the depth fallback is never read (October 2026) *(was §2.42 and §2.31's "4x4 depth placeholder"; work task 58)*

FSR2's accumulate pass declares `r_input_depth` but reads motion vectors through `LoadDilatedMotionVector()`, which never
calls `LoadInputDepth()`; SPIRV-Cross drops the variable and the blank fallback in its slot is never sampled. The FSR2
passes that do read depth get the real depth texture. New arm `fsr2_camera_move` (camera panning across the sky): native
diff 0.059. Scene set 1 binding 24 is `DEFAULT_RD_TEXTURE_DEPTH` (a 4x4 D16 placeholder, bound when no material reads
`DEPTH_TEXTURE`); on the web it is now the black float default, so `--verbose` is quiet for the scene shaders (FSR2
accumulate's unread binding still logs). Also fixed: `wgsl_precompile.py` lacked task 17's `REACTIVE_MASK_FROM_ALPHA`
define, so FSR2's depth-clip and TCR passes were converted at run time (correct, slower). Worker: matrix baked 101/101.
**Lead (final merged tree, tasks 55-58): dev_mode editor and web template 0 warnings, smoke 311/311 interface and 622/622
scan facts, Forward+ matrix 103/103 at parity, unbaked and baked.** §3 trap 94.

### 4.75 Converter smoke check is a `webgpu_tests` tier (October 2026) *(was §2.38; work task 59)*

`webgpu_notes/work/smoke.sh` and its expected-invalid list moved to `webgpu_tests/converter_smoke/run.sh` and
`expected_invalid.txt`; the old path is a two-line forwarder (the work board's prompts and task files name it). It
builds `wgsl_convert_cli`, converts every engine variant, compares interfaces and the driver's text-scan facts with the
stored references, and compiles every module in Chrome; `local_ci.sh` runs it in stage 1 (`--quick` included).
`validate_wgsl.mjs` now asserts the adapter instead of only logging it (exit 3; `WGSL_VALIDATE_ADAPTER=<vendor>/<arch>`
or `any` accepts another real adapter, never the fallback one); lead: off Linux it launches the installed Chrome on its
native backend (the Vulkan launch is unchanged on Linux), and `local_ci.sh` passes `any` unless one is named, so the tier
runs on a Mac. Verified from both paths: 311 compiled, interfaces 311/311, scan facts 622/622, 311 valid in Chrome,
~10 s. The GitHub half of the old §2.38 is §2.54.

### 4.76 Opaque viewports write alpha 1 and Texture2DRD over R8/RG8 is R8/RG8 on the web (October 2026) *(work task 60; user answers `opaque-subviewport-alpha-web`, `texture2drd-r8-web`)*

The two differences task 58's swizzle audit left (§4.73), closed the way the user picked and gated on a new driver
trait, **`RDD::API_TRAIT_TEXTURE_VIEW_SWIZZLE`** (default 1, WebGPU 0; `RD::supports_texture_view_swizzle()`, cached by
TextureStorage), not `#ifdef`; task 58's `#ifndef WEBGPU_ENABLED` around the opaque view swizzle uses it too.
(1) A `Texture2DRD` (and `TextureLayeredRD`, `Texture3DRD`) over an R8 / RG8 RD texture is described and drawn as R8 /
RG8 on the web, so `get_image()`, `texture_get_format()` and the picture agree; the swizzle warning no longer fires
for it; class-doc notes. (2) An opaque viewport's final target gets alpha 1 on the web: the tonemap pass (Forward+ flag
bit 25, Mobile's `pad` as `opaque_alpha`), the render target's clears, and a 2D canvas draw list that drew an add / sub
/ mul / disabled-blend batch ends with one alpha-only full-target draw (`CopyEffects::set_alpha_one_in_drawlist()`).
Worker: native 0 px against the pre-change editor (3 renderers, plus MSAA + HDR 2D); web vs native viewport cells
230/255 → 0 in Chrome and Firefox, Forward+ and Mobile; matrix arms 9/9 unbaked and baked. Lead (merged tree with 61):
dev_mode editor, web template_debug and template_release 0 warnings; viewport cells 0-5 web vs native max 0 in Chrome
and Firefox; the RD textures report formats 2 / 3 (R8 / RG8) on the web and 0 / 1 (L8 / LA8) natively; smoke OK;
tonemap, tonemap_custom, glow, local_exposure, fxaa, smaa, scaling_3d, msaa, image_formats 9/9 at parity.

### 4.77 Start screen download text configurable (October 2026) *(work task 61; user request)*

`html/start_button/preload_text/`: `downloading` + `downloading_text` ("Downloading..."), `progress` + `progress_text`
("Downloading {percent}%", every `{percent}` replaced, text without one shown as typed), `ready` + `ready_text`
("Ready"), `color` (`#e0e0e0`, the shells' old CSS colour). Shown only while `enabled`, `preload` and
`preload_progress` are on, each text only while its switch is. Passed as `GODOT_CONFIG.startButton.preloadText` ("" =
switched off); both default shells use `textContent` and fall back to the old wording when a key is missing; a message
switched off leaves the line empty at the same height. Worker: 34/34 browser runs (17 scenarios, Chrome and Firefox,
cross-origin iframe, webgpu-full-size shell); defaults 0 px against the previous shells in 24 comparisons; visibility
checked with task 51's addon. Lead (merged tree with 60): default, edited, no-`{percent}` and all-off pass in Chrome
and Firefox. Questions `preload-text-opacity`, `preload-text-font`. §3 trap 96. Not done: the windowed export dialog by hand.

### 4.78 Physical depth of field at the thin-lens size (October 2026) *(work task 63; camera-sim spec)*

`CameraAttributesPhysical.dof_physical_blur_size` (off by default; RS `camera_attributes_set_dof_physical_blur_size`)
makes the DOF blur the thin-lens circle, f² / (N (u − f)) · |d − u| / d, measured against the sensor height (the
desqueezed width for an anamorphic lens) and converted at render time to pixels of the buffer being blurred, in
`BokehDOF`'s compute (Forward+) and raster (Mobile) paths; Compatibility has no DOF. For opt-in cameras the 32 px gather
cap becomes `rendering/camera/depth_of_field/depth_of_field_physical_max_blur_size`, a percentage of the image height
(default 3%, upstream's 32 px at about 1080p): a visible clamp, not a hidden cost. Under a new `shape_flags` bit (push
constant layout unchanged) the Box/Hexagon gather and the half-size Very Low/Low passes are sized to the blur, fixing
upstream's dilution (§3 trap 97) for opt-in cameras only. Worker: 720p 50 mm f/1.4 focus 2.5 m wall at 5 m, model 5.47
px, measured 5.69 (circle; hexagon and box within ~5%), 1440p 10.97 vs 10.93, MFT 10.12 vs 10.09; a case modelled at 80
px clamps to 43 px at 3%; WebGPU matches native; opt-in off 0 px (10 native, 3 web); camera-sim A/B within 2% (circle).
WebGPU 1440p: Hexagon Low 0.61 ms at 3% (0.64 upstream), Circle Medium 13.9 ms (7.8 upstream). Lead (merged tree):
dev_mode editor, web debug and release 0 warnings; opt-in off 0 px against the pre-merge editor (circle, hexagon, box;
Forward+ and Mobile); opt-in on 5.69 px (Forward+) / 5.64 (Mobile) at 720p and 10.97 at 1440p against 5.47 / 10.93.
Not run (user: related tests only): the Forward+ dof arms, Firefox. `sensor_fit` not done (needs its own task).
Questions `dof-physical-max-blur`, `camera-sim-hexagon`; camera-sim hand-back in `results/63-physical-dof-blur-size/for-tasks.md`.
§3 traps 97, 98.

### 4.79 MetaHuman clothing binds match the DNA skeleton (`Root` vs `root`) (October 2026) *(work task 67; camera-sim spec)*

camera-sim logged `Skin bind #0 contains named bind 'Root'` on every load. Unreal's FBX export writes the root joint as
a `Null` named `Root`; the DNA calls it `root`; `Skeleton3D` resolves binds exactly. Harmless (0 of 13,894 clothing
vertices weighted to it; the unmatched bind already fell back to bone 0 = `root`), but noisy. The importer's own
clothing path (`include_clothing`) already matched ignoring case and never had it; it now warns only for an unmatched
bind with weighted vertices (once per bone, with the count), `print_verbose` otherwise. New scene import option
**`metahuman/bind_to_dna`** (`modules/metahuman/editor/metahuman_clothing_binds.{h,cpp}`; every scene import except
`.dna`, empty by default so nothing reimports): each skin bind is matched to the DNA skeleton (head DNA plus the body
DNA beside it) exactly, then ignoring case (renaming the bind, the scene's own bone and its animation tracks); an
unmatched unweighted bind is dropped with the bone indices remapped; an unmatched weighted one is kept and warned by
name. Worker (scratch copy of camera-sim): 1 bind renamed, mesh arrays and all 342 bind poses identical; the copied
skin in `ava.tscn` renamed the same way gives 0 `Skin bind` errors (1 before); against `head.dna` alone, 36 weighted
missing bones warned by name, 279 unweighted binds dropped, every vertex's weights unchanged. Lead (merged tree): dev_mode
editor and web template_release 0 warnings; outfits.fbx reimported with the merged editor gives the worker's skin dump
exactly; camera-sim's main scene with the renamed skin: `Skin bind` errors 1 → 0 and the four seeded screenshots 0 px
different from the original skin's. Not done: the animation-track rename on real data (the FBX's only animation has no
tracks). Question `skeleton-bind-case`; camera-sim must still re-copy or rename the skin saved in `prefabs/ava.tscn`
(steps in `results/67-metahuman-clothing-root-bind/for-tasks.md`). §3 trap 99.

### 4.80 `Color.from_temperature()` and one colour-temperature helper (October 2026) *(work task 64; camera-sim spec)*

`core/math/color_temperature.h` holds the one Krystek (1985) Planckian-locus fit; `Light3D` and the white-balance
storage call it (`camera_metering.glsl` keeps its GPU copy, commented to point at it). New
`Color.from_temperature(kelvin, normalization = TEMPERATURE_NORMALIZATION_LUMINANCE)` returns a linear colour
(1000-15000 K): `LUMINANCE` (Rec. 709 Y = 1, channels may exceed 1) or `MAX_CHANNEL` (what `Light3D` uses with physical
light units). Unit test in `tests/core/math/test_color.cpp`. **Amended 2026-10-29:** the two values are plain `Color` int constants and `normalization` an `int` in the script API (no `Color.TemperatureNormalization` enum): a builtin-type enum broke the godot-cpp build on `main` (§3 trap 112); the C++ enum stays internal. Worker: Light3D's colour bit-identical to the pre-change
editor at 1430 temperatures, renders byte-identical in all three renderers with and without physical light units;
within 2.4e-6 of camera-sim's function. C# has no `FromTemperature` (C#'s `Color` is hand-written; question
`c64-csharp`). Lead (merged tree with 65 and 66): dev_mode editor and web template_release 0 warnings; `*Color*` unit
tests 25/25; existing lights byte-identical against the pre-merge editor (9/9 cases per renderer, both light-unit
setups). Questions `c64-csharp`, `c64-enum-names`. §3 trap 100.

### 4.81 `Light3D.light_temperature_enabled`: temperature without physical light units (October 2026) *(work task 65; camera-sim spec)*

Per-light opt-in (default off): `light_temperature` tints the light with or without physical light units, normalised
to constant Rec. 709 luminance (so a temperature change never changes brightness; not clamped, light colours are linear
HDR), multiplied by `light_color`; the inspector, `get_correlated_color()`, the gizmo and LightmapGI follow it. With
physical light units, the opt-in switches that light to constant luminance (question `c65-plu-interaction`). A light
at T under white balance T matches the 6500 K light at the default within 0.1%, which is itself slightly magenta
against D65 (§3 trap 101, question `c65-neutral-reference`). Worker: opt-in off byte-identical in all three renderers,
both light-unit setups; luminance spread 2000-10000 K 0.015% Forward+, 0.042% Mobile, 0.037% Compatibility, 0.25% web.
Lead (merged tree): opt-in off byte-identical (above); luminance spread 0.015% (Forward+); WB pairs within 0.05-0.08%
of the 6500 K light. Questions `c65-*`; camera-sim hand-back in `results/65-light-temperature-without-plu/for-tasks.md`.

### 4.82 Async texture readback that says when the pixels are real (October 2026) *(work task 66; camera-sim spec)*

`Texture2D.get_image_async(callback)` and `RenderingServer.texture_2d_get_async(rid, callback)`: the callback runs once,
deferred to the main thread, with the Image (or `null` if the texture is invalid, freed first, or the read fails); the
copy is made after the frame's viewports draw, so it shows that frame, even from `_ready()`. `ViewportTexture`,
`Texture2DRD`, `ImageTexture`, `DrawableTexture2D` and `PortableCompressedTexture2D` override it. `await` is documented
through a signal. **WebGPU fix:** `texture_get_data_async` / `buffer_get_data_async` read the staging buffer when its
frame came round again whether or not `mapAsync` had finished (§3 trap 102); a new `RDD::buffer_get_readback_status()`
and an ordered queue of each frame's downloads in `RenderingDevice` hold them until mapped, with their blocks out of the
reuse ring. Docs: the web's first synchronous read of a rendered texture is `null`. New tier
`webgpu_tests/async_readback/` (native and web runners). Worker: 49/49 natively, in Chrome and in Firefox (debug and
release templates); a 1280x720 readback every frame costs 1.10 → 1.34 ms/frame CPU, no stall; synchronous reads
byte-identical natively. Lead (merged tree with 64/65): 49/49 natively, in Chrome and in Firefox (release). Note:
`RenderingDevice::_stall_for_frame()` was restructured, so the next upstream sync conflicts there. Questions
`async-readback-*`; camera-sim hand-back in `results/66-web-async-texture-readback/for-tasks.md`.

### 4.83 Camera3D monitoring histogram readable from scripts (October 2026) *(work task 62; camera-sim spec)*

`Camera3D.monitoring_histogram_draw` (default true; off = counted for scripts only, no overlay),
`monitoring_histogram_update_interval` (default 0.0 = every frame), `get_monitoring_histogram(channel)` (256 counts of
Y', R', G' or B' of the display-encoded image after tonemapping, noise reduction and sharpening, before the monitoring
overlays; total = render width x height; empty until the first readback, and always in Compatibility) and the signal
`monitoring_histogram_updated`; RS `camera_set_monitoring_histogram_readback()` and two getters that do not wait for
the render thread. One histogram buffer and readback per viewport (a second camera no longer overwrites the first).
The readback runs only once a script reads it or connects the signal (question `histogram-readback-demand`: on
demand), ignores Visible in Output, and is asynchronous (`buffer_get_data_async`, task 66's staging handling, §3 trap
102). Worker: R'/G'/B' equal a CPU count of the same frame natively and on the web, Y' within 7 of 230,400 (§3 trap
103); overlays don't change the counts; drawing off is 0 px against histogram-off; two cameras read their own scenes;
3.99-4.00 signals/s at 0.25 s; web first frames empty then data, 0 console errors; native frame time within noise;
WebGPU 0.88-1.01 ms/frame with a readback every frame against 1.12 off. Lead (merged tree with 66; work/62's own
staging guard dropped): dev_mode editor, web debug and release 0 warnings; the worker's native (3 renderers) and Chrome
suites reproduce (identical counts; only timing fields and a few overlay-image pixels differ), 0 console errors on the
web; defaults, a drawn histogram and noise reduction 0 px against the pre-merge editor in all three renderers; task 66's
tier 49/49 natively and in Chrome. Not done: the inspector by hand. The clean pre-overlay frame is work task 72.

### 4.84 Awaitable texture readback; debug warning on the web's null read (October 2026) *(work task 71; user answers on task 66)*

`var image: Image = await texture.get_image_awaitable()` and `await RenderingServer.texture_2d_get_awaitable(rid)`:
each returns a `Signal` that fires once with this frame's `Image` (or `null` if the texture is invalid or freed), its
own per call, so any number can be in flight (a RefCounted with a `completed` signal kept alive only by the read's
callback, `RenderingServer::create_image_request()`); `get_image_async(callback)` unchanged. Debug web builds print
one `WARN_PRINT` (console.warn) per texture when a synchronous `get_image()` / `texture_2d_get()` returns `null`
because the pixels are not back yet, pointing at the async methods (`RendererRD::TextureStorage::texture_2d_get()`,
compiled only into debug web builds; invalid textures keep their own errors). `webgpu_tests/async_readback/` gained 7
awaitable checks and counts the warning. Worker: 56/56 natively and in Chrome and Firefox with debug and release
templates; one warning each for 96x7 and 333x7 in debug, none in release or natively. Lead (merged tree): dev_mode
editor, web debug and release 0 warnings; 56/56 natively (0 warnings), 56/56 in Chrome and Firefox (release, 0
warnings), debug exactly the two expected warnings in both browsers. Questions `awaitable-names`,
`warn-rd-texture-get-data`; camera-sim's `read_back()` becomes one await (results/71-async-readback-followups/for-tasks.md).

### 4.85 The camera frame without the monitoring overlays (October 2026) *(work task 72; user answer `histogram-clean-frame`)*

`Camera3D.monitoring_clean_texture_enabled` (default off, inspector Monitoring group) and `get_monitoring_clean_texture()`
(a Texture2D, null while off; RS `camera_set_monitoring_clean_texture()`): while on, each frame the camera renders is
copied before the zebras, false colour, peaking and drawn histogram (and before 2D) into a per-camera internal
`CameraMonitoringCleanTexture`, read with `get_image_async()` / `get_image_awaitable()`; off frees it. Forward+,
Mobile, Compatibility (which draws zebras, peaking and false colour too) and WebGPU. +8.3 MB at 1080p while on, 0 off.
Fixed on the way: the camera-finish scratch textures lacked `CAN_COPY_FROM`. Worker: clean = overlays-off frame (0 px)
in all renderers and Chrome (debug and release), four overlay setups, NR + sharpening, same-frame enable/read/disable,
two SubViewports, resize; defaults 0 px. Lead (merged tree with 71): dev_mode editor, web debug and release 0 warnings;
native and Chrome suites 25/25 pass, 0 console errors; defaults and visible output 0 px against the pre-merge editor
in all three renderers; `await get_image_awaitable()` on the clean texture returns the 1152x648 image in all three.
Question `clean-frame-inspector`. camera-sim: Download Image becomes enable / await / disable, `make_clean_view` goes.

### 4.86 A 3D scale change keeps auto exposure, FSR 2 and TAA (October 2026) *(work task 74; dynamic resolution phase 2, user answers Q1 / Q3)*

Every `scaling_3d_scale` change (user Q1), not only dynamic ones: `RenderSceneBuffersRD::configure()` calls
`RenderBufferCustomDataRD::free_data_for_reconfigure()` instead of `free_data()`, so the Luminance buffer keeps its
adapted 1x1 value and CameraMetering its auto white balance state; Forward+ keeps the FSR 2 context while the target
size holds and, when the render size outgrows it, grows it once and copies its history (`FSR2Effect::transfer_history()`,
which depends on FSR 2's private context layout `ffx_fsr2_private.h`: a missed resource after a vendored update costs a
one-time reset); TAA's history and previous velocity are carried and resampled bilinearly (user Q3). Volumetric fog
left as today (Q4); still resetting: SSIL's last-frame buffer (carried since §4.94), FSR 2 on a target size change, MetalFX temporal.
Worker (HDR float captures, scale 1.0 ↔ 0.6): auto exposure flash +285% → 0.2% natively, +396-418% → ≤ 0.1% in
Chrome; FSR 2 pulse 0.0080 → 0.0010 down, 0.0079 → 0.0029 up; TAA 0.0044 → 0.0005; no change 12/12 frames identical
in 10 configs; matrix arms taa, scaling_3d, fsr2, auto_exposure pass `--parity`. Lead (merged tree): dev_mode editor
and web template_release 0 warnings; the bench reproduces (exposure +284.7% → 0.2%, FSR 2 0.0080 → 0.0010 and
0.0079 → 0.0029, TAA 0.0039 → 0.0021; Mobile never flashed); no-change runs identical before and after (Forward+ FSR 2,
Forward+ auto exposure, Mobile). Web readback problems hit while measuring (pending-map errors, 11x-dark float
readback) are work task 76. Questions `fsr2-context-sizing`, `ssil-scale-change`.

### 4.87 Start screen download line: full opacity, font family and size (October 2026) *(work task 69; user answers on task 61)*

The download line under the Start button is drawn at full opacity, so `preload_text/color` shows exactly as picked;
its default is `#c4c4c4`, what `#e0e0e0` at 85% gave over the default boot splash (`#242424`), and the shadow's alpha
0.6 → 0.51 (the old opacity faded it too). The shells keep `opacity: 0.999` only to keep Chrome's greyscale text
antialiasing (fully opaque text gets colour fringes of up to 75 levels; `will-change` moved the text). New
`preload_text/font_family` (the shells' Noto Sans list) and `font_size` (CSS px, default 14.4 = the old 0.9rem), shown
while `preload_progress` is on, in `GODOT_CONFIG.startButton.preloadText`, both default shells, `config.js` and the
class docs. The default line is not pixel-identical to the old one: up to 5 levels on 200-600 glyph-edge pixels in
Chrome, 2 in Firefox (antialiasing depends on the text colour; question `preload-text-near-identical`). Worker: 22/22
runs (11 scenarios, Chrome and Firefox); chosen colours appear exactly; DejaVu Serif 32 px applies in both shells and an
iframe. Lead (merged tree with 76): dev_mode editor, web debug and release 0 warnings; default, old-colour and styled
start screens pass in Chrome and Firefox. Questions `preload-text-*`.

### 4.88 WebGPU async readback under load (October 2026) *(work task 76; found by task 74)*

Both bugs task 74 hit had one cause (§3 trap 104): WebGPU's 16 MB staging cap also applied to downloads, so a
1920x1080 RGBA16F read (73 blocks of 256 KB against a 64-block ring) made `texture_get_data_async()` /
`buffer_get_data_async()` flush and stall mid-request, losing the regions copied before the flush (the 11x-dark float
readback) and leaving mapping blocks in the ring (the "used in submit while pending map" errors, then a failed map and
a stopped main loop). Task 62's dropped guard (§4.83) would not have fixed it. Fix (`servers/rendering/rendering_device.*`):
an async download never flushes for room (`_download_staging_overflow_block()` takes a block past the limit), the
download ring keeps the project's `max_size_mb` (128 MB; the driver cap applies to uploads only; 600 per-frame reads
17.8 s → 4.6 s in Chrome), and a guard on the `STALL_PREVIOUS` path. `webgpu_tests/async_readback/` gained four `load_*`
checks (600 frames of 1080p HDR reads, bursts of 4, luminance against native 0.27155, a float probe above 1) and fails
on WebGPU validation messages. Worker: 60/60 natively and in Chrome and Firefox with both templates, 0 validation
messages, web luminance 0.271551. Lead (merged tree with 69): 60/60 natively, in Chrome and Firefox, debug and release,
0 validation messages. Question `web-download-staging-cap` (keep 128 MB).

### 4.89 GPU time on WebGPU (October 2026) *(work task 73; dynamic resolution phase 1)*

`drivers/webgpu/` only (plus a web note in `RenderingServer.xml`): a timestamp is the end-of-pass write of an empty
compute pass's `timestampWrites`, replacing the Chrome-only `writeTimestamp()`; its beginning-of-pass write goes to one
spare query (emdawnwebgpu passes an "unset" index as 4294967295, a validation error). Each frame slot reads back
through a ring of 4 buffers; a buffer whose read is pending is never touched, and a full ring drops that frame's
timestamps rather than waiting, so results are a few frames old; results are returned only when their count matches the
frame's (else zeros). `engine.js` already requested `timestamp-query`. `viewport_get_measured_render_time_gpu()` and
`--gpu-profile` / the Visual Profiler's GPU times now work on the web; without `timestamp-query`, 0 and no errors.
Worker (release template, task 68's bench, scales 1.0-0.5): Chrome -1.2% to +0.1% against a page timestamp hook,
Firefox -0.8% to -2.4%; frame time with measurement on = off. Lead (merged tree): Chrome 0.985-1.009 and Firefox
0.970-1.000 of the hook at every scale, 0 errors; withheld `timestamp-query` reads 0.00 with 0 errors in both. Risks:
two measured viewports swapping draw order with the same count could pair names with the previous layout's values for
a few frames; how often a full ring drops a frame was not measured.

### 4.90 Physical DOF: 6% default, legacy gather option (October 2026) *(work task 70; user answers on task 63)*

`rendering/camera/depth_of_field/depth_of_field_physical_max_blur_size` defaults to 6% (was 3%; only cameras with
`dof_physical_blur_size` use it). New `CameraAttributesPhysical.dof_legacy_gather` (default off, shown only with
`dof_physical_blur_size`; RS `camera_attributes_set_dof_legacy_gather`): the lens-sized blur drawn through upstream's
gather (fixed 32 px reach, the diluted Box/Hexagon of §3 trap 97), for projects tuned through it; documented as not
physically correct. No shader, binding or push-constant change. WebGPU 1440p, upstream / 3% / 6%: Hexagon Low 0.54 /
0.35 / 0.42 ms, Hexagon High 1.42 / 1.50 / 1.54, **Circle Medium 3.97 / 7.83 / 34.74 ms** (cost grows with the square
of the reach; the docs say so; task 63's missing Circle number was `gpu_time.mjs`'s 60 s round timing out, not a hang).
At 6% Box/Hexagon spread their samples twice as far, so Very Low draws a blur under ~1% of the image height almost
sharp (documented). Worker: opt-in off 14/14 native and 4/4 web 0 px; a 200 mm f/2.8 1440p case (model 80.4 px) reads
79.5 / 80.0 px at 6% (42.8 at 3%); legacy = the pre-change upstream path at the same size, 20/20 native and 4/4 web.
Lead (merged tree with 73): dev_mode editor and web template_release 0 warnings; opt-in off 14/14 identical against the
pre-merge editor (Forward+, Mobile); legacy gather identical to the upstream path in all 20 cases (Hexagon at every
quality, Box, Circle, near field, 1440p, a 200 mm lens). Questions `dof-circle-6pct`, `dof-very-low-6pct`. The wiki's
"currently 3%" needs updating.

### 4.91 Dynamic 3D resolution (October 2026) *(work task 75; dynamic resolution phases 3-4; design §4.68's task 68)*

The controller in `RendererViewport`, off by default, on the `Viewport` / `RenderingServer` API with a signal and the
`rendering/scaling_3d/dynamic*` project settings (root viewport only, never in the editor; a SubViewport sets its own).
With GPU time (native timestamps, task 73's on the web): the `a + b·scale²` cost model with the fixed part estimated,
a 0.80-0.95 hysteresis band, and `CPU_LIMITED` instead of lowering the scale when the GPU has room. Without it: frame
time, verified steps down, failed step-ups remembered with growing back-off (10, 20, 40 ... 120 s), the submit-to-done
queue depth on WebGPU skipping the CPU-bound probe when clear (user Q6), one viewport at a time, largest first (Q5).
Target in fps (Q7), max scale above 1.0 allowed (Q8), the opt-in `scaling_3d_dynamic_remember` keyed by renderer + GPU
+ viewport path in `user://` (Q9), FSR 2's context created at the dynamic max, FSR 1 on WebGPU warns and uses Bilinear
(Q2); fixed 0.05 steps. Worker: GPU-bound scene 0 changes/min settled natively, in Chrome and in Firefox, back to 1.0
within 1.5-1.6 s of a load drop; CPU-bound stays at 1.0 `CPU_LIMITED`; camera-sim (controller on its SubViewport) now
~6 ms frames, `STABLE` at 1.0; the fallback with `timestamp-query` withheld 0 changes/min settled (Firefox settles at
0.65 vs 0.80 because of vsync quantization, documented); off bit-identical 9/9 and perf_guard 4/4; no FSR 2 pulse
around a controller change; remember round-trips natively and across a web reload. Lead (merged tree): dev_mode editor
and web template_release 0 warnings; off identical to the pre-merge editor 9/9; CPU-bound natively `CPU_LIMITED`, 0
changes; on the web, Chrome settled at 0.80 within 4.6 s and returned to 1.0 within 1.4 s of the load drop, Firefox
settled at 0.80 after early adjusting (to 9.8 s) and returned to 1.0, 0 changes/min while settled in both, Chrome
CPU-bound `CPU_LIMITED` with 0 changes. Under Xvfb the GPU-bound case held the minimum scale (§3 trap 106). Questions
`dynres-remember-key`, `dynres-step-size`, `dynres-fallback-backoff`; camera-sim adoption note in
`results/75-dynamic-resolution-controller/for-tasks.md`.

### 4.92 RenderingDevice synchronous readback warning on the web (October 2026) *(work task 77; user answer `warn-rd-texture-get-data`)*

Debug web builds print one `WARN_PRINT` (console.warn) per texture or buffer when a script's synchronous
`RenderingDevice.texture_get_data()` returns an empty array or `buffer_get_data()` returns zeros because the web's
asynchronous readback has not arrived yet, pointing at `texture_get_data_async()` / `buffer_get_data_async()` /
`get_image_awaitable()`. Only the script bindings warn (`_texture_get_data_bind()` / `_buffer_get_data_bind()`, which
read an optional `r_not_ready` out-parameter of the C++ methods), so engine reads such as `texture_2d_get()` (task 71's
own warning, §4.84) never double up; invalid resources keep their own errors; release and native only forward.
`webgpu_tests/async_readback/` gained 8 checks (sync RD reads return the data natively) and counts the four expected
warnings. Merged `896940581f`; lead on the merged tree: editor (dev_mode), web template_debug and template_release 0
warnings; 68/68 natively and in Chrome and Firefox with debug and release templates; debug exactly the four warnings
(41x5, 17x3, 100 B, 52 B), release and native none. Question `web-buffer-get-data-empty` (keep zeros or return empty)
on the board; §3 trap 107.

### 4.93 Physical DOF: Circle reach 3% (October 2026) *(work task 79; user answer `dof-circle-6pct`)*

With `CameraAttributesPhysical.dof_physical_blur_size`, the Circle shape and custom apertures (`aperture_enabled`,
drawn by the circular gather) reach at most **3%** of the image height, while Box and Hexagon keep
`depth_of_field_physical_max_blur_size` (6% default, §4.90). A **fixed cap**, `min(setting, 3%)`, not half the setting:
the circle's cost is the square of its absolute reach, so a fixed cap pins it whatever the setting, while half the
setting would grow it again whenever a project raises the setting for Box/Hexagon; a setting under 3% still lowers it.
`BokehDOF::_physical_circle_reach()` (`PHYSICAL_CIRCLE_MAX_BLUR_PERCENT`), applied in the compute (Forward+) and raster
(Mobile) paths after the shape is resolved; `dof_legacy_gather` keeps its fixed 32 px. No shader, binding or
push-constant change. WebGPU 1440p (worker, `gpu_time.mjs`): Circle Medium 34.74 → 7.85 ms, custom aperture 8.38 ms.
Merged `eecd0e08e8`; lead on the merged tree against the pre-merge editor: editor (dev_mode) and web template_release
0 warnings; 200 mm f/2.8 at 1440p, Circle Medium radius 79.53 → **42.76** px (Forward+) and 79.99 → 43.06 (Mobile),
equal to the pre-merge editor at maxblur 3; custom 6-blade aperture 72.32 → 42.76; Box, Hexagon Very Low/Medium,
Circle at maxblur 2 and 3, legacy Circle and Hexagon unchanged (maxdiff 0, both renderers); defaults and opt-in off
14/14 maxdiff 0. Wiki Camera Bokeh and Glare updated. §3 trap 108.

### 4.94 A 3D scale change keeps SSIL's and SSR's last frame (October 2026) *(work task 78; user answer `ssil-scale-change`)*

`RenderSceneBuffersRD::configure()` also carries `rb_sslf/last_frame` (the previous frame's colour that SSIL and SSR
sample, with SSIL's 6 mips), and `SSEffects::allocate_last_frame_buffer()` resamples it bilinearly into the new size
(`copy_to_fb_rect()`, as TAA's history in §4.86) and rebuilds the mip chain, instead of clearing it to black. The
texture gets `COLOR_ATTACHMENT` only when it is resampled, so a viewport that never reconfigures is unchanged; a carried
frame that SSIL/SSR no longer want is freed on the next frame (`free_carried_textures(RB_SCOPE_SSLF)`). SSR alone
benefits too (same buffer). `_carry_texture()` names it by string (`"rb_sslf"` / `"last_frame"`): renaming
`RB_SCOPE_SSLF` / `RB_LAST_FRAME` must update it, or the one-frame reset silently returns. Merged `d10c65a1a3`; lead on
the merged tree against the pre-merge editor (task 74's bench, HDR float, Xvfb, `--fixed-fps 60`): with SSIL the change
frame's difference drops 0.00389 → 0.00372, exactly the bare resolution change (SSIL and SSR off: 0.00372), and the
next frame's 0.00038 is gone (both directions); SSIL + SSR 0.00400/0.00055 → 0.00372/0; SSR alone 0.00380/0.00018 →
0.00372/0; TAA and FSR 2 within their noise. No-change renders identical, 7 configs 12/12 frames, and the new build
twice; matrix `--parity` `ssil` (delta 1.744, native 0.005) and `scaling_3d` (1.388, 0.002) PASS. Editor (dev_mode),
web template_debug and template_release 0 warnings.

### 4.95 Dynamic resolution: remember per window mode, the step exposed (October 2026) *(work task 80; user answers `dynres-remember-key`, `dynres-step-size`, `dynres-remember-subviewport-mode`)*

`scaling_3d_dynamic_remember` keys `user://scaling_3d_dynamic.cfg` by `<viewport path>@<window mode>` within the
renderer + GPU section: windowed (also maximised), fullscreen, exclusive fullscreen, taken from the window on the
display that shows the viewport (a SubViewport in an embedded Window uses the real window: user answer, the default).
A task 75 key without the mode seeds the first mode that loads, once, and is rewritten; a mode change while running
loads that mode's scale (the mode is asked of the display server only when the window's size changed, or every 30
polls). The step is exposed as `Viewport.scaling_3d_dynamic_step`, `RenderingServer.viewport_set_scaling_3d_dynamic_step`
and `rendering/scaling_3d/dynamic_step` (default 0.05, 0.01-0.25), used by both the GPU-time and frame-time paths.
Merged `595ce19103`; lead on the merged tree: editor (dev_mode), web template_debug and template_release 0 warnings;
off identical to the pre-merge editor 9/9; steps 0.05 / 0.10 / 0.25 climb in exactly those increments (Xvfb); Chrome
defaults as task 75 (0.80 at 4.4 s, 0 changes/min while settled, back to 1.0 within 1.4 s of the load drop; CPU-bound
`CPU_LIMITED` 94%, 0 changes), back to 1.0 in 4 / 2 / 1 changes at steps 0.05 / 0.10 / 0.20; remember across four
loads in one profile: windowed 0.70 and fullscreen 0.60 saved and restored separately, the fullscreen scale picked up
when the canvas went fullscreen, 0 console errors. Not run: Firefox, `timestamp-query` withheld, the real-display
native remember runs (the worker ran them: windowed 0.70 / fullscreen 0.60, a switch loads 0.60, an old `/root=0.65`
moved to windowed only). §3 trap 109.

### 4.96 Web: a first synchronous buffer_get_data() returns an empty array, not zeros (October 2026) *(work task 81; user answer `web-buffer-get-data-empty`)*

`RenderingDevice::buffer_get_data()` on the web returns an empty array (and sets `r_not_ready`) while WebGPU's
asynchronous map is pending, like `texture_get_data()`, instead of falling through to the generic staging copy, which
stalled every frame in flight (`_flush_and_stall_for_all_frames()`) and then mapped a buffer that cannot be mapped
synchronously, returning zeros. Native keeps the staging path untouched (`#else`); task 77's debug warning now says
"an empty array". Every engine caller was audited (table in `results/81-web-buffer-get-data-empty/SUMMARY.md`):
`MeshStorage::mesh_get_surface()` is all-or-nothing (any array not ready → all empty; its vertex-padding trim no longer
resizes an empty array to -4); `mesh_surface_get_arrays()` returns an empty array quietly on the web with a debug
`WARN_PRINT_ONCE`; the soft body handler starts from zeros of the right size (an empty buffer would have been written
out of bounds); the three MultiMesh readbacks (AABB rebuild, make-local cache, `multimesh_get_buffer`) check the size
(two were out-of-bounds reads); `particles_get_current_aabb()` returns an empty AABB quietly. Scripts on the web now
get empty (was zeros) on a first `surface_get_arrays()` of an ArrayMesh/ImmediateMesh, `MultiMesh.buffer` and
`capture_aabb()`. Merged `0a4cb88acd`; lead on the merged tree: editor (dev_mode), web template_debug and
template_release 0 warnings; `async_readback` 74/74 natively and in Chrome and Firefox with debug and release
templates; debug exactly 2 get_image + 4 RD + 1 mesh-arrays warnings, release and native none. Not covered by a test
on the web: the soft body and MultiMesh guards (read by the worker). Found on the way: §2.55 (MultiMesh per-instance
edit after `multimesh_set_buffer()` loses the other instances on the web, pre-existing). §3 trap 110.

### 4.97 audio_parity's timing checks hold however late a timer fires (October 2026) *(work task 82; GitHub CI run 40782794737)*

GitHub CI failed the scene smoketest's `audio_parity` in Chrome: its timers fired ~1 s late on a software-rendering
runner, and `_position_after()` in `webgpu_tests/web_audio/fixture_project/main.gd` corrected a reading by subtracting
the overshoot from a position that had already clamped (0.4 s non-looping sound) or wrapped (0.1-0.3 s loops), so nine
position checks went negative (`b82368e42e` had fixed the same flaw for two other checks only). Reproduced with bundled
Chromium on the fallback adapter as CI launches it, pinned to two cores. Now every position is compared with a model of
`AudioServer`'s playback (`_model_position()`: WAV forward / ping-pong / backward loops, the Ogg/MP3 loop back to
`loop_offset`, pitch, start offset; a non-looping stream that has ended fails explicitly) at the time that actually
passed on the **audio clock** (a silent 8 s, 44.1 kHz reference sound started with each measured one: Chrome's fake
audio output under CPU starvation fell ~50 ms behind the wall clock in 0.8 s), minus each sound's measured start lag.
Non-looping positions play an 8 s sound; looped checks start copies across the loop period, because a late read picks
the phase it verifies; `player_2d_playing` / `polyphonic_playing` became finish times. Each check logs `<check>_late`
and `<check>_error`. Worker: CI-like Chrome 8/8 (timers up to 1.08 s late, error ≤ 3 ms of 30 allowed), one core 4/4
(~1.9 s late), CI-like Firefox 8/8, real-GPU Chrome and Firefox 8/8; four deliberate breaks of the web position mapping
(wrap clamped, pitch ignored, ping-pong return unmapped, backward +50 ms) each failed every run. Merged `b872c2606b`;
lead on the merged tree: CI-like Chrome (two cores) 2/2 PASS with timers up to 0.71 s late and error ≤ 3 ms, real-GPU
Chrome PASS. Found: §2.56 (native MP3 ~50 ms short). `generator_no_skips` fails in a *threaded* export starved to two
cores (before this too; CI exports only nothreads). Whether CI's frames got slower since `508f4ed3b2` was not measured
(local lateness stayed below CI's); the next CI log carries `_late` values. §3 trap 111.

### 4.98 Phase 18: Godot 4.8 beta upstream sync (October 2026) *(work task 90, user request via camera-sim)*

`webgpu-4.8` + upstream master `7be59b463a4798834d72d6d0a2942ddd01d920ee` (2026-10-29, `version.py` `status = "beta"`,
so builds now say **4.8.beta**: templates install to `export_templates/4.8.beta/`, `build-linux.sh` writes
`builds/4.8.beta/`): 603 commits, 1,134 files, 15 conflicts, plain merge on `sync/4.8-beta` (merge `63e989166c`).
- **Resolutions.** Web audio (`library_godot_audio.js`, `audio_driver_web.cpp`, the position worklet): ours; upstream's
  fb7c356152 is the final version of the PR cherry-picked as 16a69c7728 before §4.30's rewrite, whose later fixes the
  rewrite already covers. `detect.py`: ours; upstream's 6.0.12 minimum for dlink+threads also accepts this fork's patched
  6.0.9 (§2.63). `SCsub`: upstream's duplicate MODULARIZE dropped. `engine.js`: upstream's `@export` annotations
  (`prefetch` gets one); `config.js`: ours, because upstream's `Object.keys(cfg)` loop needs `@export` on every key and
  ours have none (closure would rename them and drop e.g. `preinitializedWebGPUDevice`). Forward+: upstream's
  post-transparent resolve skip (d6b16e695b) also resolves depth for the shutter motion blur and light shafts, velocity
  for the motion blur. `gi.cpp`: per-view slices with our uint fallback. Metering with `get_internal_texture(0)`.
  `get_shader_spirv_version(ShaderStage)` in the WebGPU container and `shader_rd.cpp`'s dump check.
- **Found by the tests.** Upstream's two new `.gd`-only checks in `resolve_class_inheritance` (66718544bf) broke `.gd`
  extending `.gdb` -> `is_gdscript_path()` (273ba99397). The Forward+ fixture assigned the removed
  `shadow_contact_shadows_opacity` (f2b24fac07): every native parity arm failed (trap 113, 498f3ff189).
  `shadow_blur`'s threshold recalibrated after upstream's acne fix (0697a5b6c5, 654116a275). Two test harnesses launched
  headless or bundled Chromium, broken by Chrome 156.0.8078.79 (a312bbdaad).
- **Verified** (all from this branch's own builds): compile gate with `dev_mode=yes` (`scons -k`, every error in one
  pass); WGSL precompile 311/311; unit tests (all but `[IP] resolve_hostname`, which fails on this machine because
  `/etc/hosts` maps `::1` to `ip6-localhost`); braced GDScript `--quick`; `local_ci.sh` stages 0-2 (converter smoke against
  the stored references, driver/preprocessing/spec-constant tests, web audio parity); scene smoketest Chrome and Firefox
  (22 + baked); perf guard; font and fog; **Forward+ parity on the RTX 4080, 103/103, baked 100/100** (each pre-sync
  baked delta unchanged); WebRTC 706/706 nothreads and threads; audio end to end both exports; resource lifecycle;
  screenshot comparison (Chrome); `build-linux.sh` all 11 variants (27.5 min); camera-sim natively against a pre-sync
  baseline (worst frame 0.033 mean) and on the web (Forward+, start 4.2 s, both downloads, photo 1280x720 without
  overlays, 0 errors). Real-GPU tiers ran on Xvfb (`local_ci.sh` now does by default, and passes `WEBGPU_REAL_GPU=1`).

### 4.99 Forward+ self-test accepts the NaN-containment arms (October 2026) *(work task 92, §2.64)*

`self_test_forward_plus.mjs` called the four `*_nan` arms "zero threshold": they have `minDelta: 0` because their
correct frame is unchanged, and are judged from above (`maxDelta: 0.05`, enforced by `run_forward_plus.mjs`), as the
render-info arms already were. The exemption now covers any arm with a real upper bound (`0 < maxDelta < 1`), so a
zero or huge bound still fails. Self-test PASS.

### 4.100 Web: a MultiMesh set with multimesh_set_buffer() keeps its other instances when one is edited (October 2026) *(work task 83, §2.55)*

New `RDD::API_TRAIT_BUFFER_READBACK_ASYNC` (WebGPU 1, base default 0). On such a driver MeshStorage keeps the last
`multimesh_set_buffer()` data (copy on write: no copy unless the caller changes its array) and makes the CPU cache
local from it, and recomputes a mesh change's AABB from it, instead of a GPU read that returns nothing yet. Native is
unchanged. `async_readback`'s new `multimesh_set_buffer_then_edit`: 75/75 natively and in Chrome, 0 console errors.

### 4.101 MP3: get_length() and seek() leave out the encoder delay and padding (October 2026) *(work task 84, §2.56)*

`drmp3_get_mp3_and_pcm_frame_count()` counts the LAME/Xing delay and padding that reading skips (gapless): tone.mp3
reported 0.549 s for 0.500 s of audio (ffmpeg's gapless decode agrees), so it ended and looped 49 ms early. Length is
now frames minus delay minus padding, and seek() adds the delay (dr_mp3 numbers frames from the decoded start). The
web audio fixture's Ogg/MP3 length check went from 60 ms to 2 ms; audio e2e passes natively and on the web.

### 4.102 Light3D flicker on AC mains, phase 1 (October 2026) *(work task 85, §2.57; user answer `light-flicker-label`)*

`Light3D.flicker_frequency` (Off / 50 Hz / 60 Hz / Custom mains, the lamp pulsing at twice it), `flicker_depth`,
`flicker_phase`, `flicker_custom_frequency`; `RenderingServer.light_set_flicker()`. Brightness 1 + depth cos(2 pi 2f t
+ phase) averaged in closed form over the frame's exposure (`RendererLightStorage::light_flicker_factor`;
`camera_attributes_get_exposure_time`: the physical shutter, else the angle's share of the camera or render frame),
from the engine clock; applied in RD (Forward+, Mobile) and GLES3. `webgpu_tests/camera_timing`: steady at 1/100 s
(spread 0.0), beating at 1/1000 s (0.47). Phase 2 (rolling-shutter bands) is §2.65. User look `look-light-flicker`: looks right.

### 4.103 CameraAttributes.frame_rate and frame_rate_hold (October 2026) *(work task 86, §2.58; user answer `camera-fps-hold`)*

With a camera frame rate, the shutter angle is a share of the camera's frame (180 degrees at 24 fps is 1/48 s on any
display), and an exposure time and the rolling-shutter readout are capped at one camera frame. `frame_rate_hold`
(default off, not in the editor) makes RendererViewport draw the camera's viewport only when a camera frame is due and
keep the image between; a skipped frame records the camera (`RenderingMethod::camera_record_held_frame`, camera setup
moved into `RendererSceneCull::_camera_data_for_viewport()`), so motion vectors stay one frame long and blur stays
velocity x exposure. camera_timing: a 24 fps hold changes its image 24 times in 60 frames, a free camera 59 (9/9 camera_timing checks on Forward+, Mobile, Compatibility).
User look `look-frame-rate-hold`: looks right.

### 4.104 The shutter angle is an exposure setting; Physical Speed/Angle mode (October 2026) *(work task 87, §2.59; user answer `physical-shutter-angle-mode`)*

`CameraAttributes.exposure_shutter_angle` (`motion_blur_shutter_angle` deprecated: still loads, hidden, not saved).
`CameraAttributesPhysical.exposure_shutter_mode`: Speed as before; Angle exposes for angle / 360 / frame_rate (24 fps
when 0), which sets the brightness under physical light units and the blur, and shows the speed it amounts to
read-only. camera_timing: 180 degrees at 24 fps is 1/48 s, at 50 fps 1/100 s; old scenes load.

### 4.105 Light3D.light_specular_size (October 2026) *(work task 88, §2.60; user answer `light-specular-size`; camera-sim)*

Omni and spot lights: the GGX alpha of their specular gets + size / (2 x distance) (roughness widening), through a
shader-private `light_specular_alpha_widen` set around light_compute() in light_process_omni/spot; LightData's spare
`pad[0]` is now `specular_size`. A softbox-sized key light gives a softbox-sized, unclipped catchlight on a
near-mirror, shrinking with distance; no PCSS, no NdotL wrap, diffuse unchanged; 0 is bit-identical (parity 103/103).
Forward+ and Mobile, not Compatibility. camera_timing: a 0.04-roughness sphere's highlight goes from a clipped 4 px point
to a 47 px catchlight peaking at 0.79 with a 0.6 m size (Mobile alike). User look `look-light-specular-size`: looks right.

### 4.106 AreaLight3D shadows are upstream's behaviour (October 2026) *(work task 89, §2.61)*

Minimal scene (a box before a wall, one shadowed light, native Vulkan): the area light's shadow is present but a very
soft, dotted blob with no umbra, where a spot casts a crisp one. The fork's only change to `light_process_area()` is
reading the shadow atlas through `textureLod_linear_depth()`; swapping upstream's two reads back gives the same frame
(mean 0.0002, sampling noise). So it is upstream Godot's own area shadow (PCSS-style sampling noise meant for TAA), not
the fork; no open upstream issue describes it (#119183, #120162, #120412, #120742 are closed). Off camera-sim's path
since §4.105. Not reported upstream (user answer `area-light-shadow-upstream`, 2026-10-30: don't report).
### 4.107 Emscripten 6.0.12, the pin (October 2026) *(work task 91, §2.63)*

Upstream Godot (0fd56b4b3e, PR #124321: "regression fixed upstream in 6.0.12") needs 6.0.12 for dlink+threads. What
6.0.12 changed: `exportLibrarySymbols()` skips `HEAP*` (`&& !ident.startsWith('HEAP')`), which is this fork's patch
0002 (its pinned line is gone there). 0001 (the dylink+pthread ASM_CONSTS race) is not in 6.0.12: its upstream text
is unchanged and it applies cleanly. The patch table gains `fixed_upstream_in` (0002: 6.0.12), honoured by
--status/--check/--apply, so 6.0.12 is complete with 0001 and 6.0.9 still needs both. The pin moved to 6.0.12 in
build-linux.sh, build-windows.ps1, build-macos.sh (which still said 4.0.11) and both web CI workflows.
Verified: a `dlink_enabled=yes threads=yes` template built with a scratch 6.0.12 plus 0001 (both halves in the linked
JS), the WebRTC fixture exported threaded with GDExtension support: all 9 fixtures pass in Chrome (86 assertions), no
`growMemViews` errors. `~/emsdk` moves to 6.0.12 on the next build without `--skip-install`.

### 4.108 Light flicker under a rolling shutter: per-row bands (October 2026) *(work task 93, §2.65)*

With a rolling shutter on (`camera_attributes_get_rolling_shutter_readout()` > 0), omni and spot lights that flicker
are evaluated per pixel at their row's readout time (`light_flicker_row()` in scene_forward_lights_inc.glsl, the CPU's
closed form; row time = frame time + readout x (y/H - 0.5), as the rolling shutter effect), and the CPU leaves the frame
average out of their energy; area and directional lights keep the CPU average. LightData grows one 16-byte row (pulse
frequency, depth, phase) and SceneData gains `flicker_timing` (time mod 100 s, a whole number of pulses for mains given
to 0.01 Hz, exposure, readout). Forward+ and Mobile; Compatibility keeps the frame average. camera_timing 11/11 on all
three renderers (bands: per-row range 0.83 over a 20 ms readout of a 100 Hz pulse; 0.0096 without a rolling shutter);
parity 103/103, converter smoke and its references unchanged, Chrome smoketest 23/23. User look
`look-flicker-rolling-bands`: looks right.

### 4.109 Unused features cost nothing measurable (October 2026) *(work task 94, §2.66)*

Compared, with every feature at its defaults: `6be4634c33` (2026-10-20, before MetaHuman and the camera batch),
`0354ea15e7` (SPIRV-Cross, before the features: "before" below), HEAD, and ablation builds of HEAD ("code removed":
the feature's shader code deleted). Two costs were real, both on Mali only, both now gone:

| Razr 60 (Mali-G615), ms/frame | before | HEAD | fixed | code removed |
|---|---|---|---|---|
| Tonemap passes, benchmark_postfx | 1.22 | 2.25 | 1.30 | |
| Tonemap passes, demo_3d_particles | 0.77 | 0.98 | 0.75 | |
| Particles colour pass (mean of 4) | 7.98 | 8.19 | 7.90 | 7.67 |
| Postfx main pass (mean of 3) | 3.17 | 3.38 | 3.11 | 3.10 |

- **Tonemap** (`USE_CAMERA_EFFECTS`): every mode has a twin with the camera effects; `ToneMapper::_uses_camera_effects()`
  picks it when a camera effects buffer, white balance, grain or a camera LUT is in use. 12 new WGSL modules in the
  stored references (323), the 311 existing ones unchanged.
- **Scene shaders** (`light_extras`, Forward+ `packed_1` bit 8, Mobile `packed_2` bit 2): light_specular_size and
  per-row flicker fold away unless `LightStorage::get_positional_light_extras_used()`. A scene that starts using either
  compiles new pipelines (ubershader meanwhile), as `cluster_has_area_light` does. Trap 115 has why it is not a branch.
- **Micro shadows**: an ablation changed nothing measurable, so the uniform branch stays.
- **Not ours**: benchmark_postfx's six reflection probes cost +0.5 ms (6.82 -> 7.35) with all of the above removed. That
  is upstream's 73400efabc: Mobile read the positional soft shadow sample counts from the wrong bits and took 0 penumbra
  samples, so this is correct work, not a regression.
- **RTX 4080**: nothing measurable (particles 0.42 -> 0.43 ms, lights 0.61 -> 0.60, frame_time 1.28 -> 1.28). perf_guard
  against the baseline: calls identical, writes +0.2-2 KB per frame. No opt-in feature's pass runs in a default-settings
  scene, and `perf_guard/off_passes.mjs` (local_ci) now fails if one does.
- **Converter**: no reason to go back to Tint (user question). `pre-SPIR-V-Cross` vs SPIRV-Cross on the 4080: -2% to +21%,
  at most 0.07 ms; on the Razr 60: -8% to +6%, mixed.

Not done from §2.66's method: the ramp benchmark, Firefox, and per-feature shader sizes. MetaHuman, Box3D and braced
GDScript got no ablation of their own: only the scene-level comparison covers them. Regressions on the final commit: camera_timing 11/11 on Forward+ and
Mobile, converter smoke, Chrome smoketest 23/23, off_passes, perf_guard, parity 103/103.

### 4.110 Emscripten patch 0002 retired (October 2026) *(work task 95, from §4.107)*

Emscripten 6.0.12 has 0002's fix (`exportLibrarySymbols()` skips `HEAP*`), so with `~/emsdk` moved to the pin the patch
and its table entry are gone, and `platform/web/detect.py` now refuses dlink+threads below 6.0.12 outright, as upstream
does, instead of accepting an older patched toolchain. 0001 stayed because the code it changes is the same in 6.0.12,
which §4.111 then showed is not evidence that it is needed.
`fixed_upstream_in` stays in `emsdk_patch.py` for the next patch that reaches upstream before it can be dropped.
Verified on `~/emsdk` 6.0.12 with 0001 alone: `build-linux.sh` clean (24 min, ccache), both halves of 0001 in the linked
JS, Chrome smoketest 23/23, WebRTC 353 assertions across nothreads, threads and dlink, and threads + GDExtension 86
assertions. No tier loaded that last combination at the time; §4.111 adds one.

### 4.111 WebRTC `threads_dlink` variant, and 0001 is not needed on 6.0.12 here (October 2026) *(work task 96)*

webrtc_parity's `threads` export uses the non-dlink template and its `dlink` the nothreads one, and local_ci only
compiled the threaded dlink template, so nothing booted a side module on pthread workers. New: preset
`WebGPU-Threads-Dlink`, `exports/loopback_threads_dlink`, `RTC_VARIANTS=threads_dlink`, a local_ci build of
`godot.web.template_release.wasm32.dlink.zip` (behind `--no-dlink`). Not in GitHub CI, which builds only the nothreads
dlink template. `run_tests.mjs` also fails on any `[pageerror]` now: before, an uncaught worker error passed if the
fixture still reached END. All variants with that check: 484 assertions, 0 failed.

Proving the variant can fail turned up the finding. Real threads + dlink export, loopback fixture, no toolchain patches:

| Toolchain | Boots | Page errors |
|---|---|---|
| 6.0.9 | 0 of 5 | `Cannot set properties of undefined`, 24 per boot; `reading 'buffer'`, 16 |
| 6.0.12 | 5 of 5, and all 9 fixtures (95 assertions) | none |

So the tier does catch the crash, and on 6.0.12 this export does not need 0001. The cause is **not known**: the linked JS
has the same order in both versions (`addEmAsm`'s `ASM_CONSTS[start]=` ~860 KB ahead of the initializer), so the hazard
is still in the text and something else changed what runs first on a worker. This fixture on a release template, with no GDExtension actually loaded (its extension is excluded by
`exclude_tags`), was not enough to retire the patch; §4.112 finished the check. The earlier "0001 is still needed" (§4.107, §4.110) rested on its pinned text being unchanged, which says
nothing about whether the bug still fires: test the behaviour.

### 4.112 Emscripten patch 0001 retired, and kept (October 2026) *(work task 97, user decision; from §4.111)*

The check §4.111 left open, on an unpatched 6.0.12: a threads + dlink export of a threaded 3D project (`--render-thread
separate`, four GDScript `Thread`s) with a real GDExtension, a C side module whose own `EM_ASM` bodies go through
`addEmAsm()` on every worker that loads it. It ran `EM_ASM` on the main thread, on a pthread at startup and on one spawned
3 s later. **10 of 10 boots passed, 5 debug and 5 release**: Chrome on the 4080, every `EM_ASM` result correct, no page
error, box on screen. The fixture was a scratch project; the alarm that stays is webrtc_parity's `threads_dlink`.

So nothing is active on 6.0.12, and `~/emsdk` is unpatched. 0001 stays in `misc/emsdk_patches/` with
`fixed_upstream_in: "6.0.12"`, the same switch 0002 used: `apply.sh` and the build helpers' calls to it stay, and do
nothing on 6.0.12. Deleting that one line brings it back (`misc/emsdk_patches/README.md`, "Retired patches"). The patch's
own rule said delete it and `apply.sh`; the user asked to keep it, because the cause of the fix is unknown and the
hazard is still in the generated JS, so a later Emscripten could bring the crash back. Not tested: Firefox, Safari.

### 4.113 Phase 19: upstream sync, Godot master 4d0d43b77d (November 2026) *(user request)*

`webgpu-4.8` + upstream master `4d0d43b77d` (2026-11-14): 273 commits since §4.98's base `7be59b463a`, 448 files, 4
conflicts, plain merge on `sync/2026-11-16` (merge `530187d93c`). `version.py` stays `status = "beta"`, so no template
folder moves this time. `misc/scripts/upstream_sync_report.py` predicted all four conflicts and the one driver-interface
change, and found nothing else: no new `.gd`-only checks in `modules/gdscript`, and the two script APIs upstream unbound
(`_reparent_nodes_to_paths_with_name`, `_restore_nodes_transform_and_name`) are used by neither the fixtures nor
camera-sim, which is trap 113's whole failure mode.
- **Resolutions.** `.pre-commit-config.yaml`: both sides (upstream's `scons==4.11.1` mypy pin, the fork's
  `webgpu_notes/work/` exclude). `de.po`: upstream's, the fork's side being only an older upstream Weblate sync.
  `library_godot_audio.js`: ours. Upstream's one commit in range (4947adf2af) shares a stream's `AudioBuffer` across
  playbacks instead of copying per play, which §4.30's rewrite already does (`createStream()` builds one buffer,
  `createSource()` assigns `stream.buffer`); taking upstream's would have dropped the whole rewrite. `thirdparty/README.md`:
  both, **with a renumber**: upstream's new `0004-remove-unused-srv-binding` and `0005-missing-force16-includes` took the
  numbers the fork's own FSR 2 patches held, so `webgpu-no-image-atomics` is now `0006` and
  `godot-reactive-mask-from-alpha` `0007`. Upstream also deleted `ffx_fsr2_force16_{begin,end}.h`; nothing here referenced them.
- **Two fixes the sync forced.** `RenderingDeviceDriver` gained a pure virtual, `texture_get_nearest_supported_samples()`:
  the WebGPU driver answers it from `_clamp_sample_count()`, already its single policy (1 or 4, 2x clamping up rather than
  off), so shared code that now asks before `texture_create()` gets the count that call would use. And upstream's doctest
  2.5.3 (b2e7d293d4) takes `__LINE__` over `__COUNTER__` for its anonymous registration symbols on clang 22+: with every
  module test header in one translation unit through `modules_tests.gen.h`, the 16 pairs of `TEST_CASE`s that share a line
  number each declare `DOCTEST_ANON_VAR_<line>` twice, so **every web template with `tests=yes` failed to compile** while
  the GCC editor stayed green. `tests/test_macros.h` pins `DOCTEST_COUNTER` to `__COUNTER__` (trap 116).
- **Verified**, all from this branch's own builds: compile gate `dev_mode=yes` (wgsl_cli, editor, both nothreads web
  templates); WGSL precompile 323/323; converter smoke against the stored references. Interfaces 323/323 identical, text
  scans 646/646, Chrome 323 modules 0 invalid on the 4080, so upstream's six engine `.glsl` changes moved no binding;
  shader corpus 14/14; driver 379; preprocessing 291; unit tests 1466/1467 (`[IP] resolve_hostname` again, this machine's
  `/etc/hosts`, as in §4.98); `local_ci.sh --dev-mode --no-safari` 33 passed, 2 failed, 2 skipped, **both failures
  environment, each re-verified**: Forward+ `compositor_effect` timed out waiting for READY under load but passes 3/3 in
  isolation with an identical delta (20.954) and the full matrix passed 100/100 on a quieter run, and the Firefox fog
  check failed on an Xvfb non-render that slipped its byte-exact uniform guard, where the real display gives a clear PASS
  (p99 |laplacian| 3.07 against a limit of 10, flat 49.1% against 70%). Forward+ `--parity` against native Vulkan passed.
- **Not run**: playbook step 8. A full `build-linux.sh` in the worktree and camera-sim native and web against it. The
  sync went to `webgpu-4.8` and on to `main` on the user's instruction without it.

### 4.114 Box3D two-sided trimeshes (December 2026) *(work task 99, from §2.34's spatial-audio ray bench)*

`ConcavePolygonShape3D.backface_collision` was ignored on Box3D: its triangle meshes are one-sided, so rays cast
from inside a closed room passed through the walls (the task 98 ray bench hit 100869 of 200k rays, Jolt and
GodotPhysics3D all of them), and bodies inside such a room fell out. Now a shape with the flag on gets a second Box3D
mesh shape built from the same triangles with `clockWiseWinding` flipped (`Box3DMeshShape3D::_has_back_faces()`,
`shared_back_mesh`). Not one mesh holding both windings: every edge would then be shared by four triangles, which
`b3IdentifyEdges()` leaves unflagged as non-manifold, and contacts would catch on internal edges.

`webgpu_tests/box3d_backface/run.sh` runs a closed trimesh room (identity, offset and mirrored shape transforms) on
all three engines: rays from inside 20000/20000 with the flag on and 0 with it off, as on Jolt and GodotPhysics3D; a
ball resting on the floor from behind (y −4.495; Jolt −4.514); a `CharacterBody3D` landing and stopping at the wall
at the same position as both other engines; and a ball rolling over a 60x60-quad trimesh floor moving identically
with the flag on and off (no new edge bumps). The pre-fix editor fails 5 of its 10 checks.

### 4.117 Shader bake key from the shader toolchain, not the commit (December 2026) *(user request; board task, before §2.68's updater)*

A baked shader's cache key (`ShaderRD::setup()`'s `base_sha256`, and the baker's customisation hash) mixed in
`GODOT_VERSION_HASH`, so an export template built from any other commit loaded none of the shaders its editor baked,
even when the commits between them only touched the editor: 60-100 s web loads, and a rebuild of every template for
every editor build. The commit was standing in for "whatever the bake depends on besides the shader text". That is
now listed: `servers/rendering/shader_toolchain.py` hashes glslang and the glslang module, ShaderIncludeDB, ShaderRD,
the shader containers of every driver and their reflection (`rendering_device_commons.h`, spirv-reflect, SPIRV-Cross
for Metal, Metal's device profile, the D3D12 SDK pin), the SPIR-V -> WGSL converter (the passes, the vendored
SPIRV-Cross WGSL backend, SPIRV-Tools, SPIRV-Headers, `wgsl_text_scan`, `wgsl_cli/`) and the baker
(`editor/export/shader_baker`, `editor/shader/shader_baker`), 639 files, CRLF read as LF so a Windows builder agrees.
`servers/rendering/SCsub` writes the result into `shader_toolchain.gen.cpp` as `GODOT_SHADER_TOOLCHAIN_ID`
(`"GodotShaderToolchain:" + 64 hex digits`, one string, so a template binary can be searched for it), recompiled only
when the value changes. Variant defines and general defines were already in the group hash, and material code in the
version hash, so renderer C++ that changes a define needs no listing. Per-key bytes are what matter, so what the
exporter puts in which pack (variant pruning, separate packs) does not need listing either.

The web exporter's template check (§2.68) now compares that id (`get_template_bake_match()`); a template without one
predates this and mismatches. It reads `godot.side.wasm` before `godot.wasm`: the dlink templates keep the engine in
the side module, and the commit-based check had reported every one of them as mismatched.

Verified: an editor from `102f3b5c8b` baked the Forward+ fixture and a nothreads template from `6d85e93b3c` (another
commit, the same toolchain) loaded 451 shaders from it (`run_forward_plus.mjs --baked --feature ambient_light`: PASS,
`baked 451`). The control, the same editor with the installed template from before the change: the export warns, `baked
0`, FAIL. Reformatting one line of `shader_rd.cpp` moved the id (`c8b8dfc0` -> `792202b0`), as it should. Two bakes of
the fixture are byte-identical and contain no commit hash, which is what makes `webgpu_tests/bake_key/run.sh` possible:
it bakes the fixture and fails when any cache key shared with `reference.txt` holds different bytes, i.e. when an
input is missing from the list (proved failing with one altered reference hash; STALE, exit 3, when no key is shared).
Unit tests: `*EngineUpdateLabel*` 5 cases, 53 assertions. Not done: the Linux exporter has no template
check (its templates are not zips; `get_template_bake_match()` reads a bare binary with no members given).

### 4.118 Box3D rays that start inside a convex shape (December 2026) *(board task 98, found by §2.69's ray bench)*

`intersect_ray()` on Box3D reported a ray whose origin is inside a box, sphere, capsule, cylinder or convex hull as a
hit at its origin with a zero normal, whatever `hit_from_inside` said. Box3D's hull ray cast does that for an origin
inside, and `_ray_callback()` took any hit (its context carried `hit_from_inside` but nothing read it). Godot's rule,
which Jolt and GodotPhysics3D follow, is that without `hit_from_inside` the shape is ignored and the ray finds what lies
beyond it; Box3D's own closest-hit callback ignores such an "initial overlap" too. Now a fraction-0 hit with no normal
is filtered (`return -1`) unless `hit_from_inside` is set, in which case `intersect_ray()` has already answered from an
overlap test. The separation-ray path keeps the old behaviour on purpose (a buried separation ray's full length is its
depth). In the spatial-audio bench 16608 of 200k occlusion rays started inside a box and Box3D called nearly all of
them blocked (142186 hits against Jolt's and GodotPhysics3D's 137067); now all three agree. For sound it would have
silenced every source inside its own collider.

`webgpu_tests/box3d_backface/ray_inside.gd` (in its `run.sh`) casts from the centre of each convex shape type towards a
wall, with `hit_from_inside` off and on; Box3D must print what Jolt prints. Before the fix it reported z = 0 for all
five shapes with the flag off.

## 5. References: retired docs

These were consolidated into this file on **2026-10-14** and deleted. Nothing listed here is needed
for ordinary work; recover one only to re-read a round-by-round trail this file summarises.

```bash
git log --diff-filter=D --name-only -- 'webgpu_notes/*'   # the deleting commit
git show <commit>^:webgpu_notes/HANDOFF.md                # read a file as it was
```

| retired doc | what it was for | where it went |
|---|---|---|
| `webgpu_notes/HANDOFF.md` | cold-start snapshot: verified state, build traps, corrections | §1, §2, §3 |
| `plan-of-attack.md` (repo root) | "remaining work only" list, Sept 2026 | §2 |
| `webgpu_notes/webrtc_web.md` | WebRTC parity evaluation + hardening plan, F1-F10 in full | §4.20, §2.7 |
| `webgpu_tests/TASKS.md` | test-suite coverage matrix and gaps | §1, §2.16 |
| `webgpu_notes/RESEARCH.md`, `DESIGN.md`, `INITIAL_PLAN.md`, `IMPLEMENTATION.md`, `BUILD_BLOCKERS.md` | pre-implementation research, the method-by-method API mapping, the original 2-week brief, the build-system change list | §4.1; the live versions are `CLAUDE.md`, `drivers/webgpu/README.md`, `webgpu_site/*.md` |
| `webgpu_notes/review_v3/` (16 files) | the code-review round that produced `webgpu_site/*.md` | superseded by `webgpu_site/` itself |
| `webgpu_notes/stubs/` (9 files) | a September 2026 snapshot of the driver sources | superseded by `drivers/webgpu/` |
| `naga_to_tint.md`, `naga_to_tint_debugging.md`, `naga_to_tint_commit_message.md`, `remove_rust.md` | the naga→Tint migration and why Rust had to go | §4.16 |
| `precompile_naga_spirv_to_wgsl.md`, `precompile_specialized_to_wgsl.md`, `finish_async_shader_comp.md` | build-time WGSL precompilation, `override` constants, the Tint Web Worker | §4.9, §4.21 |
| `IPC_OPTIMIZATION_SUMMARY.md`, `COMMAND_BUFFERING_WASM_TO_JS.md`, `COMMAND_STREAM_RECORDER_PERF_OPTIM.md`, `perf_optimization_may3_2026.md` | the IPC/per-draw optimisation arc and the unimplemented recorder design | §4.21 |
| `BUFFER_UNMAP_32MB_FLUSH_ROOT_CAUSE.md`, `SLOW_WINDOW_OR_TEXTURE_CREATION.md`, `batched_images_to_vram.md` | the upload/creation stall root causes | §4.21 |
| `ASYNC_WEBGPU.md` | the ASYNCIFY experiment and why it was abandoned | §4.21 |
| `STARTUP_PROFILING.md` | May 2026 startup profile | superseded by §2.4's numbers |
| `benchmark_vs_threejs.md`, `native_vs_web_benchmarks.md`, `manualy_run_benchmark_scenes.md` | benchmark results and fairness analysis | §4.21, §2.17 |
| `emsdk-upgrade.md` | the 4.0.11 → 6.0.9 upgrade plan and verification | §4.21, §2.21 |
| `FIX_2D_PLATFORMER.md`, `FIX_CONSOLE_ERRORS.md`, `FIX_PHASE7.md`, `push_constant_ring_buffer.md` | individual early fixes and the ring-buffer design | §4.1, §4.2 |
| `SYNC_4.7.3_PLAN.md` | a 4.7.3 merge that was never started | obsolete: superseded by the 4.8 sync (§4.17) |
| `PR_DESCRIPTION.md` | draft upstream PR description | §2.24 |
| `geckos_dedicated_server.md`, `geckos_backend_schedule.md` | Node dedicated-server evaluation + week-by-week schedule | §2.25 |
| `Braced GDScript (.gdb) — Implementation Plan.md` | the `.gdb` language plan | §2.26: **this one file was left on disk**: it is explicitly gitignored (`.gitignore:408`), so it is not in git history and deleting it would lose it |

**Still live, and not duplicated here**: `CLAUDE.md` (build/test commands, architecture, conventions),
`drivers/webgpu/README.md` (driver-local notes), `webgpu_tests/README.md` (how to run every tier),
`webgpu_tests/screenshot_comparison/LIVE_REPRO_METHODOLOGY.md` (how to test a reported bug against a
real project), `webgpu_tests/forward_plus/README.md` (the add-a-feature rule), `misc/emsdk_patches/`
(the toolchain patches and how to add a third), `thirdparty/README.md` (the vendored SPIRV-Cross and amd-fsr2 patches), and
`webgpu_site/{ARCHITECTURE_AND_DESIGN,TECHNICAL_REFERENCE,PERFORMANCE_AND_OPTIMIZATION,CORRECTNESS_AND_COMPATIBILITY,FAQ}.md`.
