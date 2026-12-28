// check.gd in a WebGL 2 export, in headed system Chrome on the card. See run.sh.
import { serve, arg } from '../gl_perf/gl_lib.mjs';
import { launchChrome } from '../lib/launch.mjs';

const { server, url } = await serve(arg('dir'));
const browser = await launchChrome({ mode: 'real', headless: false, webglOnGpu: true });
const log = [];
try {
	const page = await browser.newPage({ viewport: { width: 400, height: 400 }, deviceScaleFactor: 1 });
	page.on('console', (m) => {
		if (process.env.WEB_CONSOLE) {
			console.log(`console: ${m.text()}`);
		}
		if (/^(adapter|PASS|FAIL|DONE|SCRIPT ERROR|SHADER ERROR|ERROR|USER ERROR)|GL_INVALID|WebGL: /.test(m.text())) {
			log.push(m.text());
			console.log(m.text());
		}
	});
	page.on('pageerror', (e) => log.push(`ERROR ${e.message}`));
	await page.goto(url);
	const deadline = Date.now() + 300000;
	while (!log.some((l) => l.startsWith('DONE')) && Date.now() < deadline) {
		await page.waitForTimeout(500);
	}
} finally {
	await browser.close();
	server.close();
}
const bad = log.filter((l) => /GL_INVALID|WebGL: |ERROR/.test(l));
if (!log.some((l) => l.startsWith('DONE'))) {
	console.log('web: the check never finished (WEB_CONSOLE=1 prints the console)');
}
if (bad.length) {
	console.log(`web: errors: ${bad.slice(0, 5).join(' | ')}`);
}
process.exit(log.includes('DONE failures=0') && !bad.length ? 0 : 1);
