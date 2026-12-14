// Parity harness comparator: Godot (HtmlView.dump_layout) results against the Chrome references.
//
//   node compare.mjs [--refs references] [--results results] [--tol 0.5] [--json] [--verbose] [fixture ...]
//
// Per element: border box (x, y, w, h) within the tolerance (default 0.5 px), reported as "geometry". Per element: text
// fragment count and boxes within the tolerance, reported separately as "text". Elements present in only one of the
// two dumps fail. Prints a line per fixture (pass/fail, worst offender), a summary per prefix (module pass rate) and
// exits 1 on any failure. --json prints one JSON object instead (for the dashboard).

import fs from "node:fs";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const EPS = 1e-6; // so that a difference of exactly the tolerance passes in floating point

// html and body are singletons: the DESIGN.md example writes them without :nth-child, so either spelling matches.
export function normalizePath(p) {
	return p.split(">").map((seg) => (seg.startsWith("html:") || seg.startsWith("body:") ? seg.slice(0, seg.indexOf(":")) : seg)).join(">");
}

function indexBoxes(dump, errors) {
	const m = new Map();
	for (const b of dump.boxes || []) {
		const k = normalizePath(b.path);
		if (m.has(k)) {
			errors.push("duplicate path " + k);
		}
		m.set(k, b);
	}
	return m;
}

const AXES = ["x", "y", "w", "h"];

// Returns {ok, geometry:{ok, errors:[]}, text:{ok, errors:[]}, missing:[], extra:[], worst:{...}|null, compared:n}
export function compareDump(ref, res, tol = 0.5) {
	if (ref.tolerance > tol) {
		tol = ref.tolerance; // the fixture's own (<meta name="parity-tolerance">, recorded by chrome_dump.mjs)
	}
	const structural = [];
	const refIdx = indexBoxes(ref, structural);
	const resIdx = indexBoxes(res, structural);
	const geom = [];
	const text = [];
	const missing = []; // in the Chrome reference, absent from Godot
	const extra = []; // in Godot, absent from the reference
	for (const [k, rb] of refIdx) {
		const gb = resIdx.get(k);
		if (!gb) {
			missing.push(k);
			continue;
		}
		for (const a of AXES) {
			const d = Math.abs((gb[a] ?? NaN) - rb[a]);
			if (!(d <= tol + EPS)) {
				geom.push({path: k, id: rb.id, what: a, expected: rb[a], actual: gb[a], delta: Number.isNaN(d) ? Infinity : d});
			}
		}
		if (rb.scroll) {
			// scrollWidth and scrollHeight are whole numbers in Chrome (rounded from 1/64 px): compared like a box edge.
			for (let i = 0; i < 2; i++) {
				const d = Math.abs((gb.scroll?.[i] ?? NaN) - rb.scroll[i]);
				if (!(d <= tol + EPS + 0.5)) {
					geom.push({path: k, id: rb.id, what: i === 0 ? "scrollWidth" : "scrollHeight", expected: rb.scroll[i], actual: gb.scroll?.[i], delta: Number.isNaN(d) ? Infinity : d});
				}
			}
		}
		const rt = rb.text || [];
		const gt = gb.text || [];
		if (rt.length !== gt.length) {
			text.push({path: k, id: rb.id, what: "count", expected: rt.length, actual: gt.length, delta: Math.abs(rt.length - gt.length) || 1});
		} else {
			for (let i = 0; i < rt.length; i++) {
				for (let j = 0; j < 4; j++) {
					const d = Math.abs((gt[i][j] ?? NaN) - rt[i][j]);
					if (!(d <= tol + EPS)) {
						text.push({path: k, id: rb.id, what: "frag" + i + "." + AXES[j], expected: rt[i][j], actual: gt[i][j], delta: Number.isNaN(d) ? Infinity : d});
					}
				}
			}
		}
	}
	for (const k of resIdx.keys()) {
		if (!refIdx.has(k)) {
			extra.push(k);
		}
	}
	if (ref.viewport && res.viewport && (ref.viewport[0] !== res.viewport[0] || ref.viewport[1] !== res.viewport[1])) {
		structural.push("viewport " + res.viewport.join("x") + " but the reference is " + ref.viewport.join("x"));
	}
	const worstOf = (list, kind) => (list.length ? {kind, ...list.reduce((a, b) => (b.delta > a.delta ? b : a))} : null);
	const wg = worstOf(geom, "geometry");
	const wt = worstOf(text, "text");
	let worst = wg;
	if (!worst || (wt && wt.delta > worst.delta)) {
		worst = wt || worst;
	}
	if (!worst && missing.length) {
		worst = {kind: "missing", path: missing[0], what: "absent in Godot dump", delta: Infinity};
	}
	if (!worst && extra.length) {
		worst = {kind: "extra", path: extra[0], what: "absent in Chrome reference", delta: Infinity};
	}
	if (!worst && structural.length) {
		worst = {kind: "structure", path: "", what: structural[0], delta: Infinity};
	}
	return {
		ok: !geom.length && !text.length && !missing.length && !extra.length && !structural.length,
		geometry: {ok: !geom.length, errors: geom},
		text: {ok: !text.length, errors: text},
		missing,
		extra,
		structural,
		worst,
		compared: refIdx.size - missing.length,
	};
}

export function prefixOf(name) {
	const i = name.indexOf("_");
	return i < 0 ? name : name.slice(0, i);
}

export function compareDirs(refsDir, resultsDir, only = [], tol = 0.5) {
	const names = fs.readdirSync(refsDir).filter((f) => f.endsWith(".json")).map((f) => f.slice(0, -5)).sort();
	const picked = only.length ? only : names;
	const fixtures = [];
	for (const n of picked) {
		const refFile = path.join(refsDir, n + ".json");
		const resFile = path.join(resultsDir, n + ".json");
		const entry = {name: n, prefix: prefixOf(n)};
		if (!fs.existsSync(refFile)) {
			Object.assign(entry, {ok: false, error: "no Chrome reference (run chrome_dump.mjs)"});
		} else if (!fs.existsSync(resFile)) {
			Object.assign(entry, {ok: false, error: "no Godot result"});
		} else {
			try {
				const r = compareDump(JSON.parse(fs.readFileSync(refFile, "utf8")), JSON.parse(fs.readFileSync(resFile, "utf8")), tol);
				Object.assign(entry, r);
			} catch (e) {
				Object.assign(entry, {ok: false, error: "unreadable dump: " + e.message});
			}
		}
		fixtures.push(entry);
	}
	const modules = {};
	for (const f of fixtures) {
		const m = (modules[f.prefix] ||= {total: 0, passed: 0, geometryFailed: 0, textFailed: 0});
		m.total++;
		if (f.ok) {
			m.passed++;
		}
		if (f.geometry && !f.geometry.ok) {
			m.geometryFailed++;
		}
		if (f.text && !f.text.ok) {
			m.textFailed++;
		}
	}
	for (const m of Object.values(modules)) {
		m.rate = m.total ? m.passed / m.total : 0;
	}
	const passed = fixtures.filter((f) => f.ok).length;
	return {tolerance: tol, total: fixtures.length, passed, failed: fixtures.length - passed, rate: fixtures.length ? passed / fixtures.length : 0, modules, fixtures};
}

function fmt(v) {
	return typeof v === "number" ? String(Math.round(v * 1000) / 1000) : String(v);
}

function describe(f) {
	if (f.error) {
		return f.error;
	}
	const parts = [];
	if (f.geometry && !f.geometry.ok) {
		parts.push(`geometry ${f.geometry.errors.length} off`);
	}
	if (f.text && !f.text.ok) {
		parts.push(`text ${f.text.errors.length} off`);
	}
	if (f.missing && f.missing.length) {
		parts.push(`${f.missing.length} missing`);
	}
	if (f.extra && f.extra.length) {
		parts.push(`${f.extra.length} extra`);
	}
	if (f.structural && f.structural.length) {
		parts.push(f.structural[0]);
	}
	const w = f.worst;
	let s = parts.join(", ");
	if (w) {
		s += ` | worst ${w.kind} ${w.path || ""}${w.id ? " #" + w.id : ""} ${w.what}` + (w.expected !== undefined ? ` chrome=${fmt(w.expected)} godot=${fmt(w.actual)} (d=${fmt(w.delta)})` : "");
	}
	return s;
}

export function formatReport(rep, verbose = false) {
	const lines = [];
	for (const f of rep.fixtures) {
		lines.push(`${f.ok ? "PASS" : "FAIL"} ${f.name}${f.ok ? "" : "  " + describe(f)}`);
		if (verbose && !f.ok && !f.error) {
			for (const e of [...f.geometry.errors, ...f.text.errors].slice(0, 20)) {
				lines.push(`       ${e.path} ${e.what} chrome=${fmt(e.expected)} godot=${fmt(e.actual)}`);
			}
			for (const k of f.missing.slice(0, 10)) {
				lines.push(`       missing in Godot: ${k}`);
			}
			for (const k of f.extra.slice(0, 10)) {
				lines.push(`       extra in Godot: ${k}`);
			}
		}
	}
	lines.push("");
	lines.push("module   passed/total  rate    geometry-fail  text-fail");
	for (const [name, m] of Object.entries(rep.modules).sort()) {
		lines.push(`${(name + ":").padEnd(8)} ${String(m.passed).padStart(4)}/${String(m.total).padEnd(6)} ${(m.rate * 100).toFixed(1).padStart(5)}%  ${String(m.geometryFailed).padStart(8)}       ${String(m.textFailed).padStart(5)}`);
	}
	lines.push(`TOTAL    ${rep.passed}/${rep.total} (${(rep.rate * 100).toFixed(1)}%), tolerance ${rep.tolerance} px`);
	return lines.join("\n");
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
	let refs = path.join(HERE, "references");
	let results = path.join(HERE, "results");
	let tol = 0.5;
	let json = false;
	let verbose = false;
	const only = [];
	const a = process.argv.slice(2);
	for (let i = 0; i < a.length; i++) {
		if (a[i] === "--refs") {
			refs = path.resolve(a[++i]);
		} else if (a[i] === "--results") {
			results = path.resolve(a[++i]);
		} else if (a[i] === "--tol") {
			tol = parseFloat(a[++i]);
		} else if (a[i] === "--json") {
			json = true;
		} else if (a[i] === "--verbose") {
			verbose = true;
		} else {
			only.push(a[i].replace(/\.(json|html)$/, ""));
		}
	}
	const rep = compareDirs(refs, results, only, tol);
	if (json) {
		process.stdout.write(JSON.stringify(rep) + "\n");
	} else {
		console.log(formatReport(rep, verbose));
	}
	process.exitCode = rep.failed ? 1 : 0;
}
