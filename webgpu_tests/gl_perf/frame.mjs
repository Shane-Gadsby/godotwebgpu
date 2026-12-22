// One export, one scene, frame time: mean frame time and main-thread busy over a window after the scene is built, uncapped,
// WebGL 2 on the real card. Prints one JSON line (also the unit ab.mjs repeats).
//   node frame.mjs --dir <site> --scene "ramps=draws&fixed_n=8000" [--settle 4000] [--measure 6000] [--size WxH] [--capped]
import { open, arg, flag, sleep, ready, threadCpu, cpuDelta } from './gl_lib.mjs';
const sumType = (a, b, t) => Object.keys(b).filter((k) => k.startsWith(t + '/')).reduce((s, k) => s + b[k] - (a[k] || 0), 0);
const DIR = arg('dir'), SCENE = arg('scene', 'ramps=draws&fixed_n=8000');
const b = await open(DIR, SCENE, { uncapped: !flag('capped'), size: arg('size', ''), extraArgs: arg('chrome-args', '').split(' ').filter(Boolean) });
const cdp = await b.page.context().newCDPSession(b.page); await cdp.send('Performance.enable');
await ready(b, +arg('settle', 4000));
const metrics = async () => Object.fromEntries((await cdp.send('Performance.getMetrics')).metrics.map((m) => [m.name, m.value]));
const c0 = threadCpu(b.browser);
const f0 = await b.page.evaluate(() => window.__frames); const m0 = await metrics();
await sleep(+arg('measure', 6000));
const c1 = threadCpu(b.browser); const m1 = await metrics(); const f1 = await b.page.evaluate(() => window.__frames);
// The main thread may run ahead of the GPU process (commands queue); a gl.finish() after the window says how far: the frame time
// is only a throughput when the drain is small next to the window.
const drain_ms = await b.page.evaluate(() => { const gl = document.querySelector('canvas').getContext('webgl2'); if (!gl) return -1; const t = performance.now(); gl.finish(); return performance.now() - t; });
const wall = m1.Timestamp - m0.Timestamp, f = Math.max(f1 - f0, 1);
console.log(JSON.stringify({ drain_ms: +drain_ms.toFixed(1), frame_ms: +(1000 * wall / f).toFixed(3), busy: +(100 * (m1.TaskDuration - m0.TaskDuration) / wall).toFixed(1), frames: f1 - f0, gpu_total: +(1000 * sumType(c0, c1, 'gpu-process') / f).toFixed(2), renderer_total: +(1000 * sumType(c0, c1, 'renderer') / f).toFixed(2), cpu_ms_per_frame: Object.fromEntries(cpuDelta(c0, c1, 4).map(([k, v]) => [k, +(1000 * v / f).toFixed(2)])) }));
await b.close();
