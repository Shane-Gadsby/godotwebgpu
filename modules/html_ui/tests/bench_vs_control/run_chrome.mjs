// Serves a web export and runs it in headed system Chrome on the real GPU (the browser-gpu procedure's harness), waits for the
// project's window.BENCH_RESULT and writes it as JSON.
//   node run_chrome.mjs <chrome-harness.mjs> <export dir> <out.json> [query]     (under xvfb-run -a, see run.py)
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const [harnessPath, exportDir, outFile, query] = process.argv.slice(2);
const { launchChrome, probeGpu, judgeAdapter, navigate, evaluate } = await import(path.resolve(harnessPath));

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json' };
const server = http.createServer((req, res) => {
	let name = decodeURIComponent(req.url.split('?')[0]);
	if (name === '/') {
		name = '/index.html';
	}
	const file = path.join(exportDir, name);
	if (!file.startsWith(path.resolve(exportDir)) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404).end();
		return;
	}
	// Cross-origin isolated: performance.now() then ticks in microseconds, not 100 us steps (Time.get_ticks_usec reads it).
	res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/index.html${query ? '?' + query : ''}`;

const chrome = await launchChrome({ mode: 'gpu', viewport: '1280x720' });
let code = 1;
try {
	const adapter = await probeGpu(chrome.page);
	console.error('adapter:', JSON.stringify(adapter));
	const verdict = judgeAdapter(adapter);
	console.error('adapter verdict:', JSON.stringify(verdict));
	if (!verdict.ok) {
		throw new Error(`not the real GPU: ${verdict.why}`);
	}
	// A WebGL 2 export draws through another path than the adapter above: ask it too, on a page of the same browser.
	const webgl = await evaluate(chrome.page, `(() => { const gl = document.createElement('canvas').getContext('webgl2'); if (!gl) return 'none'; const info = gl.getExtension('WEBGL_debug_renderer_info'); return String(gl.getParameter(info ? info.UNMASKED_RENDERER_WEBGL : gl.RENDERER)); })()`);
	console.error('webgl renderer:', webgl);
	navigate(chrome.page, url, 0); // Not awaited: the page measures while it loads and we poll for the result.
	let result = null;
	for (let i = 0; i < 1800; i++) {
		const value = await evaluate(chrome.page, 'window.BENCH_DONE ? window.BENCH_RESULT : null').catch(() => null);
		if (value) {
			result = JSON.parse(value);
			break;
		}
		await new Promise((r) => setTimeout(r, 1000));
	}
	if (!result) {
		throw new Error('no BENCH_RESULT within 30 minutes');
	}
	if (result.failed) {
		throw new Error(`the bench failed: ${result.failed}`);
	}
	const method = result.meta?.renderer ?? result.method;
	if (method === 'gl_compatibility' && /llvmpipe|swiftshader|software|^none$/i.test(webgl)) {
		throw new Error(`software WebGL 2: ${webgl}`);
	}
	result.meta = { ...result.meta, browser: { version: chrome.version, adapter, webgl } };
	fs.writeFileSync(outFile, JSON.stringify(result));
	code = 0;
} catch (e) {
	console.error(String(e));
} finally {
	await chrome.close();
	server.close();
}
process.exit(code);
