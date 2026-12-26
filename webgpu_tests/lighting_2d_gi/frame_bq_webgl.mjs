// The cost of 2D GI on Compatibility in real-GPU Chrome (board task 919), as the body of a build queue job: one fresh page load of
// a WEBGL=1 export of bench/ (export_bench_web.sh), GI as BQ_VARIANT (off, half, quarter), 300 LightOccluder2Ds (task 928's scene).
// node frame_bq_webgl.mjs <site>, with chrome-harness.mjs of the media harness in ./harness.
// The display caps the frame rate (TASKS.md 3 trap 126 and the Chrome GL present path), so frame intervals say nothing below a
// refresh. Instead each animation frame callback is timed until a one pixel readPixels after it returns, which is the CPU and GPU
// time of the frame. Prints BENCH_RESULT {work_ms (mean of the last 240 frames without the slowest 5 %), ...the page's BENCH line}.
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
const { launchChrome, navigate, evaluate } = await import('./harness/chrome-harness.mjs');
const root = path.resolve(process.argv[2]);
const gi = process.env.BQ_VARIANT ?? 'half';
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png' };
const server = http.createServer((q, r) => {
	const n = decodeURIComponent(q.url.split('?')[0]);
	const f = path.join(root, n === '/' ? 'index.html' : n);
	if (!fs.existsSync(f) || !fs.statSync(f).isFile()) { r.writeHead(404).end(); return; }
	r.writeHead(200, { 'Content-Type': MIME[path.extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	fs.createReadStream(f).pipe(r);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const chrome = await launchChrome({ mode: 'angle', viewport: '1280x720', extraFlags: ['--disable-gpu-vsync', '--disable-frame-rate-limit'] });
let line = '';
let result;
try {
	await chrome.page.send('Page.addScriptToEvaluateOnNewDocument', { source: `window.__t = []; const raf = window.requestAnimationFrame.bind(window);
		window.requestAnimationFrame = (cb) => raf((t) => {
			const t0 = performance.now();
			cb(t);
			const gl = document.querySelector('canvas')?.getContext('webgl2');
			if (gl) { gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null); gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4)); window.__t.push(performance.now() - t0); }
		});` });
	await navigate(chrome.page, `http://127.0.0.1:${server.address().port}/index.html?gi=${gi}&occluders=300`, 0);
	for (let i = 0; i < 480 && !line; i++) { await sleep(500); line = await evaluate(chrome.page, "window.__bench || ''").catch(() => ''); }
	const gpu = await evaluate(chrome.page, "(()=>{const g=document.createElement('canvas').getContext('webgl2');return g.getParameter(g.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);})()");
	if (!/NVIDIA/i.test(gpu) || /llvmpipe|swiftshader/i.test(gpu)) throw new Error('not the real GPU: ' + gpu);
	const data = JSON.parse(line.slice('BENCH '.length));
	if (gi !== 'off' && !data.ran) throw new Error('GI did not run: ' + line);
	const times = JSON.parse(await evaluate(chrome.page, 'JSON.stringify(window.__t.slice(60, 360).slice(-240))'));
	if (times.length < 200) throw new Error('only ' + times.length + ' timed frames');
	times.sort((a, b) => a - b);
	result = { gi, work_ms: times.slice(0, Math.floor(times.length * 0.95)).reduce((a, b) => a + b, 0) / Math.floor(times.length * 0.95), p95_ms: times[Math.floor(times.length * 0.95)], frame_ms: data.frame_ms, passes: data.passes, occluder_draws: data.occluder_draws };
} finally {
	await chrome.close();
	server.close();
}
console.log('BENCH_RESULT ' + JSON.stringify(result));
process.exit(0);
