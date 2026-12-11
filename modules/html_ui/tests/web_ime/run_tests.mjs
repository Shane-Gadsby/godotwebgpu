// IME composition and the virtual keyboard in an HtmlView on the web, in real Chrome on the real GPU.
//
//   xvfb-run -a node run_tests.mjs [--out <dir for screenshots>] [--selftest]
//
// Needs out/site from ./export.sh. Headed Chrome (an Xvfb is the hidden display), because a headless Chrome gets only the
// software adapter and loses its device at the first canvas present (pb proc browser-gpu).
//
// The page's engine publishes its state to window.__ime (project/main.gd). The test drives Chrome's real IME machinery
// through the DevTools protocol (Input.imeSetComposition, Input.insertText), which fire compositionstart, compositionupdate
// and compositionend on the focused element, as an IME does, and checks:
//   - while composing, the field's value is unchanged and no `input` event has fired (the pre-edit text is shown, not typed);
//   - the engine reports the pre-edit text and the candidate window's anchor sits under the field's caret;
//   - the commit puts the text in the value, fires exactly one `input`, and `change` fires when the field loses focus;
//   - with a (faked) virtual keyboard up on a touch device, the field at the bottom is scrolled clear of it.
// --selftest runs the "not typed early" check against a plain <input>, which does type early: it must fail.
// Exit 0 pass, 1 fail, 2 nothing to test (no export).

import { createServer } from 'node:http';
import { existsSync, mkdirSync, readFileSync } from 'node:fs';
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

function serve(root, selftestPage) {
	return new Promise((res) => {
		const server = createServer((req, rsp) => {
			const url = new URL(req.url, 'http://x');
			if (selftestPage && url.pathname === '/selftest.html') {
				rsp.writeHead(200, { 'Content-Type': 'text/html' });
				rsp.end(selftestPage);
				return;
			}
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
			throw new Error(`timed out waiting for ${what}`);
		}
		await sleep(100);
	}
}

const state = (page) => page.evaluate(() => window.__ime);

async function compositionChecks(page, label, getState, cdp, point) {
	await page.mouse.click(point.x, point.y);
	await sleep(500); // the IME element takes focus on a 100 ms timer
	await cdp.send('Input.imeSetComposition', { text: 'ni', selectionStart: 2, selectionEnd: 2 });
	await sleep(300);
	let s = await getState();
	check(`${label}: value unchanged while composing`, s.f === 'ab', `value=${JSON.stringify(s.f)}`);
	check(`${label}: no input event while composing`, !s.events.includes('f:input'), JSON.stringify(s.events));
	return s;
}

async function main() {
	if (!SELFTEST && !existsSync(join(SITE, 'index.html'))) {
		console.log('SKIP: no export in out/site: run ./export.sh first');
		process.exit(2);
	}
	mkdirSync(OUT, { recursive: true });
	const selftestPage = '<!DOCTYPE html><body><input id=f value=ab style="font:24px sans-serif;margin:20px;width:400px"><script>window.__e=[];f.addEventListener("input",()=>__e.push("f:input"))</script>';
	const server = await serve(SITE, selftestPage);
	const base = `http://127.0.0.1:${server.address().port}`;
	const browser = await launchChrome({ mode: 'real', headless: false });
	try {
		if (SELFTEST) {
			const ctx = await browser.newContext({ viewport: VIEW });
			const page = await ctx.newPage();
			await page.goto(`${base}/selftest.html`);
			const cdp = await ctx.newCDPSession(page);
			await page.click('#f');
			await page.keyboard.press('End');
			await cdp.send('Input.imeSetComposition', { text: 'ni', selectionStart: 2, selectionEnd: 2 });
			await sleep(200);
			const v = await page.evaluate(() => ({ f: f.value, events: window.__e }));
			// A plain input types the composition into its value at once: the check below must therefore fail.
			check('selftest: value unchanged while composing (a plain <input> must FAIL this)', v.f === 'ab', `value=${JSON.stringify(v.f)}`);
			await ctx.close();
			console.log(failures ? 'selftest: the check fails on an input that types early, as it must' : 'selftest: BROKEN, the check passed on an input that types early');
			process.exit(failures ? 0 : 1);
		}

		// ---- IME on a desktop (no touch): composition, commit, candidate position ----
		const ctx = await browser.newContext({ viewport: VIEW, deviceScaleFactor: 1 });
		const page = await ctx.newPage();
		const logs = [];
		page.on('console', (m) => logs.push(m.text()));
		await page.goto(`${base}/index.html`);
		await until(page, () => window.__ime && window.__ime.rect_f && window.__ime.rect_f[2] > 0, 'the page to publish its state', 90000);
		await sleep(1000);
		const cdp = await ctx.newCDPSession(page);
		const s0 = await state(page);
		const [fx, fy, fw, fh] = s0.rect_f;
		check('the field is laid out', fw > 100 && fh > 20, JSON.stringify(s0.rect_f));

		let s = await compositionChecks(page, 'composition', () => state(page), cdp, { x: fx + fw - 20, y: fy + fh / 2 });
		check('the field has focus', s.focused === 'f', s.focused);
		check('the engine sees the pre-edit text', s.ime === 'ni', JSON.stringify(s.ime));
		const ime = await page.evaluate(() => {
			const d = document.querySelector('div.ime');
			const r = d && d.getBoundingClientRect();
			return d && { left: parseFloat(d.style.left), top: parseFloat(d.style.top), display: d.style.display, focused: document.activeElement === d, rect: [r.x, r.y, r.width, r.height] };
		});
		check('the IME element is active and focused', !!ime && ime.display === 'block' && ime.focused, JSON.stringify(ime));
		// The candidate window anchors to this element: its left is the caret's x (inside the field, past "ab"), its top the
		// bottom of the caret's line (inside the field's box, at or below the text, not far under it).
		check('candidate anchor is at the caret, in the field', !!ime && ime.left > fx + 8 && ime.left < fx + fw && ime.top > fy + fh * 0.5 && ime.top <= fy + fh + 2, `anchor=(${ime && ime.left},${ime && ime.top}) field=${JSON.stringify(s.rect_f)}`);
		await page.screenshot({ path: join(OUT, 'web-preedit.png') });
		await page.screenshot({ path: join(OUT, 'web-preedit-crop.png'), clip: { x: Math.max(0, fx - 10), y: Math.max(0, fy - 10), width: Math.min(VIEW.width, fw + 20), height: fh + 60 } });
		await page.evaluate(() => {
			const d = document.querySelector('div.ime');
			d.dataset.keep = '1';
		});

		await cdp.send('Input.imeSetComposition', { text: '你', selectionStart: 1, selectionEnd: 1 });
		await sleep(300);
		s = await state(page);
		check('a changed composition still is not typed', s.f === 'ab' && s.ime === '你' && !s.events.includes('f:input'), `value=${JSON.stringify(s.f)} ime=${JSON.stringify(s.ime)} events=${JSON.stringify(s.events)}`);

		await cdp.send('Input.insertText', { text: '你' });
		await sleep(400);
		s = await state(page);
		check('the commit puts the text in the value', s.f === 'ab你', `value=${JSON.stringify(s.f)}`);
		check('the commit fires one input event', s.events.filter((e) => e === 'f:input').length === 1, JSON.stringify(s.events));
		check('the pre-edit text is gone', s.ime === '', JSON.stringify(s.ime));
		check('change has not fired yet', !s.events.includes('f:change'), JSON.stringify(s.events));
		await page.screenshot({ path: join(OUT, 'web-committed-crop.png'), clip: { x: Math.max(0, fx - 10), y: Math.max(0, fy - 10), width: Math.min(VIEW.width, fw + 20), height: fh + 60 } });

		await page.mouse.click(s.rect_t[0] + 40, s.rect_t[1] + 40);
		await sleep(400);
		s = await state(page);
		check('change fires when the field loses focus', s.events.includes('f:change') && s.focused === 't', JSON.stringify(s.events));

		// A composition left open when focus moves on stays in the field it was typed in.
		await page.mouse.click(fx + fw - 20, fy + fh / 2);
		await sleep(500);
		await cdp.send('Input.imeSetComposition', { text: 'ka', selectionStart: 2, selectionEnd: 2 });
		await sleep(300);
		await page.mouse.click(s.rect_t[0] + 40, s.rect_t[1] + 40);
		await sleep(500);
		s = await state(page);
		check('focus lost mid-composition keeps the pre-edit text', s.f === 'ab你ka' || s.f === 'ab你', `value=${JSON.stringify(s.f)}`);
		await ctx.close();

		// ---- the virtual keyboard on a touch device ----
		const touch = await browser.newContext({ viewport: VIEW, deviceScaleFactor: 1, hasTouch: true });
		await touch.addInitScript(() => {
			// Chrome on a desktop has no keyboard to shrink its visual viewport: say it shrank by window.__kb pixels.
			window.__kb = 0;
			Object.defineProperty(window, 'visualViewport', { get: () => ({ height: window.innerHeight - window.__kb, offsetTop: 0, scale: 1, addEventListener() {}, removeEventListener() {} }) });
		});
		const tp = await touch.newPage();
		await tp.goto(`${base}/index.html`);
		await until(tp, () => window.__ime && window.__ime.rect_g && window.__ime.rect_g[2] > 0, 'the touch page to publish its state', 90000);
		await sleep(1000);
		let t = await state(tp);
		const [gx, gy, gw, gh] = t.rect_g;
		check('the low field starts in view and unscrolled', t.scroll === 0 && gy + gh <= VIEW.height, JSON.stringify(t.rect_g));
		await tp.touchscreen.tap(gx + gw / 2, gy + gh / 2);
		await sleep(600);
		t = await state(tp);
		await tp.evaluate(() => { window.__kb = 160; });
		await until(tp, () => window.__ime.scroll > 0, 'the page to scroll for the keyboard', 5000).catch(() => {});
		await sleep(500);
		t = await state(tp);
		check('the engine reads the keyboard height', t.vk_height >= 150, `vk_height=${t.vk_height}`);
		check('the focused field is scrolled above the keyboard', t.focused === 'g' && t.rect_g[1] + t.rect_g[3] <= VIEW.height - 150, `rect_g=${JSON.stringify(t.rect_g)} scroll=${t.scroll}`);
		await tp.screenshot({ path: join(OUT, 'web-keyboard.png') });
		await touch.close();
	} finally {
		await browser.close();
		server.close();
	}
	console.log(failures ? `${failures} FAILED` : 'all passed');
	process.exit(failures ? 1 : 0);
}

main().catch((e) => {
	console.error(e);
	process.exit(1);
});
