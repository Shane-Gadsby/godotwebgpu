// Where does a WebGL 2 export's frame go? Counts every WebGL2RenderingContext call per frame, the milliseconds spent inside
// each (the browser's side of the call: serialising into the GPU command buffer, or a stall for the calls that must
// wait), the bytes uploaded, and the calls that set state the context already has (redundant).
//
//   node gl_profile.mjs --dir <export site> [--scene "ramps=draws&fixed_n=20000"] [--settle 10000] [--measure 6000]
//                       [--top 25] [--size 1280x720] [--json out.json] [--capped]
//
// Run it under xvfb-run on the real card (webgpu_tests/README.md, gl_perf). Wrapping adds a little time to each call, so
// read the ms column as a ranking and the frame time of ab.mjs as the truth.
import { writeFileSync } from 'fs';
import { open, arg, flag, sleep, ready } from './gl_lib.mjs';

const DIR = arg('dir'), SCENE = arg('scene', 'ramps=draws&fixed_n=20000');
const SETTLE = +arg('settle', 4000), MEASURE = +arg('measure', 6000), TOP = +arg('top', 25);

const init = () => {
	const T = window.__gl = { on: false, calls: {}, bytes: {}, redundant: {}, frames: 0, info: '' };
	const P = WebGL2RenderingContext.prototype;
	// State a call can repeat: method -> key function of its args (a repeated key with the same args is redundant).
	const progOf = new WeakMap();
	let cur = { program: null, unit: 0, bind: {}, vao: null, fbo: {} };
	const lastArgs = {};
	const sameArgs = (k, a) => { const s = JSON.stringify(a); const r = lastArgs[k] === s; lastArgs[k] = s; return r; };
	const stateful = new Set(['enable', 'disable', 'depthFunc', 'depthMask', 'colorMask', 'blendFunc', 'blendFuncSeparate', 'blendEquation', 'blendEquationSeparate', 'cullFace', 'frontFace', 'viewport', 'scissor', 'stencilFunc', 'stencilOp', 'stencilMask', 'clearColor', 'clearDepth', 'polygonOffset', 'lineWidth']);
	const bytesOf = (a) => { for (const x of a) if (x && x.byteLength !== undefined) return x.byteLength; return 0; };
	const uniState = new Map();
	const wrap = (name, fn) => {
		const orig = P[name];
		P[name] = function (...a) {
			if (!T.on) return orig.apply(this, a);
			const t = performance.now();
			let r; try { r = orig.apply(this, a); } finally {
				const dt = performance.now() - t; const e = T.calls[name] || (T.calls[name] = { n: 0, ms: 0 }); e.n++; e.ms += dt;
			}
			if (fn) { try { fn.call(this, a, r); } catch (e) { if (!T.err) { T.err = name + ': ' + e.message; } } }
			return r;
		};
	};
	const red = (name) => { T.redundant[name] = (T.redundant[name] || 0) + 1; };
	const by = (name, n) => { T.bytes[name] = (T.bytes[name] || 0) + n; };
	for (const k of Object.getOwnPropertyNames(P)) {
		const d = Object.getOwnPropertyDescriptor(P, k); if (k === 'constructor' || !d || typeof d.value !== 'function') continue;
		if (k.startsWith('uniform') && !k.startsWith('uniformBlock') && k !== 'uniformBlockBinding') {
			wrap(k, function (a) {
				const loc = a[0]; const key = (cur.program && cur.program.__id) + ':' + (loc && loc.__id);
				const rest = Array.prototype.slice.call(a, 1);
				if (rest.every((x) => !x || x.length === undefined || x.length <= 64)) { // big arrays (uniform arrays, UBO-like) are never compared
					const v = JSON.stringify(rest.map((x) => (x && x.length !== undefined ? Array.from(x) : x)));
					if (uniState.get(key) === v) red(k);
					uniState.set(key, v);
				}
				by('uniform*', bytesOf(a.slice(1)));
			});
		} else if (k === 'useProgram') wrap(k, function (a) { if (a[0] === cur.program) red(k); cur.program = a[0]; if (a[0] && a[0].__id === undefined) a[0].__id = Math.random(); });
		else if (k === 'getUniformLocation') wrap(k, function (a, r) { if (r) r.__id = Math.random(); });
		else if (k === 'bindVertexArray') wrap(k, function (a) { if (a[0] === cur.vao) red(k); cur.vao = a[0]; });
		else if (k === 'activeTexture') wrap(k, function (a) { if (a[0] === cur.unit) red(k); cur.unit = a[0]; });
		else if (k === 'bindTexture') wrap(k, function (a) { const key = cur.unit + ':' + a[0]; if (cur.bind[key] === a[1]) red(k); cur.bind[key] = a[1]; });
		else if (k === 'bindBuffer' || k === 'bindBufferBase' || k === 'bindBufferRange') wrap(k, function (a) { const key = k + ':' + a[0] + (k === 'bindBuffer' ? '' : ':' + a[1]); const v = k === 'bindBuffer' ? a[1] : a[2]; if (cur.bind[key] === v && k !== 'bindBufferRange') red(k); cur.bind[key] = v; });
		else if (k === 'bindFramebuffer') wrap(k, function (a) { if (cur.fbo[a[0]] === a[1]) red(k); cur.fbo[a[0]] = a[1]; });
		else if (k === 'bufferData' || k === 'bufferSubData') wrap(k, function (a) { by(k, bytesOf(a.slice(1))); });
		else if (k === 'texImage2D' || k === 'texSubImage2D' || k === 'texImage3D' || k === 'texSubImage3D' || k === 'compressedTexImage2D' || k === 'compressedTexSubImage2D') wrap(k, function (a) { const last = a[a.length - 1]; by(k, last && last.byteLength || 0); });
		else if (stateful.has(k)) wrap(k, function (a) { if (sameArgs(k, a)) red(k); });
		else wrap(k);
	}
	const raf = window.requestAnimationFrame;
	// frame counter lives in gl_lib's init; here only mark the GL renderer
	const og = HTMLCanvasElement.prototype.getContext;
	HTMLCanvasElement.prototype.getContext = function (...a) {
		const c = og.apply(this, a);
		if (c && c.getExtension && !T.info && a[0] === 'webgl2') { const x = c.getExtension('WEBGL_debug_renderer_info'); if (x) T.info = c.getParameter(x.UNMASKED_RENDERER_WEBGL); }
		return c;
	};
};

const b = await open(DIR, SCENE, { uncapped: !flag('capped'), size: arg('size', ''), init });
const { page } = b;
const cdp = await page.context().newCDPSession(page); await cdp.send('Performance.enable');
await ready(b, SETTLE);
const metrics = async () => Object.fromEntries((await cdp.send('Performance.getMetrics')).metrics.map((m) => [m.name, m.value]));
await page.evaluate(() => { window.__gl.calls = {}; window.__gl.bytes = {}; window.__gl.redundant = {}; window.__frames = 0; window.__gl.on = true; });
const m0 = await metrics(); await sleep(MEASURE); const m1 = await metrics();
const r = await page.evaluate(() => { window.__gl.on = false; return { gl: window.__gl, frames: window.__frames }; });
const wall = m1.Timestamp - m0.Timestamp, f = Math.max(r.frames, 1);
let n = 0, ms = 0; const rows = Object.entries(r.gl.calls).map(([k, v]) => { n += v.n; ms += v.ms; return [k, v.n / f, v.ms / f]; }).sort((a, c) => c[2] - a[2]);
console.log(`renderer: ${r.gl.info}${r.gl.err ? '  (instrumentation error ' + r.gl.err + ')' : ''}`);
console.log(`scene ${SCENE}: fps ${(f / wall).toFixed(1)}  frame ${(1000 * wall / f).toFixed(2)} ms  main-thread busy ${(100 * (m1.TaskDuration - m0.TaskDuration) / wall).toFixed(0)}%  GL calls/frame ${(n / f).toFixed(0)}  ms inside GL calls/frame ${(ms / f).toFixed(2)} (instrumented)`);
console.log('method'.padEnd(34) + 'calls/f'.padStart(10) + 'ms/f'.padStart(9) + 'redundant/f'.padStart(13));
for (const [k, c, t] of rows.slice(0, TOP)) console.log(k.padEnd(34) + c.toFixed(1).padStart(10) + t.toFixed(3).padStart(9) + ((r.gl.redundant[k] || 0) / f).toFixed(1).padStart(13));
const rd = Object.entries(r.gl.redundant).sort((a, c) => c[1] - a[1]); let rt = 0; for (const [, v] of rd) rt += v;
console.log(`redundant state calls/frame: ${(rt / f).toFixed(0)} of ${(n / f).toFixed(0)}`);
console.log('bytes/frame: ' + Object.entries(r.gl.bytes).map(([k, v]) => `${k} ${(v / f / 1024).toFixed(1)} KiB`).join(', '));
const errs = b.logs.filter((l) => /error|PAGEERROR/i.test(l)).slice(0, 5); if (errs.length) console.log('console errors: ' + errs.join(' | ').slice(0, 400));
const out = arg('json', null); if (out) writeFileSync(out, JSON.stringify({ scene: SCENE, frames: f, wall, gl: r.gl }));
await b.close();
