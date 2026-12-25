// How often each pixel filters the sun's shadow, read from the screen (task 862).
//   node run.mjs <export dir> [--out <dir> --shots]
// Run under xvfb-run: Chrome is headed, on the real GPU. The scene's fragment shader is rewritten so that the additive sun pass
// writes, in red, the number of sample_shadow() calls of the pixel and, in green, its shadow texture fetches.
import { createReadStream, existsSync, mkdirSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, resolve } from 'node:path';
import { launchChrome } from '../lib/launch.mjs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const argv = process.argv.slice(2);
const shots = argv.includes('--shots');
const out = resolve(argv.includes('--out') ? argv[argv.indexOf('--out') + 1] : '.');
const root = resolve(argv[0]);
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };

function hooks(counting) {
	const P = WebGL2RenderingContext.prototype;
	window.__rewritten = 0;
	if (!counting) {
		return;
	}
	const source = P.shaderSource;
	P.shaderSource = function (shader, text) {
		const scene = this.getShaderParameter(shader, this.SHADER_TYPE) === this.FRAGMENT_SHADER &&
			text.includes('directional_shadow_atlas') && !/^#define MODE_RENDER_DEPTH\b/m.test(text);
		if (scene) {
			const declared = 'highp int godot_calls = 0;\nhighp int godot_fetches = 0;\n' +
				'float godot_fetch(highp sampler2DShadow s, vec4 p, float l) { godot_fetches++; return textureProjLod(s, p, l); }\n';
			const at = text.lastIndexOf('\nprecision ');
			const end = text.indexOf('\n', at + 1) + 1;
			text = text.slice(0, end) + text.slice(end)
				.replaceAll('textureProjLod(shadow, ', 'godot_fetch(shadow, ')
				.replace(/(float sample_shadow\(highp sampler2DShadow shadow,[^{]*\{)/, '$1 godot_calls++;')
				.replace('void main() {', 'void godot_scene_main() {');
			text = text.slice(0, end) + declared + text.slice(end) +
				'\nvoid main() {\n\tgodot_scene_main();\n\tfrag_color = vec4(float(godot_calls) * 32.0 / 255.0, float(godot_fetches) * 4.0 / 255.0, 0.0, 1.0);\n}\n';
			window.__rewritten++;
		}
		return source.call(this, shader, text);
	};
}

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

const CONFIGS = [];
for (const quality of [0, 2, 4]) {
	CONFIGS.push({ splits: 1, blend: false, quality });
	for (const splits of [2, 4]) {
		for (const blend of [false, true]) {
			CONFIGS.push({ splits, blend, quality });
		}
	}
}
// Fetches of one sample_shadow() call: hard, 5 taps, and 13 taps that stop after 5 where all agree.
const TAPS = { 0: [1], 2: [5], 4: [5, 13] };
const name = (c) => `splits${c.splits}_${c.blend ? 'blend' : 'hard_edge'}_q${c.quality}`;

let failed = 0;
const browser = await launchChrome({ mode: 'real', webglOnGpu: true });

async function visit(counting, each) {
	const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
	const log = [];
	page.on('console', (m) => log.push(m.text()));
	page.on('pageerror', (e) => log.push(`pageerror ${e}`));
	await page.addInitScript(hooks, counting);
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	for (const config of CONFIGS) {
		const json = JSON.stringify(config);
		await page.evaluate((c) => (window.__config = c), json);
		const deadline = Date.now() + 60000;
		while (!log.includes(`APPLIED ${json}`)) {
			if (Date.now() > deadline) {
				throw new Error(`${name(config)} was not drawn:\n${log.join('\n')}`);
			}
			await page.waitForTimeout(100);
		}
		// Shader variants compile in the background: give them time to take over.
		await page.waitForTimeout(700);
		each(config, await page.locator('canvas').screenshot(), await page.evaluate(() => window.__rewritten));
	}
	const renderer = await page.evaluate(() => {
		const g = document.createElement('canvas').getContext('webgl2');
		const info = g.getExtension('WEBGL_debug_renderer_info');
		return info ? g.getParameter(info.UNMASKED_RENDERER_WEBGL) : 'unknown';
	});
	if (/swiftshader|llvmpipe|software/i.test(renderer)) {
		throw new Error(`software adapter: ${renderer}`);
	}
	const errors = log.filter((l) => /^(SCRIPT )?ERROR|pageerror|SceneShaderGLES3/.test(l));
	if (errors.length) {
		console.log(errors.slice(0, 10).join('\n'));
		failed++;
	}
	await page.close();
}

try {
	await visit(true, (config, png, rewritten) => {
		const { data } = decodePng(png);
		const calls = new Map();
		let lit = 0;
		let fetches = 0;
		let max = 0;
		let badTaps = 0;
		for (let i = 0; i < data.length; i += 4) {
			const c = Math.round(data[i] / 32);
			const f = Math.round(data[i + 1] / 4);
			if (!c) {
				continue;
			}
			lit++;
			fetches += f;
			max = Math.max(max, c);
			calls.set(c, (calls.get(c) || 0) + 1);
			// A pixel with two calls under the 13-tap filter may take 5 from one and 13 from the other.
			const taps = TAPS[config.quality];
			const low = c * taps[0];
			const high = c * taps[taps.length - 1];
			badTaps += f < low || f > high ? 1 : 0;
		}
		const blended = (calls.get(2) || 0) / (lit || 1);
		const blending = config.blend && config.splits > 1;
		// Pixels at the edge of a triangle may belong to two fragments, so allow nothing but the values themselves.
		const ok = rewritten > 0 && lit > 100000 && max === (blending ? 2 : 1) && badTaps === 0 &&
			(!blending || (blended > 0.01 && blended < 0.5));
		console.log(`check ${name(config)}: ${ok ? 'ok' : 'BAD'} (${lit} pixels, calls max ${max} mean ${[...calls].reduce((a, [c, n]) => a + c * n, 0) / (lit || 1)}, ` +
			`fetches mean ${(fetches / (lit || 1)).toFixed(2)}, two calls ${(blended * 100).toFixed(1)}%)`);
		failed += ok ? 0 : 1;
	});
	if (shots) {
		mkdirSync(out, { recursive: true });
		await visit(false, (config, png) => writeFileSync(join(out, `${name(config)}.png`), png));
	}
} finally {
	await browser.close();
	server.close();
}
console.log(`RESULT ${failed ? 'FAIL' : 'PASS'}`);
process.exit(failed ? 1 : 0);
