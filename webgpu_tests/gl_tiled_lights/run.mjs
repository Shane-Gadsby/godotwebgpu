// Loads the gl_tiled_lights export in real-GPU Chrome (WebGL 2) and screenshots each count of lights with tiled lights on.
// Also counts the draws a frame, tiled lights on and off.
// node run.mjs --dir <site> --out <dir>
import { writeFileSync, mkdirSync } from 'fs';
import { join } from 'path';
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

const init = () => {
	const counts = (window.__calls = { on: false, frames: 0, draws: 0 });
	const P = WebGL2RenderingContext.prototype;
	for (const name of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced']) {
		const o = P[name];
		P[name] = function (...a) { if (counts.on) counts.draws++; return o.apply(this, a); };
	}
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => { if (counts.on) counts.frames++; cb(t); });
};

const out = arg('out', 'gl_tiled_lights_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query) {
	const b = await open(arg('dir'), query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[TILED] ready')) && Date.now() - t0 < 90000) await sleep(250);
		await sleep(1000);
		const errors = b.logs.filter((l) => /error|PAGEERROR|warning.*GL/i.test(l));
		if (errors.length || Date.now() - t0 >= 90000) check(false, `${query}: ${errors.slice(0, 5).join(' | ') || 'not ready'}`);
		writeFileSync(join(out, query.replace(/[=&]/g, '_') + '.png'), await b.page.screenshot());
		await b.page.evaluate(() => { window.__calls.on = true; });
		await sleep(1000);
		return await b.page.evaluate(() => { window.__calls.on = false; return window.__calls.draws / window.__calls.frames; });
	} finally { await b.close(); }
}

for (const lights of [12, 16, 32, 64]) {
	const off = await load(`lights=${lights}&tiled=0`);
	const on = await load(`lights=${lights}&tiled=1`);
	check(on === off, `${lights} lights: ${on.toFixed(1)} draws a frame with tiled lights, ${off.toFixed(1)} without`);
}
process.exit(failed ? 1 : 0);
