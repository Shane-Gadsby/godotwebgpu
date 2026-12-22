/**
 * Loads the export in headed real-GPU Chrome and checks the cursor the canvas ended up with for each shape project/main.gd
 * set (board task 515): its size, hotspot and pixels, and that the console has no error. Usage (from run.sh): node run.mjs
 * with EXPORT_DIR naming the export.
 */
import { createServer } from 'http';
import { existsSync, readFileSync, statSync } from 'fs';
import { extname, join } from 'path';
import { launchChrome } from '../lib/launch.mjs';

const dir = process.env.EXPORT_DIR;
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png' };
const server = createServer((req, res) => {
	const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
	if (!existsSync(path) || !statSync(path).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' });
	res.end(readFileSync(path));
});
await new Promise((resolve) => {
	server.listen(0, '127.0.0.1', resolve);
});

const browser = await launchChrome({ mode: 'real', headless: false });
const page = await browser.newPage();
const errors = [];
page.on('console', (msg) => {
	if (msg.type() === 'error' && !/Failed to load resource/.test(msg.text())) {
		errors.push(msg.text().split('\n')[0]);
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
await page.waitForFunction(() => window.__cursorDone === true, null, { timeout: 90000, polling: 200 });

// Each shape's cursor: `url("blob:...") x y, auto`, its pixels read back through a canvas.
const cursors = await page.evaluate(async () => {
	const out = {};
	for (const [name, css] of Object.entries(window.__cursorCss)) {
		const m = /url\("?([^")]+)"?\)\s*(\d+)?\s*(\d+)?/.exec(css);
		if (!m) {
			out[name] = { css };
			continue;
		}
		const bitmap = await createImageBitmap(await (await fetch(m[1])).blob());
		const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
		const ctx = canvas.getContext('2d');
		ctx.drawImage(bitmap, 0, 0);
		const px = (x, y) => Array.from(ctx.getImageData(x, y, 1, 1).data);
		out[name] = { css, w: bitmap.width, h: bitmap.height, hot: [+m[2], +m[3]], left: px(Math.floor(bitmap.width / 4), Math.floor(bitmap.height / 2)), right: px(Math.floor(bitmap.width * 3 / 4), Math.floor(bitmap.height / 2)) };
	}
	return out;
});

const dominant = (p) => (p[3] < 128 ? 'none' : (p[0] >= p[1] && p[0] >= p[2] ? 'red' : (p[1] >= p[2] ? 'green' : 'blue')));
const expect = {
	arrow: { w: 24, h: 24, hot: [3, 3], left: 'red', right: 'red' },
	pointing_hand: { w: 48, h: 48, hot: [6, 6], left: 'blue', right: 'green' },
	cross: { w: 24, h: 24, hot: [3, 3], left: 'blue', right: 'green' },
	move: { w: 12, h: 24, hot: [2, 2], left: 'green', right: 'green' },
	wait: { w: 24, h: 24, hot: [3, 3], left: 'blue', right: 'green' },
	help: { w: 20, h: 20, hot: [1, 1], left: 'green', right: 'green' },
	busy: null,
};
let failed = 0;
for (const [name, want] of Object.entries(expect)) {
	const got = cursors[name];
	let ok;
	if (want === null) {
		ok = got && got.w === undefined;
	} else {
		ok = got && got.w === want.w && got.h === want.h && got.hot[0] === want.hot[0] && got.hot[1] === want.hot[1] && dominant(got.left) === want.left && dominant(got.right) === want.right;
	}
	console.log(`${ok ? 'PASS' : 'FAIL'} ${name}: ${got?.w === undefined ? `no custom cursor (${got?.css})` : `${got.w}x${got.h} hotspot ${got.hot} left ${dominant(got.left)} right ${dominant(got.right)}`}`);
	failed += ok ? 0 : 1;
}
if (errors.length) {
	console.log(`FAIL ${errors.length} console errors, first: ${errors[0]}`);
	failed++;
} else {
	console.log('PASS no console errors');
}
await browser.close();
server.close();
console.log(failed ? `${failed} FAILED` : 'ALL PASSED');
process.exit(failed ? 1 : 0);
