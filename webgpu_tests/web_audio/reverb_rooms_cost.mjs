/**
 * What the per-room reverb tracer costs the main thread (TASKS.md 2.69 step 5c): the two cost loops of the fixture's
 * _reverb_rooms() (three rooms behind walls, and the doorway with the listener moving every second; Low, Medium and High;
 * one room against per-room), natively and in both web exports, in interleaved rounds, printing the median of each.
 *
 * It copies fixture_project to a temporary folder with _ready() cut down to _reverb_rooms(), exports that with the editor
 * and the release templates in bin/ (as export.sh does), and runs it. Run it on an idle machine (`uptime`): the numbers
 * are main thread time, and a load average of 30 made them three or four times higher.
 *
 *   xvfb-run -a node reverb_rooms_cost.mjs [--rounds 3] [--targets native,nothreads,threads] [--json out.json]
 *
 * EDITOR_BIN overrides the editor (default bin/godot.linuxbsd.editor.x86_64, an optimised build).
 */

import { spawnSync } from 'child_process';
import { createServer } from 'http';
import { cpSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from 'fs';
import { tmpdir } from 'os';
import { dirname, extname, join } from 'path';
import { fileURLToPath } from 'url';
import { launchChrome } from '../lib/launch.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..', '..');
const args = process.argv.slice(2);
const option = (name, fallback) => {
	const i = args.indexOf(name);
	return i >= 0 ? args[i + 1] : fallback;
};
const rounds = Number(option('--rounds', '3'));
const targets = option('--targets', 'native,nothreads,threads').split(',');
const jsonOut = option('--json');
const editor = process.env.EDITOR_BIN ?? join(root, 'bin/godot.linuxbsd.editor.x86_64');
const env = { ...process.env, PULSE_SINK: 'claude_silent' };

// The cut-down project.
const work = mkdtempSync(join(tmpdir(), 'reverb-rooms-cost-'));
const project = join(work, 'project');
cpSync(join(here, 'fixture_project'), project, { recursive: true, filter: (p) => !p.includes('/.godot') });
const mainPath = join(project, 'main.gd');
let main = readFileSync(mainPath, 'utf8');
const first = '\t\t_bus_layout()\n';
const last = '\t\tawait _limitation_warnings()\n';
if (!main.includes(first) || !main.includes(last)) {
	console.error('main.gd _ready() has changed: update the cut in reverb_rooms_cost.mjs');
	process.exit(1);
}
main = main.slice(0, main.indexOf(first)) + '\t\tawait _reverb_rooms()\n' + main.slice(main.indexOf(last) + last.length);
writeFileSync(mainPath, main);
const presetsPath = join(project, 'export_presets.cfg');
writeFileSync(presetsPath, readFileSync(presetsPath, 'utf8').replaceAll('../../../bin/', `${join(root, 'bin')}/`));
spawnSync(editor, ['--headless', '--path', project, '--import'], { env, encoding: 'utf8' });
for (const [name, preset] of [['nothreads', 'Web'], ['threads', 'Web-Threads']]) {
	if (targets.includes(name)) {
		mkdirSync(join(work, name));
		spawnSync(editor, ['--headless', '--path', project, '--export-release', preset, join(work, name, 'index.html')], { env, encoding: 'utf8' });
		if (!existsSync(join(work, name, 'index.html'))) {
			console.error(`the ${name} export failed (is its template in bin/?)`);
			process.exit(1);
		}
	}
}

function parse(lines) {
	const results = {};
	for (const line of lines) {
		const m = line.match(/AUDIOTEST (\S+) (.*)$/);
		if (m) {
			results[m[1]] = m[2].trim();
		}
	}
	return results;
}

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.pck': 'application/octet-stream', '.png': 'image/png' };
function serve(dir, isolated) {
	return new Promise((resolve) => {
		const server = createServer((req, res) => {
			const path = join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname));
			if (!existsSync(path) || !statSync(path).isFile()) {
				res.writeHead(404);
				res.end();
				return;
			}
			const headers = { 'Content-Type': MIME[extname(path)] ?? 'application/octet-stream' };
			if (isolated) {
				headers['Cross-Origin-Opener-Policy'] = 'same-origin';
				headers['Cross-Origin-Embedder-Policy'] = 'require-corp';
			}
			res.writeHead(200, headers);
			res.end(readFileSync(path));
		});
		server.listen(0, '127.0.0.1', () => resolve(server));
	});
}

async function runWeb(browser, name) {
	// The nothreads export is served without COOP/COEP, as run_e2e.mjs does (so its clock is the 100 µs one).
	const server = await serve(join(work, name), name === 'threads');
	const page = await browser.newPage();
	const lines = [];
	page.on('console', (msg) => lines.push(msg.text()));
	await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	await page.waitForSelector('#canvas');
	await page.waitForTimeout(2000);
	await page.click('#canvas').catch(() => {});
	const deadline = Date.now() + 480000;
	while (Date.now() < deadline && !lines.some((l) => l.includes('AUDIOTEST done'))) {
		await page.waitForTimeout(250);
	}
	await page.close();
	server.close();
	return { ...parse(lines), verdict: lines.find((l) => l.includes('[AUDIO-CHECK]')) ?? '(no verdict)' };
}

const all = Object.fromEntries(targets.map((t) => [t, []]));
const browser = targets.some((t) => t !== 'native') ? await launchChrome({ mode: 'auto' }) : null;
for (let round = 0; round < rounds; round++) {
	for (const target of targets) {
		const load = readFileSync('/proc/loadavg', 'utf8').split(' ')[0];
		let result;
		if (target === 'native') {
			const run = spawnSync(editor, ['--headless', '--path', project], { env, encoding: 'utf8', timeout: 600000 });
			const lines = (run.stdout ?? '').split('\n');
			result = { ...parse(lines), verdict: lines.find((l) => l.includes('[AUDIO-CHECK]')) ?? '(no verdict)' };
		} else {
			result = await runWeb(browser, target);
		}
		result.load = load;
		all[target].push(result);
		console.log(`round ${round} ${target}: load average ${load}, ${result.verdict}`);
	}
}
await browser?.close();
rmSync(work, { recursive: true, force: true });
if (jsonOut) {
	writeFileSync(jsonOut, JSON.stringify(all, null, 1));
}

const median = (values) => {
	const sorted = values.filter((v) => !Number.isNaN(v)).sort((a, b) => a - b);
	return sorted.length ? sorted[Math.floor((sorted.length - 1) / 2)] : NaN;
};
console.log('\nms a frame (median of the rounds) and estimates a second; q0..q2 are Low, Medium and High');
const keys = Object.keys(all[targets[0]][0] ?? {}).filter((k) => k.endsWith('_ms_a_frame')).sort();
for (const key of keys) {
	const base = key.replace('_ms_a_frame', '');
	const cells = targets.map((t) => {
		const ms = median(all[t].map((r) => Number(r[key])));
		const rate = median(all[t].map((r) => Number(r[`${base}_estimates_a_second`])));
		return `${t} ${ms.toFixed(3)} (${rate}/s)`;
	});
	console.log(`${base.replace('reverb_rooms_', '').padEnd(28)} ${cells.join('   ')}`);
}
