// Interleaved A/B of frame time between exports (each round runs every export once, in rotating order), medians and the
// spread over the rounds. Uses frame.mjs for one run (a fresh Chrome each time), so run it under xvfb-run:
//   xvfb-run -a -s "-screen 0 1280x720x24" node ab.mjs --dirs base=<site>,new=<site> --scene "ramps=draws&fixed_n=2000" [--rounds 5]
import { execFileSync } from 'child_process';
import { dirname, join } from 'path';
import { fileURLToPath } from 'url';
import { arg, median } from './gl_lib.mjs';
const HERE = dirname(fileURLToPath(import.meta.url));
const dirs = arg('dirs').split(',').map((s) => s.split('='));
const scenes = arg('scene', 'ramps=draws&fixed_n=2000').split('|');
const rounds = +arg('rounds', 5);
const extra = process.argv.slice(process.argv.indexOf('--rounds') + 2).filter((a) => a.startsWith('--') && !['--dirs', '--scene', '--rounds', '--skip'].includes(a));
for (const scene of scenes) {
	const res = Object.fromEntries(dirs.map(([n]) => [n, []]));
	for (let r = 0; r < rounds; r++) {
		const order = dirs.map((_, i) => dirs[(i + r) % dirs.length]);
		for (const [name, dir] of order) {
			let out = '';
			try { out = execFileSync('node', [join(HERE, 'frame.mjs'), '--dir', dir, '--scene', scene, ...(arg('measure') ? ['--measure', arg('measure')] : []), ...(arg('size') ? ['--size', arg('size')] : []), ...(arg('skip') ? ['--skip', arg('skip')] : []), ...(name.includes('filter') ? ['--filter'] : []), ...(name.includes('nosync') ? ['--noscissorsync'] : [])], { encoding: 'utf8', timeout: 150000 }).trim().split('\n').pop(); } catch (e) { console.log(`  ${name} round ${r}: failed ${String(e.message).slice(0, 100)}`); continue; }
			try { res[name].push(JSON.parse(out)); } catch { console.log(`  ${name} round ${r}: bad output ${out.slice(0, 100)}`); }
		}
	}
	console.log(`scene ${scene}  (${rounds} rounds interleaved)`);
	for (const [name] of dirs) {
		const v = res[name], f = v.map((x) => x.frame_ms);
		const gpu = median(v.map((x) => x.gpu_total)), ren = median(v.map((x) => x.renderer_total));
		console.log(`  ${name.padEnd(10)} frame median ${median(f).toFixed(2)} ms  min ${Math.min(...f).toFixed(2)}  max ${Math.max(...f).toFixed(2)}   gpu-process cpu(all threads) ${gpu.toFixed(2)} ms/f  renderer ${ren.toFixed(2)} ms/f   [${f.map((x) => x.toFixed(1)).join(' ')}]`);
	}
}
