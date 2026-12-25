# WebGL train 6 fixes

## Trap: a GL call counter that wraps only the context misses multi-draws

`multiDrawElementsWEBGL` is on the `WEBGL_multi_draw` extension object, not on `WebGL2RenderingContext.prototype`. A counter that
wraps the prototype alone reports the `USE_MULTI_DRAW` shadow programs as "linked and never drawn with" (web_shader_warmup
`--expect-only-bound` after task 839), and leaves those draws out of its totals. Wrap `getExtension` too, as
`webgpu_tests/web_shader_warmup/gl_counters.js` does. `gl_perf/frame_costs/run.mjs` does not: its counts hold no multi-draws.

## Other two

- `gl_multi_draw` reported zero calls: trap 305 (unchanged frames are skipped on the web), the fixture lacked the setting.
- `frame_costs` `bufferData(uniform)` 11: the multi-draw block was uploaded once per sun split, the same 40 draws each time and
  every frame, in a different order each split (depth sort), so comparing with the last upload alone never matches. The last 16
  uploads keep their own buffers and a batch one of them holds is bound, not uploaded (7 in the fixture).
