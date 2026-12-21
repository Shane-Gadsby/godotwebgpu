// HtmlView3D in a web export (board task 237): the project's PANEL checks in real-GPU Chrome, and a screenshot at each stage.
//   node run_web.mjs [--dir <export>] [--shots <folder>] [--browser chrome|firefox]
// Exits 0 when every check passed and the project said "PANEL done".
import { createServer } from 'node:http';
import { existsSync, mkdirSync, readFileSync } from 'node:fs';
import { dirname, extname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { assertRealAdapter, launchBrowser } from '../lib/launch.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const arg = (name, fallback) => {
	const i = process.argv.indexOf(name);
	return i > 0 ? process.argv[i + 1] : fallback;
};
const dir = resolve(arg('--dir', join(HERE, 'export')));
const shots = arg('--shots', '');
const browserName = arg('--browser', 'chrome');
if (!existsSync(join(dir, 'index.html'))) {
	console.error(`no export in ${dir}: run ./run.sh first`);
	process.exit(2);
}
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = createServer((req, res) => {
	const path = join(dir, req.url === '/' ? 'index.html' : decodeURIComponent(req.url.split('?')[0]));
	if (!path.startsWith(dir) || !existsSync(path)) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': TYPES[extname(path)] ?? 'application/octet-stream' });
	res.end(readFileSync(path));
});
await new Promise((done) => server.listen(0, '127.0.0.1', done));

const browser = await launchBrowser(browserName, { mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
const lines = [];
const probes = [];
let stage = null;
page.on('console', (m) => {
	const text = m.text();
	if (m.type() === 'error' || text.startsWith('PANEL') || text.includes('ERROR')) {
		lines.push(text);
		console.log(`  ${text}`);
	}
	const p = /^PANEL probe (\d+) (\d+) (\d+) (\d+) (\d+)/.exec(text);
	if (p) {
		probes.push(p.slice(1).map(Number));
	}
	const s = /^PANEL stage (\w+)/.exec(text);
	if (s) {
		stage = s[1];
	}
});
page.on('pageerror', (e) => {
	lines.push(`pageerror ${e.message}`);
	console.log(`  pageerror ${e.message}`);
});
await page.goto(`http://127.0.0.1:${server.address().port}/`);
if (browserName === 'chrome') {
	await assertRealAdapter(page, { label: 'html_view_3d' });
}
if (shots) {
	mkdirSync(shots, { recursive: true });
}
const deadline = Date.now() + 60000;
while (!lines.includes('PANEL done') && Date.now() < deadline && !lines.some((l) => l.startsWith('pageerror'))) {
	await page.waitForTimeout(100);
	if (stage) {
		const name = stage;
		stage = null;
		const picture = await page.locator('canvas').screenshot(shots ? { path: join(shots, `web_${browserName}_${name}.png`) } : {});
		if (name === 'start') {
			await checkColours(picture);
		}
	}
}

// The project's probes against the picture of its first stage: each channel within 24 of the page's colour, as natively.
// An sRGB page read as linear (the sRGB view of a storage texture falling back to the linear one) was 76 off.
async function checkColours(picture) {
	const got = await page.evaluate(
		async ([png, spots]) => {
			const bitmap = await createImageBitmap(new Blob([new Uint8Array(png)], { type: 'image/png' }));
			const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
			const context = canvas.getContext('2d');
			context.drawImage(bitmap, 0, 0);
			return spots.map(([x, y]) => [...context.getImageData(x, y, 1, 1).data.slice(0, 3)]);
		},
		[[...picture], probes.map(([x, y]) => [x, y])],
	);
	if (!probes.length) {
		lines.push('PANEL the page\'s colours on screen FAIL no probes');
	}
	probes.forEach(([, , ...want], i) => {
		const off = Math.max(...want.map((v, c) => Math.abs(v - got[i][c])));
		const line = `PANEL the page's colours on screen ${off <= 24 ? 'PASS' : 'FAIL'} rgb(${got[i]}) for rgb(${want}), ${off} off`;
		lines.push(line);
		console.log(`  ${line}`);
	});
}

await browser.close();
server.close();
const failed = lines.filter((l) => / FAIL /.test(l) || l.startsWith('pageerror') || /ERROR|uncaptured error/i.test(l));
const passed = lines.filter((l) => / PASS /.test(l)).length;
const done = lines.includes('PANEL done');
console.log(`${done && !failed.length ? 'PASS' : 'FAIL'}: ${passed} checks passed, ${failed.length} failed${done ? '' : ', the project did not finish'}`);
process.exit(done && !failed.length ? 0 : 1);
