// Shadow textures alive in the page (task 866): every texture with a depth comparison, its size in bytes, and how many were made.
//   node run.mjs <export dir>
// Run under xvfb-run: Chrome is headed, on the real GPU.
import { createReadStream, existsSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, resolve } from 'node:path';
import { launchChrome } from '../lib/launch.mjs';

const root = resolve(process.argv[2]);
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };

function hooks() {
	const P = WebGL2RenderingContext.prototype;
	const bound = new Map(); // "unit target" -> texture.
	const depth = new Map(); // texture -> bytes of each image.
	const shadow = new Set();
	let unit = 0;
	let made = 0;
	const wrap = (name, before) => {
		const original = P[name];
		P[name] = function (...args) {
			before.apply(this, args);
			return original.apply(this, args);
		};
	};
	const texture = (gl, target) => bound.get(`${unit} ${target >= gl.TEXTURE_CUBE_MAP_POSITIVE_X && target <= gl.TEXTURE_CUBE_MAP_NEGATIVE_Z ? gl.TEXTURE_CUBE_MAP : target}`);
	wrap('activeTexture', (u) => (unit = u));
	wrap('bindTexture', (target, t) => bound.set(`${unit} ${target}`, t));
	wrap('texImage2D', function (target, level, format, width, height) {
		const bytes = { [this.DEPTH_COMPONENT16]: 2, [this.DEPTH_COMPONENT24]: 4 }[format];
		const t = texture(this, target);
		if (bytes && t) {
			if (!depth.has(t)) {
				depth.set(t, new Map());
			}
			depth.get(t).set(`${target} ${level}`, width * height * bytes);
		}
	});
	wrap('texParameteri', function (target, parameter, value) {
		const t = texture(this, target);
		if (parameter === this.TEXTURE_COMPARE_MODE && value === this.COMPARE_REF_TO_TEXTURE && t && !shadow.has(t)) {
			shadow.add(t);
			made++;
		}
	});
	wrap('deleteTexture', (t) => {
		shadow.delete(t);
		depth.delete(t);
		for (const [key, value] of bound) {
			if (value === t) {
				bound.delete(key);
			}
		}
	});
	window.__shadowTextures = () => {
		let bytes = 0;
		for (const t of shadow) {
			for (const size of depth.get(t)?.values() || []) {
				bytes += size;
			}
		}
		return { live: shadow.size, bytes, made };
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

const browser = await launchChrome({ mode: 'real', webglOnGpu: true });
const log = [];
let renderer = '';
try {
	const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
	page.on('console', (m) => {
		log.push(m.text());
		if (/^(check|MEASURE|RESULT|ERROR|WARNING|SCRIPT ERROR)/.test(m.text())) {
			console.log(m.text());
		}
	});
	page.on('pageerror', (e) => log.push(`pageerror ${e}`));
	await page.addInitScript(hooks);
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	const deadline = Date.now() + 420000;
	while (!log.some((l) => l.startsWith('RESULT'))) {
		if (Date.now() > deadline) {
			throw new Error(`no result:\n${log.slice(-20).join('\n')}`);
		}
		await page.waitForTimeout(500);
	}
	renderer = await page.evaluate(() => {
		const g = document.createElement('canvas').getContext('webgl2');
		const info = g.getExtension('WEBGL_debug_renderer_info');
		return info ? g.getParameter(info.UNMASKED_RENDERER_WEBGL) : 'unknown';
	});
} finally {
	await browser.close();
	server.close();
}
const errors = log.filter((l) => /^(SCRIPT )?ERROR|pageerror/.test(l));
if (/swiftshader|llvmpipe|software/i.test(renderer)) {
	errors.push(`software adapter: ${renderer}`);
}
if (errors.length) {
	console.log(errors.slice(0, 10).join('\n'));
}
console.log(renderer);
process.exit(errors.length || !log.includes('RESULT PASS') ? 1 : 0);
