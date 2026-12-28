// Runs web.sh's two exports of the furnace in Chrome on the card and reports what each printed: WebGPU must run
// Forward+ and WebGL 2 Compatibility, and both must end with "DONE failures=0".
//
//   xvfb-run -a node web.mjs <export folder>

import { createReadStream, existsSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, resolve } from 'node:path';
import { launchChrome } from '../lib/launch.mjs';

const DIR = resolve(process.argv[2] ?? '.');
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = createServer((req, res) => {
	const file = join(DIR, req.url.split('?')[0].replaceAll('..', ''));
	if (!existsSync(file) || !statSync(file).isFile()) {
		res.writeHead(404).end();
		return;
	}
	res.writeHead(200, { 'content-type': MIME[extname(file)] ?? 'application/octet-stream' });
	createReadStream(file).pipe(res);
});
await new Promise((ok) => server.listen(0, '127.0.0.1', ok));

let status = 0;
for (const [name, method] of [['webgpu', 'forward_plus'], ['webgl', 'gl_compatibility']]) {
	const browser = await launchChrome({ mode: 'real', webglOnGpu: name === 'webgl' });
	const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
	const lines = [];
	page.on('console', (message) => lines.push(message.text()));
	await page.goto(`http://127.0.0.1:${server.address().port}/${name}/index.html`);
	const deadline = Date.now() + 240000;
	while (!lines.some((line) => line.startsWith('DONE ')) && Date.now() < deadline) {
		await page.waitForTimeout(500);
	}
	await page.screenshot({ path: join(DIR, name, 'furnace.png') });
	await browser.close();
	console.log(`== ${name}`);
	for (const line of lines.filter((l) => /^(ADAPTER|RESULT|PASS|FAIL|DONE|SCRIPT ERROR|SHADER ERROR|ERROR)/.test(l))) {
		console.log(line);
	}
	const ran = lines.some((l) => l.startsWith('ADAPTER') && l.includes(method));
	if (!ran || !lines.includes('DONE failures=0')) {
		console.log(`FAIL ${name}: ${ran ? 'the furnace failed or did not finish' : `did not run ${method}`}`);
		status = 1;
	}
}
server.close();
process.exit(status);
