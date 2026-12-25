// Reads the shadow atlases, clears and filter of exported pages from their GL calls, and times them.
//   node run.mjs --mode check --out <dir> <defaults> <handset> <webtag>    assert the resolved defaults
//   node run.mjs --mode count|time|shot --out <dir> <export dir>...        print each export's numbers (time: uncapped,
//                                                                          with a "BENCH {...}" line for bq)
// Run under xvfb-run: Chrome is headed, on the real GPU.
import { createReadStream, existsSync, mkdirSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { basename, extname, join, resolve } from 'node:path';
import { launchChrome } from '../lib/launch.mjs';

const argv = process.argv.slice(2);
const arg = (name, fallback) => {
	const i = argv.indexOf(`--${name}`);
	return i < 0 ? fallback : argv.splice(i, 2)[1];
};
const mode = arg('mode', 'count');
const out = resolve(arg('out', '.'));
const seconds = Number(arg('seconds', 6));
mkdirSync(out, { recursive: true });
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };

// Installed before the page's scripts. A framebuffer with a depth attachment and no color one is a shadow map.
function hooks() {
	const P = WebGL2RenderingContext.prototype;
	const s = window.__shadow = { textures: new Map(), fbos: new Map(), frames: [], pcf5: 0, pcf13: 0, timer: false, record: false };
	const bound = {};
	let gl = null;
	let ext = null;
	let drawFbo = null;
	let query = null;
	let pending = [];
	let frame = { clears: 0, texels: 0, id: 0 };
	const wrap = (name, fn) => {
		const orig = P[name];
		P[name] = function (...a) {
			if (!gl) {
				gl = this;
				ext = gl.getExtension('EXT_disjoint_timer_query_webgl2');
				s.timer = !!ext;
			}
			return fn.call(this, orig, ...a);
		};
	};
	const isShadow = (f) => {
		const info = f && s.fbos.get(f);
		return !!(info && info.depth && !info.color);
	};
	wrap('bindTexture', function (orig, target, tex) {
		bound[target] = tex;
		return orig.call(this, target, tex);
	});
	wrap('texImage2D', function (orig, ...a) {
		const [target, level, format, w, h] = a;
		if (level === 0 && (format === this.DEPTH_COMPONENT16 || format === this.DEPTH_COMPONENT24)) {
			const cube = target >= this.TEXTURE_CUBE_MAP_POSITIVE_X && target <= this.TEXTURE_CUBE_MAP_NEGATIVE_Z;
			const tex = bound[cube ? this.TEXTURE_CUBE_MAP : target];
			const t = s.textures.get(tex) || { w, h, bytes: 0 };
			t.w = w;
			t.h = h;
			t.bytes += w * h * (format === this.DEPTH_COMPONENT16 ? 2 : 4);
			s.textures.set(tex, t);
		}
		return orig.apply(this, a);
	});
	wrap('framebufferTexture2D', function (orig, target, attachment, textarget, tex, level) {
		if (drawFbo) {
			const info = s.fbos.get(drawFbo) || {};
			if (attachment === this.DEPTH_ATTACHMENT) {
				info.depth = tex;
			} else if (attachment === this.COLOR_ATTACHMENT0) {
				info.color = !!tex;
			}
			s.fbos.set(drawFbo, info);
		}
		return orig.call(this, target, attachment, textarget, tex, level);
	});
	const switchQuery = (label) => {
		if (!ext || !s.record) {
			return;
		}
		if (query) {
			gl.endQuery(ext.TIME_ELAPSED_EXT);
		}
		query = null;
		if (label !== null) {
			query = gl.createQuery();
			gl.beginQuery(ext.TIME_ELAPSED_EXT, query);
			pending.push({ query, label, frame: frame.id });
		}
	};
	wrap('bindFramebuffer', function (orig, target, fbo) {
		const r = orig.call(this, target, fbo);
		if (target !== this.READ_FRAMEBUFFER) {
			const changed = isShadow(drawFbo) !== isShadow(fbo);
			drawFbo = fbo;
			if (changed) {
				switchQuery(isShadow(fbo) ? 'shadow' : 'rest');
			}
		}
		return r;
	});
	wrap('clear', function (orig, mask) {
		if (isShadow(drawFbo) && (mask & this.DEPTH_BUFFER_BIT)) {
			const t = s.textures.get(s.fbos.get(drawFbo).depth);
			frame.clears++;
			frame.texels += t ? t.w * t.h : 0;
		}
		return orig.call(this, mask);
	});
	wrap('shaderSource', function (orig, shader, source) {
		if (/^#define SHADOW_MODE_PCF_5\b/m.test(source)) {
			s.pcf5++;
		}
		if (/^#define SHADOW_MODE_PCF_13\b/m.test(source)) {
			s.pcf13++;
		}
		return orig.call(this, shader, source);
	});
	const times = new Map();
	const poll = () => {
		if (!ext) {
			return;
		}
		const disjoint = gl.getParameter(ext.GPU_DISJOINT_EXT);
		pending = pending.filter((p) => {
			if (p.query === query || !gl.getQueryParameter(p.query, gl.QUERY_RESULT_AVAILABLE)) {
				return true;
			}
			if (!disjoint) {
				const t = times.get(p.frame) || { shadow: 0, rest: 0 };
				t[p.label] += gl.getQueryParameter(p.query, gl.QUERY_RESULT) / 1e6;
				times.set(p.frame, t);
			}
			gl.deleteQuery(p.query);
			return false;
		});
	};
	s.times = () => [...times.values()];
	const raf = window.requestAnimationFrame.bind(window);
	let last = 0;
	window.requestAnimationFrame = (cb) => raf((now) => {
		switchQuery('rest');
		cb(now);
		switchQuery(null);
		if (s.record) {
			frame.interval = last ? now - last : 0;
			s.frames.push(frame);
			last = now;
		}
		poll();
		frame = { clears: 0, texels: 0, id: frame.id + 1 };
	});
}

const median = (v) => {
	const s = [...v].sort((a, b) => a - b);
	return s.length ? s[Math.floor(s.length / 2)] : 0;
};
const mean = (v) => v.reduce((a, b) => a + b, 0) / (v.length || 1);

async function run(dir) {
	const root = resolve(dir);
	const server = createServer((req, res) => {
		const path = join(root, decodeURIComponent(new URL(req.url, 'http://x').pathname));
		const file = path.endsWith('/') ? join(path, 'index.html') : path;
		if (!file.startsWith(root) || !existsSync(file)) {
			res.writeHead(404).end();
			return;
		}
		res.writeHead(200, { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream' });
		createReadStream(file).pipe(res);
	});
	await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
	const uncapped = mode === 'time' ? ['--disable-gpu-vsync', '--disable-frame-rate-limit'] : [];
	const browser = await launchChrome({ mode: 'real', webglOnGpu: true, args: uncapped });
	try {
		const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
		const log = [];
		page.on('console', (m) => log.push(m.text()));
		page.on('pageerror', (e) => log.push(`pageerror ${e}`));
		await page.addInitScript(hooks);
		await page.goto(`http://127.0.0.1:${server.address().port}/index.html${mode === 'shot' ? '' : '?anim'}`);
		const deadline = Date.now() + 60000;
		while (!log.some((l) => l.startsWith('SHADOWS') || l.includes('BENCH_READY'))) {
			if (Date.now() > deadline) {
				throw new Error(`the scene did not start:\n${log.join('\n')}`);
			}
			await page.waitForTimeout(100);
		}
		await page.waitForTimeout(mode === 'time' ? 6000 : 1500);
		const renderer = await page.evaluate(() => {
			const g = document.createElement('canvas').getContext('webgl2');
			const info = g.getExtension('WEBGL_debug_renderer_info');
			return info ? g.getParameter(info.UNMASKED_RENDERER_WEBGL) : 'unknown';
		});
		if (/swiftshader|llvmpipe|software/i.test(renderer)) {
			throw new Error(`software adapter: ${renderer}`);
		}
		await page.evaluate(() => (window.__shadow.record = true));
		await page.waitForTimeout(seconds * 1000);
		if (mode === 'shot') {
			await page.locator('canvas').screenshot({ path: join(out, `${basename(root)}.png`) });
		}
		const r = await page.evaluate(() => {
			const s = window.__shadow;
			s.record = false;
			const attached = new Set([...s.fbos.values()].filter((f) => f.depth && !f.color).map((f) => f.depth));
			const maps = [...attached].map((t) => s.textures.get(t)).filter(Boolean);
			return { maps, frames: s.frames, pcf5: s.pcf5, pcf13: s.pcf13, timer: s.timer, times: s.times() };
		});
		const line = log.find((l) => l.startsWith('SHADOWS')) || '';
		const frames = r.frames.slice(2);
		return {
			name: basename(root),
			renderer,
			positional_atlas: Number((line.match(/positional_atlas=(\d+)/) || [])[1] || 0),
			mobile: (line.match(/mobile=(\w+)/) || [])[1],
			shadow_map_sizes: [...new Set(r.maps.map((m) => m.w))].sort((a, b) => b - a),
			shadow_map_mib: r.maps.reduce((a, m) => a + m.bytes, 0) / 1048576,
			shadow_clears_per_frame: mean(frames.map((f) => f.clears)),
			shadow_mtexels_cleared_per_frame: mean(frames.map((f) => f.texels)) / 1e6,
			pcf5_shaders: r.pcf5,
			pcf13_shaders: r.pcf13,
			frame_ms: mean(frames.map((f) => f.interval).filter(Boolean)),
			gpu_shadow_ms: r.timer ? median(r.times.map((t) => t.shadow)) : null,
			gpu_frame_ms: r.timer ? median(r.times.map((t) => t.shadow + t.rest)) : null,
			timed_frames: r.times.length,
		};
	} finally {
		await browser.close();
		server.close();
	}
}

const results = [];
for (const dir of argv) {
	results.push(await run(dir));
}
for (const r of results) {
	console.log(JSON.stringify(r));
}
writeFileSync(join(out, `${mode}.json`), JSON.stringify(results, null, 1));
if (mode === 'time') {
	// The line the build queue's bench jobs read, keyed by export folder.
	console.log(`BENCH ${JSON.stringify(Object.fromEntries(results.map((r) => [r.name, r])))}`);
}

if (mode === 'check') {
	const [defaults, handset, webtag] = results;
	let failed = 0;
	const check = (name, ok) => {
		console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}`);
		failed += ok ? 0 : 1;
	};
	check('defaults: 2048 directional atlas', defaults.shadow_map_sizes[0] === 2048);
	check('defaults: 2048 positional atlas', defaults.positional_atlas === 2048);
	check('defaults: hard filter', defaults.pcf5_shaders === 0 && defaults.pcf13_shaders === 0);
	check('hand-set: 1024 directional atlas kept', handset.shadow_map_sizes[0] === 1024);
	check('hand-set: 1024 positional atlas kept', handset.positional_atlas === 1024);
	check('hand-set: Soft High filter kept', handset.pcf13_shaders > 0);
	check('.web override: 4096 directional atlas kept', webtag.shadow_map_sizes[0] === 4096);
	check('.web override: 4096 positional atlas kept', webtag.positional_atlas === 4096);
	check('.web override: Soft Low filter kept', webtag.pcf5_shaders > 0);
	process.exit(failed ? 1 : 0);
}
