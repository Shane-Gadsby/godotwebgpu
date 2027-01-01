// The checks on the screenshots of native.sh: `node compare.mjs <dir with normal2d.png, direct2d.png, ...>`.
import { readFileSync } from 'node:fs';
import { decodePng } from '../screenshot_comparison/png.mjs';
import { PROBES, RECT, checkProbes, compare } from './checks.mjs';

const dir = process.argv[2];
const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};
for (const kind of ['2d', '3d', 'rect']) {
	const normal = decodePng(readFileSync(`${dir}/normal${kind}.png`));
	const direct = decodePng(readFileSync(`${dir}/direct${kind}.png`));
	checkProbes(check, `normal${kind}`, normal, PROBES[`direct${kind}`]);
	checkProbes(check, `direct${kind}`, direct, PROBES[`direct${kind}`]);
	compare(check, `direct${kind} against normal${kind}`, direct, normal, kind === 'rect' ? RECT : null);
}
checkProbes(check, 'normalresizerect', decodePng(readFileSync(`${dir}/normalresizerect.png`)), PROBES.directrect);
console.log(failures.length ? `gl present: ${failures.length} FAILED` : 'gl present: passed');
process.exit(failures.length ? 1 : 0);
