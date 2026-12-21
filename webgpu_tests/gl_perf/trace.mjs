// Chrome trace of a WebGL 2 export's steady frames: total time by slice name per process/thread (the GPU process's command
// decoder and ANGLE slices are where a draw-call-bound page spends its time). node trace.mjs --dir <site> --scene ... [--cats a,b]
import { open, arg, flag, sleep, ready } from './gl_lib.mjs';
const b = await open(arg('dir'), arg('scene', 'ramps=draws&fixed_n=2000'), { uncapped: !flag('capped') });
await ready(b, 4000);
const browser = b.browser; const bs = await browser.newBrowserCDPSession();
const cats = arg('cats', 'gpu,gpu.angle,disabled-by-default-gpu.service,disabled-by-default-gpu.angle,toplevel,viz').split(',');
await bs.send('Tracing.start', { traceConfig: { includedCategories: cats, recordMode: 'recordContinuously' }, transferMode: 'ReturnAsStream' });
await sleep(+arg('measure', 1500));
const done = new Promise((r) => bs.on('Tracing.tracingComplete', r));
await bs.send('Tracing.end'); const { stream } = await done;
let data = ''; for (;;) { const c = await bs.send('IO.read', { handle: stream }); data += c.data; if (c.eof) break; }
const ev = JSON.parse(data).traceEvents || JSON.parse(data);
const names = new Map(); const pn = new Map();
for (const e of ev) if (e.ph === 'M' && e.name === 'thread_name') names.set(e.pid + ':' + e.tid, e.args.name); else if (e.ph === 'M' && e.name === 'process_name') pn.set(e.pid, e.args.name);
const agg = new Map();
for (const e of ev) if (e.ph === 'X' && e.dur) { const k = `${pn.get(e.pid) || e.pid}/${names.get(e.pid + ':' + e.tid) || e.tid} :: ${e.name}`; const a = agg.get(k) || { n: 0, us: 0 }; a.n++; a.us += e.dur; agg.set(k, a); }
const rows = [...agg.entries()].sort((x, y) => y[1].us - x[1].us).slice(0, +arg('top', 40));
for (const [k, v] of rows) console.log((v.us / 1000).toFixed(1).padStart(9) + ' ms ' + String(v.n).padStart(8) + ' x  ' + k.slice(0, 140));
await b.close();
