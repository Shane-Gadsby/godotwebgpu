// Loads the deferred_compile fixture's WebGL 2 export in real-GPU Chrome and records what the check needs:
// a screenshot, the canvas rectangle, the console, and how many shader and program status reads (and how long they
// blocked) were made before the main scene's _ready (it calls window.__boot) and in all.
// node run.mjs --dir <site> --out <prefix>      (writes <prefix>.png and <prefix>.json)
import { writeFileSync } from 'fs';
import { open, arg, sleep } from '../gl_lib.mjs';

const init = () => {
	// The shader whose name holds "force_fail_marker" is broken at the GL level, whatever the engine thinks of it.
	const so = WebGL2RenderingContext.prototype.shaderSource;
	WebGL2RenderingContext.prototype.shaderSource = function (sh, src) {
		return so.call(this, sh, src.includes('force_fail_marker') ? src + '\n@@ not glsl @@\n' : src);
	};
	const st = (window.__st = { all: [0, 0], atReady: [-1, 0] });
	window.__boot = () => { st.atReady = [...st.all]; };
	for (const n of ['getShaderParameter', 'getProgramParameter']) {
		const o = WebGL2RenderingContext.prototype[n];
		WebGL2RenderingContext.prototype[n] = function (...a) {
			const t = performance.now(); const r = o.apply(this, a); const d = performance.now() - t;
			st.all[0]++; st.all[1] += d;
						return r;
		};
	}
};

const b = await open(arg('dir'), '', { uncapped: false, size: '320x180', init });
try {
	const t0 = Date.now();
	while (!b.logs.some((l) => l.includes('[DEFERRED] ready')) && Date.now() - t0 < 90000) await sleep(250);
	await sleep(1500);
	const out = arg('out', 'deferred');
	await b.page.screenshot({ path: out + '.png' });
	const info = await b.page.evaluate(() => {
		const r = document.querySelector('canvas').getBoundingClientRect();
		return { canvas: [r.x, r.y, r.width, r.height], st: window.__st, dpr: window.devicePixelRatio };
	});
	writeFileSync(out + '.json', JSON.stringify({ ...info, logs: b.logs }));
} finally { await b.close(); }
