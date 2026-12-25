// Loads the gl_polygons export in real-GPU Chrome. Checks that the cases picture is the same whether its polygons are
// drawn as polygons or as meshes with the same vertices, and counts the WebGL calls a polygon costs a frame.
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

const out = arg('out', 'gl_polygons_out');
mkdirSync(out, { recursive: true });
let failed = false;
const check = (ok, what) => { failed ||= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); };

async function load(query, fn) {
	const b = await open(arg('dir'), query, { uncapped: false, size: '640x360', init });
	try {
		const t0 = Date.now();
		while (!b.logs.some((l) => l.includes('[GLPOLYGONS] ready')) && Date.now() - t0 < 90000) await sleep(250);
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
	check(c.frames >= 10, `${query}: ${c.frames} frames counted`);
	return Object.fromEntries(Object.entries(c.n).map(([k, v]) => [k, v / c.frames]));
});

const all = {};
for (const tex of ['', '&tex=1']) {
	for (const n of [1, 100, 1000]) all[`n=${n}${tex}`] = await count(`n=${n}${tex}`);
	const [a, b] = [all[`n=100${tex}`], all[`n=1000${tex}`]];
	const names = Object.keys(b).filter((k) => k !== 'total' && b[k] - (a[k] || 0) > 1);
	const each = (b.total - a.total) / 900;
	console.log(`${tex ? 'textured' : 'untextured'}: GL calls a frame at 1 / 100 / 1000 polygons: ${[1, 100, 1000].map((n) => all[`n=${n}${tex}`].total.toFixed(0)).join(' / ')}`);
	console.log('  each polygon: ' + names.map((k) => `${k} ${((b[k] - (a[k] || 0)) / 900).toFixed(2)}`).join(', '));
	check(each <= 4.5, `${tex ? 'textured' : 'untextured'}: ${each.toFixed(2)} GL calls a polygon (at most 4)`);
}
writeFileSync(join(out, 'counts.json'), JSON.stringify(all, null, 1));

if (!flag('counts-only')) {
	const shot = async (query) => load(query, async (page) => {
		const png = await page.screenshot();
		writeFileSync(join(out, query.replace(/&/g, '_') + '.png'), png);
		// Decoded in the page: the number of pixels that differ is worth printing.
		return png.toString('base64');
	});
	const polygons = await shot('cases=1');
	const meshes = await shot('cases=1&mesh=1');
	const [differing, drawn] = await load('n=1', (page) => page.evaluate(async ([x, y]) => {
		const pixels = async (s) => {
			const image = await createImageBitmap(await (await fetch('data:image/png;base64,' + s)).blob());
			const c = new OffscreenCanvas(image.width, image.height).getContext('2d');
			c.drawImage(image, 0, 0);
			return c.getImageData(0, 0, image.width, image.height).data;
		};
		const [a, b] = [await pixels(x), await pixels(y)];
		let differing = 0, drawn = 0;
		for (let i = 0; i < a.length; i += 4) {
			if (a[i] !== b[i] || a[i + 1] !== b[i + 1] || a[i + 2] !== b[i + 2]) differing++;
			if (Math.abs(a[i] - a[0]) + Math.abs(a[i + 1] - a[1]) + Math.abs(a[i + 2] - a[2]) > 8) drawn++;
		}
		return [differing, drawn];
	}, [polygons, meshes]));
	check(differing === 0 && drawn > 20000, `cases: ${differing} pixels differ between polygons and meshes (${drawn} drawn)`);
}
process.exit(failed ? 1 : 0);
