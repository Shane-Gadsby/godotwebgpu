// Tests for compare.mjs on synthetic dumps: node compare.test.mjs
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import {execFileSync, spawnSync} from "node:child_process";
import {fileURLToPath} from "node:url";
import {compareDump, compareDirs, normalizePath, prefixOf} from "./compare.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const box = (p, x, y, w, h, text = []) => ({path: p, id: "", tag: p.split(">").pop().split(":")[0], x, y, w, h, text});
const dump = (...boxes) => ({viewport: [800, 600], boxes});
const base = () =>
	dump(
		box("html", 0, 0, 800, 100),
		box("html>body", 0, 0, 800, 100),
		box("html>body>div:nth-child(1)", 10, 10, 200, 40, [[10, 10, 90.5, 20], [10, 30, 40, 20]]),
	);
const clone = (o) => JSON.parse(JSON.stringify(o));
let n = 0;
function test(name, fn) {
	fn();
	n++;
	console.log("ok  " + name);
}

test("identical dumps pass", () => {
	const r = compareDump(base(), base());
	assert.equal(r.ok, true);
	assert.equal(r.worst, null);
	assert.equal(r.compared, 3);
});

test("0.5 px difference passes, 0.6 px fails (geometry)", () => {
	for (const axis of ["x", "y", "w", "h"]) {
		const pass = base();
		pass.boxes[2][axis] += 0.5;
		assert.equal(compareDump(base(), pass).ok, true, axis + " +0.5");
		const neg = base();
		neg.boxes[2][axis] -= 0.5;
		assert.equal(compareDump(base(), neg).ok, true, axis + " -0.5");
		const fail = base();
		fail.boxes[2][axis] += 0.6;
		const r = compareDump(base(), fail);
		assert.equal(r.ok, false, axis + " +0.6");
		assert.equal(r.geometry.ok, false);
		assert.equal(r.text.ok, true);
		assert.equal(r.worst.kind, "geometry");
		assert.equal(r.worst.what, axis);
		assert.ok(Math.abs(r.worst.delta - 0.6) < 1e-9);
		assert.equal(r.worst.path, "html>body>div:nth-child(1)");
	}
});

test("text fragment 0.6 px fails as text, not geometry", () => {
	const bad = base();
	bad.boxes[2].text[1][0] += 0.6;
	const r = compareDump(base(), bad);
	assert.equal(r.ok, false);
	assert.equal(r.geometry.ok, true);
	assert.equal(r.text.ok, false);
	assert.equal(r.worst.kind, "text");
	assert.equal(r.worst.what, "frag1.x");
	const ok = base();
	ok.boxes[2].text[1][2] += 0.4;
	assert.equal(compareDump(base(), ok).ok, true);
});

test("text fragment count mismatch fails", () => {
	const bad = base();
	bad.boxes[2].text.pop();
	const r = compareDump(base(), bad);
	assert.equal(r.ok, false);
	assert.equal(r.text.errors[0].what, "count");
	assert.equal(r.text.errors[0].expected, 2);
	assert.equal(r.text.errors[0].actual, 1);
});

test("missing and extra elements fail", () => {
	const less = base();
	less.boxes.pop();
	let r = compareDump(base(), less);
	assert.equal(r.ok, false);
	assert.deepEqual(r.missing, ["html>body>div:nth-child(1)"]);
	assert.equal(r.worst.kind, "missing");
	const more = base();
	more.boxes.push(box("html>body>span:nth-child(2)", 0, 0, 1, 1));
	r = compareDump(base(), more);
	assert.equal(r.ok, false);
	assert.deepEqual(r.extra, ["html>body>span:nth-child(2)"]);
	assert.equal(r.worst.kind, "extra");
});

test("html/body nth-child spelling is normalised, others are not", () => {
	assert.equal(normalizePath("html:nth-child(1)>body:nth-child(2)>div:nth-child(3)"), "html>body>div:nth-child(3)");
	const alt = base();
	alt.boxes[0].path = "html:nth-child(1)";
	alt.boxes[1].path = "html:nth-child(1)>body:nth-child(2)";
	alt.boxes[2].path = "html:nth-child(1)>body:nth-child(2)>div:nth-child(1)";
	assert.equal(compareDump(base(), alt).ok, true);
	const other = base();
	other.boxes[2].path = "html>body>div:nth-child(2)";
	assert.equal(compareDump(base(), other).ok, false);
});

test("worst offender is the largest delta over geometry and text", () => {
	const bad = base();
	bad.boxes[2].x += 1;
	bad.boxes[2].text[0][1] += 3;
	bad.boxes[1].h += 2;
	const r = compareDump(base(), bad);
	assert.equal(r.worst.kind, "text");
	assert.ok(Math.abs(r.worst.delta - 3) < 1e-9);
	assert.equal(r.geometry.errors.length, 2);
});

test("NaN or missing numbers fail instead of passing", () => {
	const bad = base();
	delete bad.boxes[2].w;
	assert.equal(compareDump(base(), bad).ok, false);
});

test("viewport mismatch fails", () => {
	const bad = base();
	bad.viewport = [640, 480];
	assert.equal(compareDump(base(), bad).ok, false);
});

test("a custom tolerance applies", () => {
	const bad = base();
	bad.boxes[2].x += 0.9;
	assert.equal(compareDump(base(), bad, 1).ok, true);
	assert.equal(compareDump(base(), bad, 0.5).ok, false);
});

test("compareDirs: per-prefix summary, missing result, json shape, CLI exit code", () => {
	const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "parity-cmp-"));
	const refs = path.join(tmp, "refs");
	const res = path.join(tmp, "res");
	fs.mkdirSync(refs);
	fs.mkdirSync(res);
	const write = (dir, name, d) => fs.writeFileSync(path.join(dir, name + ".json"), JSON.stringify(d));
	for (const name of ["block_a", "block_b", "flex_a", "grid_a"]) {
		write(refs, name, base());
	}
	write(res, "block_a", base());
	const off = base();
	off.boxes[2].y += 0.6;
	write(res, "block_b", off);
	write(res, "flex_a", base());
	// grid_a has no result
	const rep = compareDirs(refs, res);
	assert.equal(rep.total, 4);
	assert.equal(rep.passed, 2);
	assert.equal(rep.failed, 2);
	assert.deepEqual(rep.modules.block, {total: 2, passed: 1, geometryFailed: 1, textFailed: 0, rate: 0.5});
	assert.equal(rep.modules.flex.rate, 1);
	assert.equal(rep.modules.grid.rate, 0);
	assert.equal(rep.fixtures.find((f) => f.name === "grid_a").error, "no Godot result");
	assert.equal(prefixOf("flex_row_basic"), "flex");

	const cli = spawnSync("node", [path.join(HERE, "compare.mjs"), "--refs", refs, "--results", res, "--json"], {encoding: "utf8"});
	assert.equal(cli.status, 1);
	const j = JSON.parse(cli.stdout);
	assert.equal(j.passed, 2);
	assert.equal(j.fixtures.length, 4);
	write(res, "block_b", base());
	write(res, "grid_a", base());
	const cli2 = spawnSync("node", [path.join(HERE, "compare.mjs"), "--refs", refs, "--results", res], {encoding: "utf8"});
	assert.equal(cli2.status, 0, cli2.stdout);
	assert.match(cli2.stdout, /TOTAL\s+4\/4/);
	fs.rmSync(tmp, {recursive: true});
});

console.log(`compare.test: ${n} tests passed`);
