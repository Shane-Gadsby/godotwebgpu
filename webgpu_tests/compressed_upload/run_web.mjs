// Opens a web export in real-GPU Chrome and prints what the fixture reports. Usage: node run_web.mjs <export folder>
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchChrome, loadPlaywright } from '../lib/launch.mjs';

const pw = await loadPlaywright(fileURLToPath(new URL('../forward_plus', import.meta.url)));
const dir = process.argv[2];
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = http.createServer((req, res) => {
	const file = path.join(dir, path.basename(req.url.split('?')[0]));
	if (!fs.existsSync(file)) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'content-type': types[path.extname(file)] || 'application/octet-stream' });
	fs.createReadStream(file).pipe(res);
});
await new Promise((resolve) => { server.listen(0, '127.0.0.1', resolve); });

const browser = await launchChrome({ pw, mode: 'real', headless: false, args: ['--mute-audio'] });
const page = await browser.newPage();
const finished = new Promise((resolve) => {
	page.on('console', (message) => {
		const text = message.text();
		if (/^(ADAPTER|PICTURE|DONE)|error/i.test(text)) {
			console.log(text.slice(0, 300));
		}
		if (text.startsWith('DONE')) {
			resolve(0);
		}
	});
	setTimeout(() => { console.log('TIMEOUT'); resolve(1); }, 60000);
});
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const code = await finished;
await browser.close();
process.exit(code);
