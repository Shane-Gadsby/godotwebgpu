// Main-thread CPU profile of a WebGL 2 export's steady frame by function (wasm functions are named when the template was
// linked with --profiling-funcs: scons ... linkflags="--profiling-funcs"). Self time per function, and inclusive time
// for the functions that match --incl, in ms per frame. Frame counting as frame.mjs.
//   node cpu_profile.mjs --dir <site> --scene "ramps=draws&fixed_n=2000" [--top 40] [--incl a,b] [--measure 5000] [--json out]
import { writeFileSync } from 'fs';
import { open, arg, flag, sleep, ready } from './gl_lib.mjs';
const b = await open(arg('dir'), arg('scene', 'ramps=draws&fixed_n=2000'), { uncapped: !flag('capped'), size: arg('size', '') });
const cdp = await b.page.context().newCDPSession(b.page);
await ready(b, +arg('settle', 4000));
await cdp.send('Profiler.enable'); await cdp.send('Profiler.setSamplingInterval', { interval: 100 });
const f0 = await b.page.evaluate(() => window.__frames);
await cdp.send('Profiler.start'); await sleep(+arg('measure', 5000));
const { profile } = await cdp.send('Profiler.stop');
const frames = Math.max((await b.page.evaluate(() => window.__frames)) - f0, 1);
const nodes = new Map(profile.nodes.map((n) => [n.id, n]));
const parent = new Map(); for (const n of profile.nodes) for (const c of n.children || []) parent.set(c, n.id);
const self = new Map(), incl = new Map(); let total = 0;
const nm = (n) => { const f = nodes.get(n).callFrame; return f.functionName || `(anon ${f.url.split('/').pop()}:${f.lineNumber})`; };
profile.samples.forEach((id, i) => {
	const dt = (profile.timeDeltas[i] || 0) / 1000; total += dt;
	self.set(nm(id), (self.get(nm(id)) || 0) + dt);
	const seen = new Set();
	for (let n = id; n !== undefined; n = parent.get(n)) { const k = nm(n); if (!seen.has(k)) { seen.add(k); incl.set(k, (incl.get(k) || 0) + dt); } }
});
const pf = (ms) => (ms / frames).toFixed(3).padStart(8);
console.log(`frames ${frames}, sampled ${total.toFixed(0)} ms (${(total / frames).toFixed(2)} ms/frame)`);
console.log('--- self time, ms/frame');
for (const [k, v] of [...self.entries()].sort((a, c) => c[1] - a[1]).slice(0, +arg('top', 40))) console.log(pf(v) + '  ' + k.slice(0, 120));
const INCL = arg('incl', '').split(',').filter(Boolean);
if (INCL.length) { console.log('--- inclusive, ms/frame'); for (const [k, v] of [...incl.entries()].filter(([k]) => INCL.some((s) => k.includes(s))).sort((a, c) => c[1] - a[1]).slice(0, 40)) console.log(pf(v) + '  ' + k.slice(0, 120)); }
const out = arg('json', null); if (out) writeFileSync(out, JSON.stringify({ frames, total, self: [...self], incl: [...incl] }));
await b.close();
