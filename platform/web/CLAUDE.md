# Web platform

Emscripten, dlink, threads and the WebGL 2 templates: `webgpu_notes/guide/building.md`. Check engine JS changes with Closure
(`use_closure_compiler=yes`, `webgpu_notes/TASKS.md` §3 trap 138). `engine.js` asks for `maxSampledTexturesPerShaderStage` at the adapter's own maximum, which is what lets real
hardware run Forward+ rather than Forward Mobile.

## Web audio: Sample playback re-implements AudioServer

Web exports default to **Sample** playback (`audio/general/default_playback_type.web`): the engine renders each
sound once and Web Audio plays it (`GodotSampleDriver` in `platform/web/js/libs/library_godot_audio.js`, fed by
`AudioDriverWeb` in `platform/web/audio_driver_web.cpp`), bypassing `AudioServer`'s mixer, which Stream playback
(and every native platform) uses. So every behaviour of `AudioServer::_mix_step()` that a Sample sound should have
(per-channel volume vectors, volume ramps and fades over one 512-frame block, the bus routing rules, loop modes, the
3D high shelf, positions) is re-implemented in that JS, and it is tested against ports of the native code by
`webgpu_tests/web_audio/run_tests.mjs` (offline, sample for sample) and end to end by `run_e2e.mjs` / the smoketest's
`audio_parity` scene. Change either side and run both. Rules that cost time to find (`webgpu_notes/TASKS.md` §4.30,
§3 traps 32 and 34):

- Per-frame updates (3D/2D volumes, pitch, high shelf) are compared in C++ and only cross into JS when they change;
  JS knows streams and playbacks by integer handles, not ObjectID strings. Keep it that way: the JS-side skip alone
  still cost 15x more.
- The driver caches a rendered sample per stream and re-renders it when the stream emits `changed`. A new
  `AudioStream` setter that changes what plays must call `emit_changed()`, or web playback keeps the old sound.
- Sample playback cannot run bus effects or stream long files; it warns (export log; runtime, once per bus/stream).
  The ways to close those gaps are §2.32, deliberately deferred.
- Timing checks in `fixture_project/main.gd` compare with a model of `AudioServer`'s playback at the time that actually
  passed on the audio clock (a silent reference sound started with each measured one), never by subtracting a timer's
  overshoot from a position that may have wrapped or clamped: GitHub's runners fire timers ~1 s late (§4.97, trap 111).
  Natively they only run with a real audio driver (`--display-driver headless --rendering-driver dummy --audio-driver
  PulseAudio`); `--headless` picks the Dummy driver, which skips them.

## Logging

**On web, pick the severity deliberately**: `WebLogger` (`platform/web/os_web.cpp`) is what makes the distinction visible. It routes `WARN_PRINT` to the page's `onPrintWarning` callback (`console.warn` by default) and leaves every error type on stderr, which Emscripten hands to the shell's `printErr` and every shell logs with `console.error()`, wasm backtrace attached. Before that logger existed there was no warning channel at all, so a warning about behaviour that is correct by design (the first result of an asynchronous readback) read as a crash in the player's console and was reported as one. State-of-the-world messages belong at `print_verbose`, which in an export needs `--verbose` added to `GODOT_CONFIG['args']` in the HTML. See `webgpu_notes/TASKS.md` §4.28 and §3 trap 27.
