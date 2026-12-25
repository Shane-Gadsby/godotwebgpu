// write_hitch.mjs <export dir with web/> <result.json> : task 806. One web export (autoload write_hitch.gd) in a fresh
// real-GPU headed Chrome profile (run under xvfb-run), so every run is a first visit. Records every rAF callback's cost,
// every main-thread busy stretch from 0.8 s after start to 3.5 s (a MessageChannel loop: it also sees the IndexedDB
// sync, which runs outside rAF), the IndexedDB puts, and the rAF callback after which the cache file was there.
import {createRequire} from 'module';
import {launchChrome} from '../lib/launch.mjs';
import http from 'http';
import fs from 'fs';
import path from 'path';
const B = process.env.BENCH_BASE || process.cwd();
const {chromium} = createRequire(B + '/package.json')('playwright-core');
const [,, root0, out] = process.argv;
const END_MS = Number(process.env.HITCH_MS || 3500); // how long after start the page is watched (a long write needs more)
const root = root0.replace(/\/$/, '') + '/web/';
if (!process.env.DISPLAY || process.env.DISPLAY === ':0') throw new Error('need an isolated Xvfb DISPLAY');
const childEnv = {...process.env, PULSE_SINK: 'claude_silent'};
delete childEnv.WAYLAND_DISPLAY; delete childEnv.CI;
const types = {html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png'};
const srv = http.createServer((q, r) => {
	const f = root + (q.url.split('?')[0].slice(1) || 'index.html');
	if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
	r.writeHead(200, {'content-type': types[f.split('.').pop()] || 'application/octet-stream', 'content-length': fs.statSync(f).size});
	fs.createReadStream(f).pipe(r);
}).listen(0, '127.0.0.1');
await new Promise(r => srv.on('listening', r));
const prof = fs.mkdtempSync(path.join(B, 'chrome-prof-'));
let c = null;
try {
	c = await launchChrome({pw: {chromium}, mode: 'real', userDataDir: prof, args: ['--mute-audio', '--window-size=500,300'], launchOptions: {env: childEnv, viewport: {width: 300, height: 181}}});
	const p = await c.newPage();
	const logs = []; const errs = [];
	p.on('console', m => { const t = m.text(); if (t.startsWith('HGC806') || t.includes('MSDF glyphs')) logs.push(t); else if (m.type() === 'error') errs.push(t.slice(0, 200)); });
	p.on('pageerror', e => errs.push(e.message));
	await p.addInitScript(ms => { window.__end = ms; }, END_MS);
	await p.addInitScript(() => {
		const raf = []; const gaps = []; const puts = [];
		window.__r = {raf, gaps, puts, boot: null, bootRaf: null, written: null, writtenRaf: null};
		window.__boot = () => {
			const R = window.__r; R.boot = performance.now(); R.bootRaf = raf.length - 1;
			const ch = new MessageChannel(); let last = 0;
			ch.port1.onmessage = () => { const n = performance.now(); if (last && n - last >= 2) gaps.push([last - R.boot, n - last]); last = n; if (n - R.boot < window.__end) ch.port2.postMessage(0); else R.done = true; };
			setTimeout(() => ch.port2.postMessage(0), 800);
		};
		window.__written = () => { window.__r.written = performance.now() - window.__r.boot; window.__r.writtenRaf = raf.length - 1; };
		const put = IDBObjectStore.prototype.put;
		IDBObjectStore.prototype.put = function (v, k) { const a = performance.now(); const q = put.call(this, v, k); if (String(k).includes('msdfcache')) puts.push([a - window.__r.boot, performance.now() - a]); return q; };
		const log = console.log; // a build that prints at the write (a diagnostic line starting HGC806) also gives the frame directly
		console.log = function (...m) { if (String(m[0]).startsWith('HGC806')) window.__r.printRaf = raf.length - 1; return log.apply(this, m); };
		const orig = window.requestAnimationFrame.bind(window);
		window.requestAnimationFrame = f => orig(t => { const i = raf.length; raf.push(0); const a = performance.now(); f(t); raf[i] = performance.now() - a; });
	});
	await p.goto('http://127.0.0.1:' + srv.address().port + '/');
	try { await p.waitForFunction(() => window.__r.done, null, {timeout: 120000, polling: 500}); } catch (e) { errs.push('TIMEOUT'); }
	const d = await p.evaluate(() => window.__r);
	if (process.env.HITCH_DUMP) {
		// The cache files the browser holds, and what a second visit stores (nothing, when every glyph came back).
		fs.mkdirSync(process.env.HITCH_DUMP, {recursive: true});
		const files = await p.evaluate(async () => {
			const ask = r => new Promise((ok, no) => { r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); });
			const db = await ask(indexedDB.open('/userfs'));
			const store = () => db.transaction('FILE_DATA').objectStore('FILE_DATA');
			const out = [];
			for (const k of await ask(store().getAllKeys())) {
				if (!String(k).includes('msdfcache')) continue;
				const e = await ask(store().get(k));
				const bytes = new Uint8Array(e.contents.buffer, e.contents.byteOffset, e.contents.byteLength); // (MEMFS may hand a signed view)
				let s = ''; for (let i = 0; i < bytes.length; i += 8192) s += String.fromCharCode.apply(null, bytes.subarray(i, i + 8192));
				out.push([String(k).split('/').pop(), btoa(s)]);
			}
			db.close();
			return out;
		});
		for (const [name, b64] of files) fs.writeFileSync(path.join(process.env.HITCH_DUMP, name), Buffer.from(b64, 'base64'));
		await p.reload();
		await p.waitForFunction(() => window.__r.done, null, {timeout: 120000, polling: 500});
		const again = await p.evaluate(() => window.__r);
		d.revisit = {puts: again.puts, written: again.written};
	}
	fs.writeFileSync(out, JSON.stringify({...d, logs, errs: errs.slice(0, 5)}));
} finally { if (c) await c.close().catch(() => {}); srv.close(); fs.rmSync(prof, {recursive: true, force: true}); }
