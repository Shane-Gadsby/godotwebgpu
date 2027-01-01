// Loads the gl_hdr_2d export in real-GPU Chrome once per mode and saves a screenshot.
// node run_web.mjs --dir <site> --shots <dir> --modes "2d 3d ..."
import { writeFileSync } from 'fs';
import { join } from 'path';
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

const b = await open(arg('dir'), '', { uncapped: false, size: '640x480' });
let failed = false;
try {
	const url = b.page.url().split('?')[0];
	await b.page.close();
	for (const mode of arg('modes').split(' ')) {
		const page = await b.browser.newPage({ viewport: { width: 640, height: 480 } });
		const logs = [];
		page.on('console', (m) => logs.push(m.text()));
		page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
		await page.goto(`${url}?${mode}`);
		const t0 = Date.now();
		while (!logs.some((l) => l.startsWith('HDR done')) && Date.now() - t0 < 90000) await sleep(250);
		if (!logs.some((l) => l.startsWith('HDR done'))) failed = true;
		await page.screenshot({ path: join(arg('shots'), `webgl-${mode}.png`) });
		writeFileSync(join(arg('shots'), `webgl-${mode}.log`), logs.join('\n'));
		for (const l of logs.filter((l) => /ERROR|GL_INVALID/.test(l)).slice(0, 5)) console.log(l);
		await page.close();
	}
} finally {
	await b.close();
}
process.exit(failed ? 1 : 0);
