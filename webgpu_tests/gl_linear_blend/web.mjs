// The fixture in WebGL 2 (Chrome on the real card): node web.mjs --dir <export of ./project> --shots <dir>
// The export prints each variant's picture to the console; run.sh judges them natively against Forward+.
import { mkdirSync, writeFileSync } from 'node:fs';
import { open, arg, sleep } from '../gl_perf/gl_lib.mjs';

const shots = arg('shots', '/tmp/gl_linear_blend_web');
mkdirSync(shots, { recursive: true });

const b = await open(arg('dir', ''), '', { uncapped: false, size: '640x360' });
const start = Date.now();
while (!b.logs.includes('SHOTS_DONE') && Date.now() - start < 180000) await sleep(250);
let count = 0;
for (const line of b.logs) {
	const m = line.match(/^SHOT (\S+) (\S+)/);
	if (!m) continue;
	writeFileSync(`${shots}/${m[1]}.png`, Buffer.from(m[2], 'base64'));
	count++;
}
const errors = b.logs.filter((l) => !l.startsWith('SHOT ') && /ERROR|WebGL: INVALID|GL_INVALID/.test(l));
const renderer = b.logs.find((l) => l.includes('OpenGL API')) || '';
await b.close();
console.log(`gl_linear_blend web: ${count} pictures, ${renderer}`);
if (errors.length || !b.logs.includes('SHOTS_DONE')) {
	console.log(`gl_linear_blend web: FAIL ${errors.slice(0, 5).join(' | ') || 'no SHOTS_DONE'}`);
	process.exit(1);
}
