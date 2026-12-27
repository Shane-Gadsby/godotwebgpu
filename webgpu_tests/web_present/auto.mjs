// The checks on what auto.sh made: `node auto.mjs <work dir>`.
import { readFileSync } from 'node:fs';
import { decodePng } from '../screenshot_comparison/png.mjs';
import { PROBES, checkProbes, compare } from './checks.mjs';

const dir = process.argv[2];
const failures = [];
const check = (ok, what) => {
	console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`);
	if (!ok) {
		failures.push(what);
	}
};
const shot = (name) => decodePng(readFileSync(`${dir}/${name}.png`));
const mem = (name) => Number(/^texture_memory=(\d+)/m.exec(readFileSync(`${dir}/${name}.log`, 'utf8'))[1]);
// The viewport's own colour texture, at 640x360 and four bytes a pixel.
const TARGET = 640 * 360 * 4;

// Drawn straight to the window: less memory, and the same picture.
for (const key of ['2d']) {
	checkProbes(check, `auto${key}`, shot(`auto${key}`), PROBES.direct2d);
	compare(check, `auto${key} against normal${key}`, shot(`auto${key}`), shot(`normal${key}`));
	const saved = mem(`normal${key}`) - mem(`auto${key}`);
	check(saved >= TARGET, `auto${key}: ${saved} bytes of texture memory less (want at least ${TARGET})`);
}
// Something needs the viewport's texture: the same picture, from the ordinary path.
for (const key of ['screen', 'group', '3d', 'transparent', 'hdr', 'resize']) {
	compare(check, `auto${key} against normal${key}`, shot(`auto${key}`), shot(`normal${key}`));
}
for (const key of ['screen', 'group', 'transparent', 'hdr']) {
	const saved = mem(`normal${key}`) - mem(`auto${key}`);
	check(Math.abs(saved) < TARGET / 2, `auto${key}: texture memory as normal${key} (${saved} bytes less)`);
}
// The viewport's own picture, read after awaiting the frame and without awaiting it.
for (const key of ['await', 'read']) {
	checkProbes(check, `auto${key}`, shot(`auto${key}`), PROBES.direct2d);
	compare(check, `auto${key} against normal2d`, shot(`auto${key}`), shot('normal2d'));
}
console.log(failures.length ? `direct to screen: ${failures.length} FAILED` : 'direct to screen: passed');
process.exit(failures.length ? 1 : 0);
