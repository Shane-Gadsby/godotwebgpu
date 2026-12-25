// Loads the gl_shadows_2d export in real-GPU Chrome. Counts the WebGL calls, occluder draws and shadow atlas clears a frame
// with 8 shadowed PointLight2Ds and 500 occluders, still and with one light moving, and compares pictures drawn after a run
// of changes with pictures drawn after the same changes made before the first frame.
// node run.mjs --dir <site> --out <dir> [--counts-only]
import { writeFileSync, mkdirSync } from 'fs';
import { join } from 'path';
import { open, arg, flag, sleep } from '../gl_perf/gl_lib.mjs';

const init = () => {
	const counts = (window.__calls = { on: false, frames: 0, n: {} });
	const add = (k) => { counts.n[k] = (counts.n[k] || 0) + 1; };
	const P = WebGL2RenderingContext.prototype;
	for (const name of Object.getOwnPropertyNames(P)) {
		const d = Object.getOwnPropertyDescriptor(P, name);
		if (!d || typeof d.value !== 'function' || name === 'constructor') continue;
		const o = d.value;
		P[name] = function (...a) {
			if (counts.on) {
				add('total');
				add(name);
			}
			return o.apply(this, a);
		};
	}
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => { if (counts.on) counts.frames++; cb(t); });
};

const out = arg('out', 'gl_shadows_2d_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query, fn) {
	const b = await open(arg('dir'), query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[GLSHADOWS] ready')) && Date.now() - t0 < 90000) await sleep(250);
		await sleep(1000);
		const errors = b.logs.filter((l) => /error|PAGEERROR|warning.*GL/i.test(l));
		if (errors.length || Date.now() - t0 >= 90000) check(false, `${query}: ${errors.slice(0, 5).join(' | ') || 'not ready'}`);
		return await fn(b.page);
	} finally { await b.close(); }
}

const count = (query) => load(query, async (page) => {
	await page.evaluate(() => { window.__calls.on = true; });
	await sleep(1500);
	const c = await page.evaluate(() => { window.__calls.on = false; return window.__calls; });
	check(c.frames >= 10, `${query || 'still'}: ${c.frames} frames counted`);
	return Object.fromEntries(Object.entries(c.n).map(([k, v]) => [k, v / c.frames]));
});

const all = {};
for (const [name, query] of [['still', ''], ['moving', 'move=1']]) {
	const c = all[name] = await count(query);
	console.log(`${name}: a frame: ${c.total.toFixed(0)} GL calls, ${(c.drawElements || 0).toFixed(1)} occluder draws, ${(c.clear || 0).toFixed(2)} clears`);
}
check((all.still.drawElements || 0) === 0, `still: ${(all.still.drawElements || 0).toFixed(1)} occluder draws a frame (none)`);
const moved = all.moving.drawElements || 0;
check(moved > 0 && moved <= 150, `moving: ${moved.toFixed(1)} occluder draws a frame (the one light's own occluders)`);
writeFileSync(join(out, 'counts.json'), JSON.stringify(all, null, 1));

if (!flag('counts-only')) {
	const shot = async (query, name) => load(query, async (page) => {
		const png = await page.screenshot();
		writeFileSync(join(out, name + '.png'), png);
		return png.toString('base64');
	});
	for (const k of [0, 3, 6, 9, 12, 14, 16]) {
		const incremental = await shot(`cases=1&at=${k}`, `at_${k}`);
		const fresh = await shot(`cases=1&fresh=${k}`, `fresh_${k}`);
		check(incremental === fresh, `change ${k}: the same picture as when the changes came before the first frame`);
	}
}
process.exit(failed ? 1 : 0);
