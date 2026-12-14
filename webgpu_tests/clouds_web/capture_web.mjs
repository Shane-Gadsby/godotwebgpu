// The web half of the volumetric clouds parity check (TASKS.md 2.80, "On the web"): serves an export of project/, drives it
// in real-GPU Chrome and saves a PNG per shot, named as run_native.sh names them (or, with --video N, N frames).
//
//   xvfb-run -a -s "-screen 0 1920x1080x24" node capture_web.mjs --dir <export dir> --out <png dir> [--shots a,b] [--quality 0..4] [--video N]
//
// --video N holds the engine's frame loop (requestAnimationFrame is queued by an init script) and releases it one frame
// at a time, taking a screenshot after each, so frame f of the page is frame f of the native run whatever the machine's
// speed: the clouds' temporal history sees the same motion per frame, and any reprojection artefact is the renderer's.
//
// Hold the GPU lock for the run. Exits 1 when the engine logs an error, a validation error appears, a shot is black, the
// clouds are not supported in the running engine, or the export's setting does not carry the clouds' bits.
import { createServer } from 'http';
import { readFileSync, existsSync, statSync, mkdirSync } from 'fs';
import { join, extname, resolve } from 'path';
import { launchBrowser, assertRealAdapter } from '../lib/launch.mjs';

const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i !== -1 ? process.argv[i + 1] : d; };
const DIR = resolve(arg('dir'));
const OUT = resolve(arg('out'));
const SHOTS = arg('shots', 'cumulus_noon,overcast,sunset,shadows').split(',').filter(Boolean);
const QUALITY = arg('quality', null);
const VIDEO = +arg('video', 0);
const EXPECT = arg('expect', 'clouds'); // 'clouds' (the default) or 'none': a project without clouds must not have them.
mkdirSync(OUT, { recursive: true });

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
const server = createServer((q, r) => {
	const p = decodeURIComponent(q.url.split('?')[0]); const f = join(DIR, p === '/' ? 'index.html' : p);
	if (!existsSync(f) || !statSync(f).isFile()) { r.writeHead(404); r.end(); return; }
	r.writeHead(200, { 'Content-Type': MIME[extname(f)] || 'application/octet-stream', 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
	r.end(readFileSync(f));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}/`;

const browser = await launchBrowser('chrome', { mode: 'real', headless: false });
const page = await browser.newPage({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: 1 });
const problems = [];
page.on('console', (m) => {
	const t = m.text();
	if (m.type() === 'error' || /SHADER ERROR|validation/i.test(t)) { problems.push(t.slice(0, 300)); console.log('[console]', t.slice(0, 300)); }
});
page.on('pageerror', (e) => { problems.push(String(e)); console.log('[pageerror]', String(e).slice(0, 300)); });
// Every WGSL module the engine hands to createShaderModule, to prove the gate: the cloud shadow's texture in a scene shader
// and the cloud passes' own shaders exist exactly when the project uses clouds.
await page.addInitScript(() => {
	const c = GPUDevice.prototype.createShaderModule;
	const seen = (window.__wgsl = { modules: 0, cloudShadowTexture: 0, cloudPasses: 0, aerialTexture: 0 });
	GPUDevice.prototype.createShaderModule = function (d) {
		const code = (d && d.code) || '';
		seen.modules++;
		if (/\bcloud_shadow_texture\b/.test(code)) seen.cloudShadowTexture++;
		if (/\bweather_tex\b/.test(code) || /\bcloud_dist\b/.test(code)) seen.cloudPasses++;
		if (/\batmosphere_aerial_texture\b/.test(code)) seen.aerialTexture++;
		return c.call(this, d);
	};
});
if (VIDEO) {
	// Queue the engine's animation frames until the harness lets one through.
	await page.addInitScript(() => {
		const real = window.requestAnimationFrame.bind(window);
		window.__held = [];
		window.__hold = false;
		window.requestAnimationFrame = (cb) => {
			if (!window.__hold) return real(cb);
			return window.__held.push(cb);
		};
		window.__releaseOne = () => { const cb = window.__held.shift(); if (cb) real(cb); return !!cb; };
	});
}

await page.goto(base, { waitUntil: 'load' });
console.log('adapter', JSON.stringify(await assertRealAdapter(page, { minSampledTextures: 48, label: 'clouds_web' })));
await page.goto(base + 'index.html', { waitUntil: 'load' });
await page.waitForFunction(() => window.cloudReady === true, null, { timeout: 120000 });
const setting = await page.evaluate(() => window.cloudSetting);
const supported = await page.evaluate(() => window.cloudSupported);
console.log(`scene_feature_textures setting in the running project: ${setting}; is_volumetric_clouds_supported: ${supported}`);

const frames = async (n) => {
	const start = await page.evaluate(() => window.cloudDraws);
	await page.waitForFunction((t) => window.cloudDraws >= t, start + n, { timeout: 60000 });
};
// page.screenshot, not a locator's: a locator waits for the element to be stable across animation frames, which the video's hold never lets through.
const snap = async (file) => { await page.screenshot({ path: join(OUT, file), clip: { x: 0, y: 0, width: 1280, height: 720 } }); };

if (QUALITY !== null) await page.evaluate((q) => window.cloudQuality(+q), QUALITY);
if (EXPECT === 'clouds') {
	if (!supported) problems.push('the clouds are not supported in the running engine');
	if (setting < 0 || (setting & 3) !== 3) problems.push(`the setting ${setting} lacks the aerial perspective and cloud shadow bits`);
} else {
	if (supported) problems.push('a project without clouds got them');
	if (setting !== -1 && (setting & 2) !== 0) problems.push(`the setting ${setting} has the cloud shadow bit`);
}
await frames(60);
if (!VIDEO) {
	for (const s of SHOTS) {
		await page.evaluate((n) => window.cloudShot(n), s);
		await frames(40);
		await snap(`${s}.png`);
		console.log('SHOT', s);
	}
} else {
	await page.evaluate(() => { window.__hold = true; window.cloudVideoStart(); });
	// The frame already queued runs state 0 (video_frame 0 in its _process) and then asks for the next one, which is held.
	for (let f = 0; f < VIDEO; f++) {
		await page.waitForFunction(() => window.__held.length > 0, null, { timeout: 30000, polling: 20 });
		await page.waitForTimeout(40); // the frame reaches the compositor
		await snap(`video_${String(f).padStart(4, '0')}.png`);
		const before = await page.evaluate(() => window.cloudDraws);
		await page.evaluate(() => window.__releaseOne());
		await page.waitForFunction((t) => window.cloudDraws > t, before, { timeout: 30000, polling: 20 });
	}
	await page.evaluate(() => { window.__hold = false; while (window.__releaseOne()); });
}
// Shaders the engine had to translate at load time instead of finding them baked: a gap in the export-time bake.
const stats = await page.evaluate(() => { const s = globalThis.godotWebGPUShaderStats; return s ? { baked: s.baked, translated: s.translated, names: s.translatedShaders } : null; });
console.log('shader sources:', JSON.stringify(stats));
const wgsl = await page.evaluate(() => window.__wgsl);
console.log('WGSL modules created:', JSON.stringify(wgsl));
if (EXPECT === 'clouds') {
	if (wgsl.cloudShadowTexture === 0) problems.push('no scene shader declares the cloud shadow texture');
	if (wgsl.cloudPasses === 0) problems.push('no cloud pass shader was created');
} else {
	if (wgsl.cloudShadowTexture !== 0) problems.push(`${wgsl.cloudShadowTexture} scene shader(s) declare the cloud shadow texture in a project without clouds`);
	if (wgsl.cloudPasses !== 0) problems.push(`${wgsl.cloudPasses} cloud pass shader(s) were created in a project without clouds`);
}
await browser.close();
server.close();
if (problems.length) { console.log(`FAIL: ${problems.length} problem(s): ${problems.join(' | ').slice(0, 600)}`); process.exit(1); }
console.log('CLOUDS_DONE');
