// Loads the frame_costs fixture's WebGL 2 export in real-GPU Chrome and counts the GL calls of a settled frame.
// node run.mjs --dir <site> --out <prefix> [--scene area=1]   (writes <prefix>.png and <prefix>.json, prints the counts)
import { writeFileSync } from 'fs';
import { open, arg, sleep } from '../gl_lib.mjs';

const init = () => {
	const counts = (window.__calls = { on: false, frames: 0, n: {} });
	const add = (k, by = 1) => { counts.n[k] = (counts.n[k] || 0) + by; };
	const P = WebGL2RenderingContext.prototype;
	for (const name of Object.getOwnPropertyNames(P)) {
		const d = Object.getOwnPropertyDescriptor(P, name);
		if (!d || typeof d.value !== 'function' || name === 'constructor') continue;
		const o = d.value;
		P[name] = function (...a) {
			if (counts.on) {
				add('total');
				add(name);
				if (name === 'bindBuffer' && a[0] === 0x8893) add('bindBuffer(element)');
				if (name === 'bufferData' && a[0] === 0x8a11) add('bufferData(uniform)');
				if (name === 'useProgram' && !a[0]) add('useProgram(0)');
			}
			return o.apply(this, a);
		};
	}
	// WEBGL_multi_draw's calls are on the extension object, not on the context. "multiDraw draws" is what one call a draw
	// would have taken, and "multiDraw instances" the instances those draw.
	const sum = (list, from, n) => { let total = 0; for (let i = 0; i < n; i++) total += list[from + i]; return total; };
	const getExtension = P.getExtension;
	P.getExtension = function (name) {
		const ext = getExtension.call(this, name);
		if (name === 'WEBGL_multi_draw' && ext && !ext.__counted) {
			ext.__counted = true;
			for (const fn of ['multiDrawElementsWEBGL', 'multiDrawElementsInstancedWEBGL']) {
				const o = ext[fn];
				ext[fn] = function (...a) {
					if (counts.on) {
						const draws = a[a.length - 1];
						const instanced = fn === 'multiDrawElementsInstancedWEBGL';
						add('total');
						add(fn);
						add('multiDraw draws', draws);
						add('multiDraw instances', instanced ? sum(a[6], a[7], draws) : draws);
					}
					return o.apply(this, a);
				};
			}
		}
		return ext;
	};
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => { if (counts.on) counts.frames++; cb(t); });
};

const b = await open(arg('dir'), arg('scene', ''), { uncapped: false, size: '320x180', init });
try {
	const t0 = Date.now();
	while (!b.logs.some((l) => l.includes('[FRAMECOSTS] ready')) && Date.now() - t0 < 90000) await sleep(250);
	await sleep(1500);
	await b.page.evaluate(() => { window.__calls.on = true; });
	await sleep(2000);
	const c = await b.page.evaluate(() => { window.__calls.on = false; return window.__calls; });
	const out = arg('out', 'frame_costs');
	await b.page.screenshot({ path: out + '.png' });
	const perFrame = Object.fromEntries(Object.entries(c.n).map(([k, v]) => [k, Math.round(100 * v / c.frames) / 100]).sort((x, y) => y[1] - x[1]));
	writeFileSync(out + '.json', JSON.stringify({ frames: c.frames, perFrame, logs: b.logs }, null, 1));
	console.log(`frames ${c.frames}`);
	for (const [k, v] of Object.entries(perFrame)) console.log(`${k.padEnd(32)}${v}`);
	const errors = b.logs.filter((l) => /error|PAGEERROR/i.test(l));
	if (errors.length) console.log('CONSOLE ERRORS:\n' + errors.slice(0, 8).join('\n'));
} finally { await b.close(); }
