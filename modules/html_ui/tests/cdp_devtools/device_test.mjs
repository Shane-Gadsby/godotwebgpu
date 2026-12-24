// DevTools on a device (board task 655): the debug export template stands in for a phone. inner.sh exported the project twice from this very
// project (so the editor remembers the first export's token): `device` with the export option html_ui/devtools/enable and `off` without it.
// Each is started from the template and connects out to the editor's remote debugger, which this editor opens when it runs another scene. A
// desktop client then attaches to the editor's listener, as for a local run. The game writes no file: the edit reaches the project's .css
// through the editor.
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { DIR, ctx, stats, check, sleep, editor, get, wsConnect } from './cdp_client.mjs';

const PROJECT = process.env.CDP_TEST_PROJECT;
const OUT = process.env.DEVICE_OUT;
const css = () => fs.readFileSync(path.join(PROJECT, 'game.css'), 'utf8');
const list = async () => JSON.parse((await get('/json/list')).body);
const games = async () => (await list()).filter((t) => t.title.startsWith('Game:'));
async function until(f, ms = 15000) { const end = Date.now() + ms; for (;;) { const r = await f(); if (r) return r; if (Date.now() > end) return null; await sleep(100); } }
const walk = (n, f) => { if (f(n)) return n; for (const c of n.children || []) { const r = walk(c, f); if (r) return r; } return null; };
const attr = (n, name) => { const i = (n.attributes || []).indexOf(name); return i >= 0 && i % 2 === 0 ? n.attributes[i + 1] : undefined; };
async function byId(ws, id) { const d = await ws.rpc('DOM.getDocument', { depth: -1 }); return walk(d.result.root, (n) => attr(n, 'id') === id); }
const rule = async (ws, nodeId, selector) => (await ws.rpc('CSS.getMatchedStylesForNode', { nodeId })).result.matchedCSSRules.map((m) => m.rule).find((r) => r.selectorList.text === selector && r.origin === 'regular');
const setRule = (ws, r, text) => ws.rpc('CSS.setStyleTexts', { edits: [{ styleSheetId: r.style.styleSheetId, range: r.style.range, text }] });

const running = [];
function startDevice(name, env) {
	const dir = path.join(DIR, 'dev_' + name);
	fs.mkdirSync(dir, { recursive: true });
	const log = fs.openSync(path.join(dir, 'log.txt'), 'w');
	const p = spawn(path.join(OUT, name + '.x86_64'), ['--rendering-driver', 'opengl3', '--resolution', '600x400', '--remote-debug', 'tcp://127.0.0.1:' + (ctx.port + 7)], {
		env: { ...process.env, CDP_TEST_DIR: dir, ...env }, stdio: ['ignore', log, log],
	});
	running.push(p);
	return p;
}

async function main() {
	ctx.port = JSON.parse(fs.readFileSync(path.join(DIR, 'ready.json'), 'utf8')).port;
	check('the project exported twice', fs.existsSync(path.join(OUT, 'device.pck')) && fs.existsSync(path.join(OUT, 'off.pck')), fs.existsSync(OUT) ? fs.readdirSync(OUT).join() : 'no output folder');
	check('the export with the option carries the token and the one without does not',
		fs.readFileSync(path.join(OUT, 'device.pck')).includes('html_ui_devtools.json') && !fs.readFileSync(path.join(OUT, 'off.pck')).includes('html_ui_devtools.json'));
	ctx.target = (await list())[0].id;
	// The editor runs a scene with no page, and its debugger server listens for the devices.
	await editor({ cmd: 'play_scene', path: 'res://empty.tscn' });
	await sleep(3000);

	// A game that holds a token this editor does not know, and one exported without the option, are not offered.
	startDevice('device', { GODOT_HTML_UI_DEVTOOLS_TOKEN: 'f'.repeat(32), CDP_TEST_DIR: path.join(DIR, 'dev_rogue') });
	startDevice('off', { CDP_TEST_DIR: path.join(DIR, 'dev_off') });
	await sleep(9000);
	check('a game with another token, and one exported without the option, are not listed', (await games()).length === 0, JSON.stringify((await list()).map((t) => t.title)));
	const log = fs.readFileSync(path.join(PROJECT, '..', 'editor.log'), 'utf8');
	check('the editor says it does not know the token of the one that came with another', log.includes('holds a token this editor does not know'), log.split('\n').filter((l) => l.includes('DevTools')).join('|'));
	running.forEach((p) => p.kill());
	running.length = 0;
	await sleep(1500);

	// The export with the option, as a phone would run it.
	startDevice('device', {});
	const hud = await until(async () => (await games()).find((t) => t.title.includes('game.html')), 30000);
	check('the device\'s page is listed once it has proved it holds the export\'s token', !!hud, JSON.stringify((await list()).map((t) => t.title)));
	if (!hud) throw new Error('the device never showed up');
	const attach = async (id) => { const r = await wsConnect({ id }); if (!r.ws) return null; for (const d of ['DOM', 'CSS', 'Runtime', 'Log']) await r.ws.rpc(d + '.enable', {}); return r.ws; };
	const ws = await attach(hud.id);
	check('DevTools attaches and reads the device\'s page', !!ws && !!(await byId(ws, 'title')));
	if (!ws) throw new Error('no attach');

	// One client at a time: the second is let go.
	const second = await wsConnect({ id: hud.id });
	const closed = second.ws ? await second.ws.waitClose(6000) : 1;
	check('a second client of an export is closed at once', closed === 1008, String(closed));

	// A rule edited in DevTools: written to the project's file by the editor, which is the one place a file is written.
	const use = await byId(ws, 'use');
	const r = await rule(ws, use.nodeId, '.slot');
	check('the rule is listed with its place', !!r && r.style.cssText.includes('#ff0000'), JSON.stringify(r));
	const before = css();
	const m = await setRule(ws, r, r.style.cssText.replace('#ff0000', '#00ff00'));
	check('the edit is answered', !m.error && m.result?.styles[0].cssText.includes('#00ff00'), JSON.stringify(m));
	check('the project\'s file has it, and only it', !!(await until(() => css().includes('color: #00ff00'), 6000)) && css() === before.replace('#ff0000', '#00ff00'), css());
	ws.end();
}

main().catch((e) => { check('device_test ran to the end', false, String(e)); }).finally(async () => {
	running.forEach((p) => p.kill());
	await editor({ cmd: 'stop' }).catch(() => {});
	await editor({ cmd: 'quit' }).catch(() => {});
	console.log(`[CDP-TEST] ${stats.passes} passed, ${stats.failures} failed`);
	process.exit(stats.failures);
});
