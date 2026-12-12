// <input type=file> in an HtmlView on the web: the browser's own file chooser, in real Chrome on the real GPU.
//
//   xvfb-run -a node run_tests.mjs [--out <dir for screenshots>] [--selftest]
//
// Needs out/site from ./export.sh. Headed Chrome (an Xvfb is the hidden display), because a headless Chrome gets only the software adapter
// and loses its device at the first canvas present (pb proc browser-gpu).
//
// A click on the field's button must open the browser's chooser (Playwright's `filechooser` event: the page made an <input type=file> and
// clicked it inside the pointer event's user gesture). Answering it must put the files in the field: the paths are in the engine's file
// system, the engine can read the files back, `input` and `change` fire once each, and a field without `multiple` has a chooser that is not
// multiple. --selftest loads the page with the fields disabled (`?disabled`): no chooser may open, so the first check must FAIL.
// Exit 0 pass, 1 fail, 2 nothing to test (no export).

import { createServer } from 'node:http';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, extname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchChrome } from '../../../../webgpu_tests/lib/launch.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const SITE = join(HERE, 'out', 'site');
const args = process.argv.slice(2);
const OUT = resolve(args.includes('--out') ? args[args.indexOf('--out') + 1] : join(HERE, 'out', 'shots'));
const SELFTEST = args.includes('--selftest');
const VIEW = { width: 640, height: 360 };
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json' };

function serve(root) {
	return new Promise((res) => {
		const server = createServer((req, rsp) => {
			const url = new URL(req.url, 'http://x');
			const file = join(root, url.pathname === '/' ? 'index.html' : url.pathname);
			if (!file.startsWith(root) || !existsSync(file)) {
				rsp.writeHead(404).end();
				return;
			}
			rsp.writeHead(200, { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream' });
			rsp.end(readFileSync(file));
		});
		server.listen(0, '127.0.0.1', () => res(server));
	});
}

let failures = 0;
function check(name, ok, detail = '') {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${name}${detail ? '  ' + detail : ''}`);
	if (!ok) {
		failures++;
	}
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function until(page, fn, what, timeout = 20000) {
	const t0 = Date.now();
	for (;;) {
		const v = await page.evaluate(fn);
		if (v) {
			return v;
		}
		if (Date.now() - t0 > timeout) {
			throw new Error('timed out waiting for ' + what);
		}
		await sleep(100);
	}
}

async function main() {
	if (!existsSync(join(SITE, 'index.html'))) {
		console.log('SKIP: no export in out/site: run ./export.sh first');
		process.exit(2);
	}
	mkdirSync(OUT, { recursive: true });
	const a = join(OUT, 'a.txt');
	const b = join(OUT, 'b.txt');
	writeFileSync(a, 'hello from a');
	writeFileSync(b, 'second file');
	const server = await serve(SITE);
	const base = `http://127.0.0.1:${server.address().port}`;
	const browser = await launchChrome({ mode: 'real', headless: false });
	try {
		const ctx = await browser.newContext({ viewport: VIEW, deviceScaleFactor: 1 });
		const page = await ctx.newPage();
		await page.goto(`${base}/index.html${SELFTEST ? '?disabled' : ''}`);
		await until(page, () => window.__fi && window.__fi.rect_f && window.__fi.rect_f[2] > 0, 'the page to publish its state', 90000);
		await sleep(1000);
		const state = () => page.evaluate(() => window.__fi);
		const s0 = await state();
		const [fx, fy, fw, fh] = s0.rect_f;
		const [mx, my] = s0.rect_m;

		// A quick click must open the chooser: the engine opens it inside the press, and a press and release in one frame lose nothing (board
		// task 305). What did lose it was this test: Playwright switches the browser's chooser interception on some time after
		// page.once('filechooser') returns, a chooser opened before that is a real one no event reports, and the quick click could beat it
		// (the same loss happens on a plain page with no engine). A round trip to the page after registering puts the interception first.
		const listenForChooser = async (p_callback) => {
			page.once('filechooser', p_callback);
			await page.evaluate(() => 0);
			await sleep(50);
		};

		// The single field: a press on its button opens a chooser that is not multiple.
		let chooser = null;
		// A loaded machine can take seconds to reach the engine frame that opens the chooser: wait for it, not a fixed time.
		const waitForChooser = async (p_timeout = 15000) => {
			const end = Date.now() + p_timeout;
			while (chooser === null && Date.now() < end) {
				await sleep(100); // eslint-disable-line no-await-in-loop
			}
		};
		await listenForChooser((c) => (chooser = c));
		await page.mouse.click(fx + 30, fy + fh / 2); // A quick click: press and release back to back (board task 305).
		await (SELFTEST ? sleep(2500) : waitForChooser());
		check('a click on the button opens the browser\'s chooser', chooser !== null);
		if (SELFTEST) {
			console.log(failures ? 'selftest: the check fails with no chooser opened, as it must' : 'selftest: BROKEN, the check passed with disabled fields');
			process.exit(failures ? 0 : 1);
		}
		if (chooser) {
			check('the single field\'s chooser is not multiple', chooser.isMultiple() === false);
			await chooser.setFiles(a);
			await until(page, () => window.__fi.f.length === 1, 'the file to arrive', 15000);
			const s = await state();
			check('the file is in the field, under its own name', s.f[0].name === 'a.txt', JSON.stringify(s.f[0].path));
			check('the engine can read what was chosen', s.f[0].text === 'hello from a' && s.f[0].length === 12, JSON.stringify(s.f[0].text));
			check('input and change fired once each', s.events.filter((e) => e === 'f:input').length === 1 && s.events.filter((e) => e === 'f:change').length === 1, JSON.stringify(s.events));
			await page.screenshot({ path: join(OUT, 'web-file-chosen.png') });
		}

		// The multiple field takes two files.
		chooser = null;
		await listenForChooser((c) => (chooser = c));
		await page.mouse.click(mx + 30, my + fh / 2); // A quick click: press and release back to back (board task 305).
		await waitForChooser();
		check('the multiple field opens a multiple chooser', chooser !== null && chooser.isMultiple() === true);
		if (chooser) {
			await chooser.setFiles([a, b]);
			await until(page, () => window.__fi.m.length === 2, 'the files to arrive', 15000);
			const s = await state();
			check('both files are in the field', s.m.map((f) => f.name).join() === 'a.txt,b.txt' && s.m[1].text === 'second file', JSON.stringify(s.m.map((f) => f.name)));
			await page.screenshot({ path: join(OUT, 'web-files-chosen.png') });
		}
	} finally {
		await browser.close();
		server.close();
	}
	process.exit(failures ? 1 : 0);
}

main().catch((e) => {
	console.error(e);
	process.exit(1);
});
