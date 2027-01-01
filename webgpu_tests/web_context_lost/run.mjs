// A lost WebGL context in the WebGL 2 export (task 835): no blocking alert, the game keeps running and can save, and once the browser
// restores the context the page reloads once and draws the same picture. A second loss soon after offers a button instead of reloading
// again, and a page that cancels the event keeps the game.
//
//   run.sh <webgl template zip> <work dir> [editor]      (exports ./project, then runs this under xvfb-run)
//   node run.mjs --dir <site>
import { serve, arg, sleep } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });

const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};

// Keeps the context and its lose-context extension reachable, and counts the page's loads.
const init = () => {
	window.__boots = Number(sessionStorage.getItem('boots') || 0) + 1;
	sessionStorage.setItem('boots', String(window.__boots));
	const get = HTMLCanvasElement.prototype.getContext;
	HTMLCanvasElement.prototype.getContext = function (...a) {
		const gl = get.apply(this, a);
		if (a[0] === 'webgl2' && gl && this.id === 'canvas') {
			window.__gl = gl;
			window.__lose = gl.getExtension('WEBGL_lose_context');
		}
		return gl;
	};
};

// Screen pixel and colour: the texture (2D), the canvas shader, the standard material (3D), the spatial shader.
const PROBES = [
	['texture, left half', 64, 80, [255, 0, 0]],
	['texture, right half', 96, 80, [255, 255, 0]],
	['canvas shader', 570, 70, [0, 255, 255]],
	['textured box', 250, 227, [0, 0, 255]],
	['shader triangle', 390, 240, [0, 255, 0]],
];

async function open() {
	const page = await browser.newPage({ viewport: { width: 640, height: 360 }, deviceScaleFactor: 1 });
	const seen = { dialogs: [], errors: [], logs: [] };
	page.on('dialog', (d) => {
		seen.dialogs.push(d.message());
		d.dismiss().catch(() => {});
	});
	page.on('pageerror', (e) => seen.errors.push(e.message));
	page.on('console', (m) => {
		if (!m.location().url.endsWith('/favicon.ico')) {
			(m.type() === 'error' ? seen.errors : seen.logs).push(m.text());
		}
	});
	await page.addInitScript(init);
	return { page, seen };
}

async function ready(page, boots) {
	await page.waitForFunction((n) => window.__boots === n && window.gameReady === true, boots, { timeout: 120000 });
	await sleep(1000);
}

async function picture(page, when) {
	const shot = decodePng(await page.screenshot());
	for (const [name, x, y, want] of PROBES) {
		const i = (y * shot.width + x) * 4;
		const got = [shot.data[i], shot.data[i + 1], shot.data[i + 2]];
		check(got.every((v, k) => Math.abs(v - want[k]) < 40), `${when}: ${name} at ${x},${y} is ${got} (want ${want})`);
	}
}

const overlay = (page) => page.evaluate(() => {
	const o = document.getElementById('webgpu-device-lost');
	return o && getComputedStyle(o).display !== 'none' ? o.textContent.trim().replace(/\s+/g, ' ') : '';
});

const state = (page) => page.evaluate(() => ({ boots: window.__boots, frames: window.gameFrames, lost: window.__gl.isContextLost() }));

async function lose(page) {
	await page.evaluate(() => window.__lose.loseContext());
	await sleep(1500);
}

const restore = (page) => page.evaluate(() => window.__lose.restoreContext());

try {
	// Loss and restore with the default shell.
	{
		const { page, seen } = await open();
		await page.goto(`${url}index.html`);
		await ready(page, 1);
		await picture(page, 'before the loss');
		await lose(page);
		check(seen.dialogs.length === 0, `no alert at the loss (${seen.dialogs.join(' | ')})`);
		const a = await state(page);
		await sleep(1000);
		const b = await state(page);
		check(a.lost && b.frames > a.frames + 10, `the game keeps running while lost (frames ${a.frames} to ${b.frames})`);
		check((await overlay(page)).includes('graphics'), `the overlay shows: "${await overlay(page)}"`);
		await restore(page);
		await ready(page, 2).then(() => check(true, 'the page reloaded once after the restore'), () => check(false, 'the page reloaded after the restore'));
		await picture(page, 'after the restore');
		check(await page.evaluate(() => window.saveFound === 'saved at the loss'), 'what the game saved at the loss is there after the reload');
		check((await overlay(page)) === '', 'no overlay after the reload');
		const c = await state(page);
		await sleep(1000);
		check((await state(page)).frames > c.frames + 10, 'the game runs after the reload');
		check(seen.errors.length === 0, `no console errors ${seen.errors.slice(0, 4).join(' | ')}`);

		// A second loss soon after: no reload loop, a button instead.
		await lose(page);
		await restore(page);
		await sleep(4000);
		check((await state(page)).boots === 2, 'a second loss within a minute does not reload by itself');
		const text = await overlay(page);
		check(text.includes('Reload'), `it offers a reload: "${text}"`);
		if (text) {
			await page.click('#webgpu-device-lost-reload');
			await ready(page, 3);
			await picture(page, 'after the button');
		}
		await page.close();
	}
	// A page that cancels the event keeps the game.
	{
		const { page, seen } = await open();
		await page.addInitScript(() => window.addEventListener('godot-webgl-context-lost', (e) => e.preventDefault()));
		await page.goto(`${url}index.html`);
		await ready(page, 1);
		await lose(page);
		await restore(page);
		await sleep(4000);
		const s = await state(page);
		await sleep(1000);
		check(s.boots === 1 && (await state(page)).frames > s.frames + 10, 'a cancelled event: no reload, and the game still runs');
		check((await overlay(page)) === '', 'a cancelled event: no overlay');
		check(seen.dialogs.length === 0, 'a cancelled event: no alert');
		await page.close();
	}
	// A custom shell without the onWebGLContextLost hook: the same reload, and the alert only when the page cannot mend itself.
	{
		const { page, seen } = await open();
		await page.route('**/index.html', async (route) => {
			const response = await route.fetch();
			const html = (await response.text()).replace("'onWebGLContextLost': showContextLostOverlay,", '');
			await route.fulfill({ response, body: html });
		});
		await page.goto(`${url}index.html`);
		await ready(page, 1);
		await lose(page);
		await restore(page);
		await ready(page, 2);
		check(seen.dialogs.length === 0 && (await overlay(page)) === '', 'no hook: reloaded on restore, no alert, no overlay');
		await lose(page);
		check(seen.dialogs.length === 1, `no hook: a second loss says so (${seen.dialogs.join(' | ')})`);
		await page.close();
	}
} catch (e) {
	check(false, `the run finished: ${e.message.split('\n')[0]}`);
}
await browser.close();
server.close();
console.log(failures.length ? `web context lost: ${failures.length} FAILED` : 'web context lost: passed');
process.exit(failures.length ? 1 : 0);
