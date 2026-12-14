// Serves a web export and runs it in headed system Chrome on the real GPU (the browser-gpu procedure's harness), logs the
// engine's console, waits for the project's window.BAKE_RESULT and prints one JSON line: the first frames' times and the
// "Shader cache miss" lines of the engine's verbose log.
//   node run_chrome.mjs <chrome-harness.mjs> <export dir> <out.json>     (under xvfb-run -a, see run.sh)
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const [harnessPath, exportDir, outFile] = process.argv.slice(2);
const { launchChrome, probeGpu, judgeAdapter, navigate, evaluate } = await import(path.resolve(harnessPath));

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json', '.bin': 'application/octet-stream' };
const server = http.createServer((req, res) => {
	const file = path.join(exportDir, decodeURIComponent(req.url.split('?')[0]).replace(/^\/+$/, '/index.html'));
	if (!file.startsWith(path.resolve(exportDir)) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		res.writeHead(404).end();
		return;
	}
	res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream' });
	fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/index.html`;

const chrome = await launchChrome({ mode: 'gpu', viewport: '1280x720' });
let code = 1;
const log = [];
try {
	chrome.page.on('Runtime.consoleAPICalled', (e) => {
		const text = (e.args || []).map((a) => (a.value !== undefined ? String(a.value) : a.description || '')).join(' ');
		log.push(text);
	});
	const adapter = await probeGpu(chrome.page);
	const verdict = judgeAdapter(adapter);
	console.error('adapter:', JSON.stringify(adapter), JSON.stringify(verdict));
	if (!verdict.ok) {
		throw new Error(`not the real GPU: ${verdict.why}`);
	}
	navigate(chrome.page, url, 0);
	const deadline = Date.now() + 180000;
	let result = null;
	while (Date.now() < deadline) {
		const value = await evaluate(chrome.page, 'window.BAKE_DONE ? window.BAKE_RESULT : null').catch(() => null);
		if (value) {
			result = JSON.parse(value);
			break;
		}
		await new Promise((r) => setTimeout(r, 500));
	}
	if (!result) {
		throw new Error('no BAKE_RESULT within 180 s');
	}
	result.misses = log.filter((l) => l.includes('Shader cache miss'));
	result.shader_lines = log.filter((l) => /shader/i.test(l)).length;
	result.console_lines = log.length;
	result.browser = { version: chrome.version, adapter };
	fs.writeFileSync(outFile, JSON.stringify(result));
	fs.writeFileSync(outFile + '.log', log.join('\n'));
	console.log(JSON.stringify({ frame_ms: result.frame_ms, misses: result.misses.length }));
	code = 0;
} catch (e) {
	console.error(String(e));
	fs.writeFileSync(outFile + '.log', log.join('\n'));
} finally {
	await chrome.close();
	server.close();
}
process.exit(code);
