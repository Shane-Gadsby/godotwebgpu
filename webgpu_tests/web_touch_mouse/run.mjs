/**
 * Sends touch and mouse input over CDP to ./export in a headed Chrome under Xvfb and checks what the project got
 * (project/main.gd prints one TOUCH line per event). A finger's move must arrive as InputEventScreenDrag only: no
 * InputEventMouseMotion with Input.emulate_mouse_from_touch off, and only the engine's own (DEVICE_ID_EMULATION, -1) with it on.
 * A real mouse must still move the mouse.
 * Usage (from run.sh): node run.mjs. CONTROL=1 serves the export's JS with the touch guard removed, the pre-fix behaviour, which
 * must fail the first two scenarios.
 */
import { createServer } from 'http';
import { existsSync, readFileSync, statSync } from 'fs';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome } from '../lib/launch.mjs';

const dir = join(dirname(fileURLToPath(import.meta.url)), 'export');
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const GUARD = /if\s*\(\s*evt\.pointerType\s*===\s*['"]touch['"]\s*\)\s*\{\s*return;?\s*\}/;
let guardsRemoved = 0;
const server = createServer((req, res) => {
	const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
	if (!existsSync(path) || !statSync(path).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	let body = readFileSync(path);
	if (process.env.CONTROL && extname(path) === '.js') {
		const text = body.toString('utf8');
		if (GUARD.test(text)) {
			guardsRemoved++;
			body = Buffer.from(text.replace(GUARD, ''));
		}
	}
	res.writeHead(200, { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' });
	res.end(body);
});
await new Promise((resolve) => {
	server.listen(0, '127.0.0.1', resolve);
});

const browser = await launchChrome({ mode: 'real', headless: false });
const page = await browser.newPage();
const lines = [];
page.on('console', (msg) => lines.push(msg.text()));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const deadline = Date.now() + 60000;
while (Date.now() < deadline && !lines.some((l) => l.includes('TOUCH ready'))) {
	await page.waitForTimeout(100);
}
if (!lines.some((l) => l.includes('TOUCH ready'))) {
	console.log('FAIL  the project never started');
	await browser.close();
	server.close();
	process.exit(1);
}
if (process.env.CONTROL) {
	console.log(`control: removed the touch guard from ${guardsRemoved} script(s)`);
	if (!guardsRemoved) {
		console.log('FAIL  the control found no guard to remove (the exported JS is shaped differently)');
		process.exit(1);
	}
}
// The loading overlay takes clicks until it goes.
await page.waitForFunction(() => document.elementFromPoint(100, 100)?.id === 'canvas');
await page.waitForTimeout(500);
const cdp = await page.context().newCDPSession(page);
const touch = async (type, points) => {
	await cdp.send('Input.dispatchTouchEvent', { type, touchPoints: points });
	await page.waitForTimeout(60);
};
const drag = async () => {
	await touch('touchStart', [{ x: 100, y: 100, id: 0 }]);
	await touch('touchMove', [{ x: 130, y: 100, id: 0 }]);
	await touch('touchMove', [{ x: 160, y: 110, id: 0 }]);
	await touch('touchMove', [{ x: 190, y: 120, id: 0 }]);
	await touch('touchEnd', []);
};
const count = (got, text) => got.filter((l) => l.startsWith(text)).length;

const scenarios = [
	{
		name: 'emulate_mouse_from_touch off: a touch drag is three screen drags and no mouse motion',
		emulate: false,
		run: drag,
		check: (got) => count(got, 'touch_down') === 1 && count(got, 'touch_up') === 1 && count(got, 'drag') === 3 && count(got, 'mouse_') === 0,
	},
	{
		name: 'emulate_mouse_from_touch on: the mouse events are the engine\'s own, from the touch (device -1), one per move',
		emulate: true,
		run: drag,
		check: (got) =>
			count(got, 'drag') === 3 &&
			count(got, 'mouse_motion') === 3 &&
			got.filter((l) => l.startsWith('mouse_')).every((l) => l.endsWith('dev=-1')) &&
			count(got, 'mouse_down') === 1 &&
			count(got, 'mouse_up') === 1,
	},
	{
		name: 'a real mouse move is still a mouse motion, not an emulated one',
		emulate: false,
		run: async () => {
			for (const x of [300, 320, 340]) {
				await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y: 300, button: 'none', buttons: 0 });
				await page.waitForTimeout(60);
			}
		},
		check: (got) => count(got, 'mouse_motion') === 3 && got.length === 3 && !got.some((l) => l.endsWith('dev=-1')),
	},
];

let failed = 0;
for (const { name, emulate, run, check } of scenarios) {
	await page.evaluate((on) => window.setEmulation(on), emulate);
	await page.waitForTimeout(100);
	lines.length = 0;
	await run();
	await page.waitForTimeout(200);
	const got = lines.filter((l) => l.startsWith('TOUCH ')).map((l) => l.slice(6));
	const pass = check(got);
	console.log(`${pass ? 'PASS' : 'FAIL'}  ${name}${pass ? '' : `\n      got: ${got.join(', ')}`}`);
	failed += pass ? 0 : 1;
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
