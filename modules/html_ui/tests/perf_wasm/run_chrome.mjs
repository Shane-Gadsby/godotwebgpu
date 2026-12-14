// Serves a web export and runs it in headed system Chrome on the real GPU (the browser-gpu procedure's harness), waits for
// the project's window.PERF_RESULT and prints it as JSON.
//   node run_chrome.mjs <chrome-harness.mjs> <export dir> [out.json]     (under xvfb-run -a, see run.sh)
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const [harnessPath, exportDir, outFile] = process.argv.slice(2);
const { launchChrome, probeGpu, judgeAdapter, navigate, evaluate } = await import(path.resolve(harnessPath));

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json' };
const server = http.createServer((req, res) => {
	const file = path.join(exportDir, decodeURIComponent(req.url.split('?')[0]).replace(/^\/+$/, '/index.html'));
	if (!file.startsWith(path.resolve(exportDir)) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404).end();
		return;
	}
	// Cross-origin isolated: performance.now() then ticks in microseconds, not 100 us steps (Time.get_ticks_usec reads it).
	res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/index.html`;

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
	navigate(chrome.page, url, 0); // Not awaited: the page runs the measurement while it loads and we poll for the result.
	const deadline = Date.now() + 240000;
	let result = null;
	while (Date.now() < deadline) {
		const value = await evaluate(chrome.page, 'window.PERF_DONE ? window.PERF_RESULT : null').catch(() => null);
		if (value) {
			result = JSON.parse(value);
			break;
		}
		await new Promise((r) => setTimeout(r, 500));
	}
	if (!result) {
		throw new Error('no PERF_RESULT within 240 s');
	}
	result.browser = { version: chrome.version, adapter };
	const text = JSON.stringify(result);
	if (outFile) {
		fs.writeFileSync(outFile, text);
	}
	console.log(text);
	code = 0;
} catch (e) {
	console.error(String(e));
} finally {
	await chrome.close();
	server.close();
}
process.exit(code);
