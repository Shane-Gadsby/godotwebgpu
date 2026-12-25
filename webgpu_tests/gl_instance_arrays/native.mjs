// The native half of run.sh: each case's reallocated scene must match its fresh one.
import { readFileSync, existsSync } from 'node:fs';
import { decodePng } from '../screenshot_comparison/png.mjs';

const dir = process.argv[2];
let failed = 0;
for (const name of ['colors', 'plain', 'custom', 'flat', 'mesh', 'runs', 'particles', 'lifetime', 'reverse', 'depth']) {
	const files = [0, 1].map((churn) => `${dir}/${name}_${churn}.png`);
	if (!files.every((f) => existsSync(f))) {
		console.log(`FAIL native ${name}: no picture`);
		failed++;
		continue;
	}
	const [a, b] = files.map((f) => decodePng(readFileSync(f)));
	let off = 0;
	for (let i = 0; i < a.data.length; i += 4) {
		if (Math.max(Math.abs(a.data[i] - b.data[i]), Math.abs(a.data[i + 1] - b.data[i + 1]), Math.abs(a.data[i + 2] - b.data[i + 2])) > 8) {
			off++;
		}
	}
	const share = off / (a.width * a.height);
	console.log(`${share < 0.0005 ? 'PASS' : 'FAIL'} native ${name}: reallocated scene matches the fresh one (${(share * 100).toFixed(3)}% of pixels differ)`);
	failed += share < 0.0005 ? 0 : 1;
}
console.log(failed ? `gl_instance_arrays native: ${failed} FAILED` : 'gl_instance_arrays native: passed');
process.exit(failed ? 1 : 0);
