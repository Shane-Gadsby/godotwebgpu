// Loads the light_lists fixture's WebGL 2 export in real-GPU Chrome. With --scene check=1 it waits for the fixture's own
// pixel check; otherwise it counts the uniform block uploads of a settled frame.
// node run.mjs --dir <site> [--scene check=1|move=1] --out <prefix>
import { writeFileSync } from 'fs';
import { open, arg, sleep } from '../gl_lib.mjs';

const init = () => {
	const c = (window.__uploads = { on: false, frames: 0, subData: 0, data: 0, bytes: 0 });
	const P = WebGL2RenderingContext.prototype;
	for (const [name, key, sizeArg] of [['bufferSubData', 'subData', 2], ['bufferData', 'data', 1]]) {
		const o = P[name];
		P[name] = function (...a) {
			if (c.on && a[0] === 0x8a11) {
				c[key]++;
				// Emscripten passes the whole heap with an offset and a length.
				c.bytes += a.length > 4 ? a[4] : (typeof a[sizeArg] === 'number' ? a[sizeArg] : a[sizeArg].byteLength);
			}
			return o.apply(this, a);
		};
	}
	const raf = window.requestAnimationFrame.bind(window);
	window.requestAnimationFrame = (cb) => raf((t) => { if (c.on) c.frames++; cb(t); });
};

const scene = arg('scene', '');
const check = scene.includes('check=1');
const b = await open(arg('dir'), scene, { uncapped: false, size: '320x180', init });
let code = 0;
try {
	const done = (l) => (check ? /\[LIGHTLISTS\] (PASS|\d+ wrong)/ : /\[LIGHTLISTS\] ready/).test(l);
	const t0 = Date.now();
	while (!b.logs.some(done) && Date.now() - t0 < 120000) await sleep(250);
	if (check) {
		console.log(b.logs.filter((l) => l.includes('[LIGHTLISTS]')).join('\n'));
		code = b.logs.some((l) => l.includes('[LIGHTLISTS] PASS')) ? 0 : 1;
	} else {
		await sleep(2000);
		await b.page.evaluate(() => { window.__uploads.on = true; });
		await sleep(2000);
		const c = await b.page.evaluate(() => { window.__uploads.on = false; return window.__uploads; });
		const out = arg('out', 'light_lists');
		await b.page.screenshot({ path: out + '.png' });
		const per = Object.fromEntries(['subData', 'data', 'bytes'].map((k) => [k, Math.round(100 * c[k] / c.frames) / 100]));
		writeFileSync(out + '.json', JSON.stringify({ frames: c.frames, perFrame: per, logs: b.logs }, null, 1));
		console.log(`frames ${c.frames}, uniform uploads a frame: bufferSubData ${per.subData}, bufferData ${per.data}, bytes ${per.bytes}`);
		code = c.frames > 10 ? 0 : 1;
	}
	const errors = b.logs.filter((l) => /error|PAGEERROR/i.test(l));
	if (errors.length) { console.log('CONSOLE ERRORS:\n' + errors.slice(0, 8).join('\n')); code = 1; }
} finally { await b.close(); }
process.exit(code);
