/**
 * Sends real mouse and touch input to ./export in a headed Chrome under Xvfb, with the page swallowing the releases a
 * scenario names, and compares the button events the project got (project/main.gd) with the ones it should have had.
 * Usage (from run.sh): node run.mjs
 */
import { createServer } from 'http';
import { existsSync, readFileSync, statSync } from 'fs';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome } from '../lib/launch.mjs';

const dir = join(dirname(fileURLToPath(import.meta.url)), 'export');
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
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
const lines = [];
page.on('console', (msg) => lines.push(msg.text()));
await page.addInitScript(() => {
	window.swallowed = [];
	for (const type of ['mouseup', 'pointerup']) {
		window.addEventListener(type, (evt) => {
			if (window.swallowed.includes(evt.button)) {
				evt.stopImmediatePropagation();
				evt.preventDefault();
			}
		}, true);
	}
});
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const deadline = Date.now() + 60000;
while (Date.now() < deadline && !lines.some((l) => l.includes('MOUSE ready'))) {
	await page.waitForTimeout(100);
}
// The loading overlay takes clicks until it goes.
await page.waitForFunction(() => document.elementFromPoint(100, 100)?.id === 'canvas' && document.elementFromPoint(400, 350)?.id === 'canvas');
await page.waitForTimeout(500);
const cdp = await page.context().newCDPSession(page);

// The DOM's number, the bit in `buttons` and CDP's name of each button.
const BUTTONS = { left: [0, 1], middle: [1, 4], right: [2, 2], back: [3, 8], forward: [4, 16] };
let held = 0;
let at = [0, 0];
async function send(type, button) {
	await cdp.send('Input.dispatchMouseEvent', { type, x: at[0], y: at[1], button: button ?? 'none', buttons: held, clickCount: button ? 1 : 0 });
	await page.waitForTimeout(60);
}
const move = (x, y) => {
	at = [x, y];
	return send('mouseMoved');
};
const down = (button) => {
	held |= BUTTONS[button][1];
	return send('mousePressed', button);
};
const up = (button) => {
	held &= ~BUTTONS[button][1];
	return send('mouseReleased', button);
};
const touch = async (type, points) => {
	await cdp.send('Input.dispatchTouchEvent', { type, touchPoints: points });
	await page.waitForTimeout(60);
};

// Godot's button numbers: 1 left, 2 right, 8 back, 9 forward. Its mask: 1 left, 2 right, 128 back, 256 forward.
const scenarios = [
	{
		name: 'a click on a Button',
		run: async () => {
			await move(400, 350);
			await down('left');
			await up('left');
		},
		want: ['+1 mask=1', '-1 mask=0', 'clicked'],
	},
	{
		name: 'a drag and a chord end once each, when they end',
		run: async () => {
			await move(100, 100);
			await down('left');
			await move(120, 100);
			await down('right');
			await move(140, 100);
			await up('right');
			await move(160, 100);
			await up('left');
			await move(180, 100);
		},
		want: ['+1 mask=1', '+2 mask=3', '-2 mask=1', '-1 mask=0'],
	},
	{
		name: 'back and forward without a release, then a click on a Button',
		swallow: [3, 4],
		run: async () => {
			await move(100, 100);
			await down('back');
			await up('back');
			await move(110, 100);
			await down('forward');
			await up('forward');
			await move(400, 350);
			await down('left');
			await up('left');
		},
		want: ['+8 mask=128', '-8 mask=0', '+9 mask=256', '-9 mask=0', '+1 mask=1', '-1 mask=0', 'clicked'],
	},
	{
		name: 'back twice and a left press with no motion between',
		swallow: [3],
		run: async () => {
			await move(100, 100);
			await down('back');
			await up('back');
			await down('back');
			await up('back');
			await down('left');
			await up('left');
		},
		want: ['+8 mask=128', '-8 mask=0', '+8 mask=128', '-8 mask=0', '+1 mask=1', '-1 mask=0'],
	},
	{
		name: 'a left release lost while right is pressed',
		swallow: [0],
		run: async () => {
			await move(100, 100);
			await down('left');
			await down('right');
			await up('left');
			await up('right');
			await move(120, 100);
		},
		want: ['+1 mask=1', '+2 mask=3', '-1 mask=2', '-2 mask=0'],
	},
	{
		name: 'a touch is not released before it ends',
		run: async () => {
			await touch('touchStart', [{ x: 100, y: 100 }]);
			await touch('touchMove', [{ x: 130, y: 100 }]);
			await move(200, 200);
			await touch('touchMove', [{ x: 160, y: 100 }]);
			await touch('touchEnd', []);
		},
		want: ['+1 mask=1', '-1 mask=0'],
	},
];

let failed = 0;
for (const { name, swallow, run, want } of scenarios) {
	await page.evaluate((buttons) => {
		window.swallowed = buttons;
	}, swallow ?? []);
	await page.waitForTimeout(100);
	lines.length = 0;
	await run();
	await page.waitForTimeout(150);
	const got = lines.filter((l) => l.startsWith('MOUSE ')).map((l) => l.slice(6));
	const pass = got.join(', ') === want.join(', ');
	console.log(`${pass ? 'PASS' : 'FAIL'}  ${name}${pass ? '' : `\n      want: ${want.join(', ')}\n      got:  ${got.join(', ')}`}`);
	failed += pass ? 0 : 1;
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
