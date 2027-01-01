// run.mjs <export dir> <out dir>: goes through the steps in real-GPU headed Chrome (run under xvfb-run). Writes <out>/<step>.png and
// <out>/page.json: console errors, and the value of pso_sc_packed_1 of each scene pipeline, by the step that made it.
import { createReadStream, existsSync, mkdirSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { launchBrowser } from '../lib/launch.mjs';

const [, , root, outDir] = process.argv;
mkdirSync(outDir, { recursive: true });
const types = { html: 'text/html', js: 'text/javascript', wasm: 'application/wasm', png: 'image/png' };
const srv = createServer((q, r) => {
	const f = `${root}/${q.url.split('?')[0].slice(1) || 'index.html'}`;
	if (!existsSync(f)) { r.writeHead(q.url === '/favicon.ico' ? 204 : 404); return r.end(); }
	r.writeHead(200, { 'content-type': types[f.split('.').pop()] || 'application/octet-stream' });
	createReadStream(f).pipe(r);
}).listen(0, '127.0.0.1');
await new Promise((r) => srv.on('listening', r));
const b = await launchBrowser('chrome', { mode: 'real', headless: false });
const errs = [];
try {
	const p = await b.newPage({ viewport: { width: 640, height: 360 } });
	await p.addInitScript(() => {
		window.__step = 'base'; window.__made = [];
		for (const name of ['createRenderPipelineAsync', 'createRenderPipeline']) {
			const original = GPUDevice.prototype[name];
			GPUDevice.prototype[name] = function (d) {
				if (/SceneForwardClustered/.test(d.label || '') && d.fragment) window.__made.push({ step: window.__step, label: d.label, constants: { ...d.fragment.constants } });
				return original.call(this, d);
			};
		}
	});
	let wake = null, seen = '';
	p.on('console', (m) => { const t = m.text(); if (m.type() === 'error') errs.push(t.slice(0, 300)); if (t.startsWith('STEP ')) { seen = t.slice(5).trim(); wake?.(); } });
	p.on('pageerror', (e) => errs.push(e.message.slice(0, 300)));
	const reach = async (step) => { const end = Date.now() + 40000; while (seen !== step) { if (Date.now() > end) throw new Error(`never reached ${step}`); await new Promise((r) => { wake = r; setTimeout(r, 200); }); } };
	await p.goto(`http://127.0.0.1:${srv.address().port}/index.html`);
	await reach('base');
	await p.waitForTimeout(3000);
	await p.screenshot({ path: `${outDir}/base.png` });
	for (const step of ['omni', 'spot_in_hold', 'spot_after_hold', 'decal', 'probe', 'fog']) {
		await p.evaluate((s) => { window.__step = s; }, step);
		await p.keyboard.press('Space');
		await reach(step);
		await p.waitForTimeout(step === 'spot_in_hold' ? 1000 : 2500);
		await p.screenshot({ path: `${outDir}/${step}.png` });
	}
	writeFileSync(`${outDir}/page.json`, JSON.stringify({ errs, made: await p.evaluate(() => window.__made) }, null, 1));
} finally {
	await b.close();
	srv.close();
}
