// Runs the Web export of examples/theme_stylesheet in real-GPU Chrome (webgpu_tests/lib/launch.mjs) and checks what the running page says
// and draws: main.gd prints "linked: Button/normal = true" and the sheet's --accent, and the pixels at the Accent and Danger buttons and the
// panel are the sheet's colours (the same layout as the native Vulkan run at 1280x720).
// Usage (under xvfb-run, see export.sh): node export_check.mjs <export dir> [--shot out.png]
import { createServer } from 'http';
import { existsSync, readFileSync, writeFileSync } from 'fs';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome } from '../../../../webgpu_tests/lib/launch.mjs';

const dir = process.argv[2];
const shotIndex = process.argv.indexOf('--shot');
const shot = shotIndex >= 0 ? process.argv[shotIndex + 1] : undefined;
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json' };

const server = createServer((req, res) => {
	const path = join(dir, decodeURIComponent(req.url.split('?')[0]).replace(/^\/+/, '') || 'index.html');
	if (!existsSync(path)) {
		res.writeHead(404).end();
		return;
	}
	res.writeHead(200, { 'Content-Type': types[extname(path)] || 'application/octet-stream' }).end(readFileSync(path));
}).listen(0, '127.0.0.1');
await new Promise((r) => server.once('listening', r));

const browser = await launchChrome({ mode: 'real', headless: false, launchOptions: { viewport: { width: 1280, height: 720 } } });
const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
const logs = [];
const errors = [];
page.on('console', (m) => {
	logs.push(m.text());
	if (m.type() === 'error') {
		errors.push(m.text());
	}
});
page.on('pageerror', (e) => errors.push(`pageerror: ${e.message}`));
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
for (let i = 0; i < 120 && !logs.some((l) => l.includes('--accent =')); i++) {
	await page.waitForTimeout(500);
}
if (process.env.RUNVAR) {
	for (let i = 0; i < 120 && !logs.some((l) => l.includes('RUNVAR done')); i++) {
		await page.waitForTimeout(500);
	}
}
await page.waitForTimeout(3000);
const png = await page.screenshot();
if (shot) {
	writeFileSync(shot, png);
}

// Decode the pixels in the page itself: no image library needed here.
const pixels = await page.evaluate(async (b64) => {
	const img = new Image();
	img.src = 'data:image/png;base64,' + b64;
	await img.decode();
	const c = document.createElement('canvas');
	c.width = img.width;
	c.height = img.height;
	const g = c.getContext('2d');
	g.drawImage(img, 0, 0);
	const at = (x, y) => Array.from(g.getImageData(x, y, 1, 1).data.slice(0, 3));
	return { size: [img.width, img.height], accent: at(130, 127), danger: at(216, 127), panel: at(500, 640), plain: at(42, 127), title: at(100, 55) };
}, png.toString('base64'));

await browser.close();
server.close();

let failed = 0;
const check = (name, ok, detail = '') => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${name} ${detail}`);
	if (!ok) {
		failed++;
	}
};
const near = (a, b, tol = 12) => a.every((v, i) => Math.abs(v - b[i]) <= tol);
check('the project theme was linked to the sheet at startup', logs.some((l) => l.includes('linked: Button/normal = true')), logs.filter((l) => l.includes('linked')).join('|'));
check('the sheet\'s custom properties reached the theme', logs.some((l) => /--accent = \(0\.3098/.test(l)), logs.filter((l) => l.includes('--accent')).slice(0, 2).join('|'));
check('no theme warnings or page errors', !logs.some((l) => l.includes('theme stylesheet')) && errors.length === 0, errors.slice(0, 3).join('|'));
check('Accent button is --accent (#4f8cff)', near(pixels.accent, [0x4f, 0x8c, 0xff]), JSON.stringify(pixels.accent));
check('Danger button is --danger (#e5484d)', near(pixels.danger, [0xe5, 0x48, 0x4d]), JSON.stringify(pixels.danger));
check('the panel is --surface (#1e222b)', near(pixels.panel, [0x1e, 0x22, 0x2b]), JSON.stringify(pixels.panel));
if (!process.env.RUNVAR) {
	check('the plain button is --surface-hi (#2a303c)', near(pixels.plain, [0x2a, 0x30, 0x3c]), JSON.stringify(pixels.plain));
}
if (process.env.RUNVAR) {
	check('the runtime variable ran to its end', logs.some((l) => l.includes('RUNVAR done')), logs.filter((l) => l.includes('RUNVAR')).join('|'));
	check('the plain button follows the moved --surface-hi (#cc3399)', near(pixels.plain, [0xcc, 0x33, 0x99]), JSON.stringify(pixels.plain));
}
console.log(`DONE ${failed}`);
process.exit(failed ? 1 : 0);
