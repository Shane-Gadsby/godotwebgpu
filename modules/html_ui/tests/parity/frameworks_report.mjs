// Framework compatibility, report half: reads results/frameworks/<set>.json (frameworks_report.gd) and prints, per set, every dropped
// declaration, selector and at-rule, grouped and counted, as Markdown tables.
//
//   node frameworks_report.mjs [--dir results/frameworks] [--json] [set ...]
//
// A group is one thing the engine drops: a property (unknown), a property and value (invalid value), a selector, an at-rule. The
// "where" column is the first place in the vendored file. Exit code 0.

import fs from "node:fs";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
let dir = path.join(HERE, "results", "frameworks");
let json = false;
const wanted = [];
const argv = process.argv.slice(2);
for (let i = 0; i < argv.length; i++) {
	if (argv[i] === "--dir") {
		dir = path.resolve(argv[++i]);
	} else if (argv[i] === "--json") {
		json = true;
	} else {
		wanted.push(argv[i]);
	}
}

const order = ["tailwind", "tailwind-wide", "openprops", "pico", "daisyui", "daisyui-full"];
const sets = (wanted.length ? wanted : order).filter((s) => fs.existsSync(path.join(dir, s + ".json")));
const cache = new Map();
const lines = (file) => {
	const p = path.join(HERE, file.replace("res://", ""));
	if (!cache.has(p)) {
		cache.set(p, fs.existsSync(p) ? fs.readFileSync(p, "utf8").split("\n") : []);
	}
	return cache.get(p);
};
// The text of the rule's prelude (up to its `{`) or the at-rule's name, read from the vendored file at the warning's place.
const preludeAt = (w) => {
	const ls = lines(w.file);
	let text = "";
	for (let l = w.line - 1; l < Math.min(ls.length, w.line + 6); l++) {
		text += (l === w.line - 1 ? ls[l].slice(w.column - 1) : " " + ls[l]);
		if (/[^\s}{;][^]*[{;]/.test(text)) {
			break;
		}
	}
	// A minified file gives the place where the rule's text starts, which can be the `}` of the one before or the `{` of the rule around it.
	return text.replace(/^[\s}{;]+/, "").split(/[{;]/)[0].replace(/\s+/g, " ").trim();
};
const clip = (s, n) => (s.length > n ? s.slice(0, n - 1) + "..." : s);
const esc = (s) => s.replace(/\|/g, "\\|");

const result = {};
for (const set of sets) {
	const d = JSON.parse(fs.readFileSync(path.join(dir, set + ".json"), "utf8"));
	const groups = new Map();
	for (const w of d.warnings) {
		let what;
		if (w.kind === "unknown_property") {
			what = "`" + w.property + "`";
		} else if (w.kind === "invalid_value") {
			what = "`" + w.property + ": " + clip(String(w.value), 60) + "`";
		} else if (w.kind === "invalid_selector") {
			// Utility class names differ per rule (`.autofill\:flex:autofill`, `.autofill\:p-4:autofill`): count them as one `.C:autofill`.
			what = "`" + clip(preludeAt(w).replace(/\.(?:\\.|[\w-])+/g, ".C"), 90) + "`";
		} else if (w.kind === "unsupported_at_rule") {
			what = "`" + clip(preludeAt(w), 60) + "`";
		} else {
			what = clip(w.message, 80);
		}
		const key = w.kind + "\u0000" + what;
		// Chrome drops what carries another engine's prefix as well (`::-moz-focus-inner`, `-ms-filter`, `-o-tab-size`, a typo like `webkit-appearance`): not a gap.
		const g = groups.get(key) ?? {kind: w.kind, what, count: 0, where: path.basename(w.file) + ":" + w.line, chrome_too: (/-(moz|ms|o)-/.test(what) && !/-webkit-/.test(what)) || /`webkit-/.test(what)};
		g.count++;
		groups.set(key, g);
	}
	const list = [...groups.values()].sort((a, b) => a.kind.localeCompare(b.kind) || b.count - a.count || a.what.localeCompare(b.what));
	const byKind = {};
	for (const g of list) {
		byKind[g.kind] = (byKind[g.kind] ?? 0) + g.count;
	}
	result[set] = {sheets: d.sheets, total: d.warnings.length, byKind, groups: list};
}

if (json) {
	console.log(JSON.stringify(result, null, 1));
	process.exit(0);
}
console.log("| Set | Style sheets | Dropped (total) | Unknown property | Invalid value | Invalid selector | Unsupported at-rule | Other |");
console.log("|---|---|---|---|---|---|---|---|");
for (const set of sets) {
	const r = result[set];
	const k = r.byKind;
	const other = r.total - (k.unknown_property ?? 0) - (k.invalid_value ?? 0) - (k.invalid_selector ?? 0) - (k.unsupported_at_rule ?? 0);
	console.log(`| ${set} | ${r.sheets.join(", ")} | ${r.total} | ${k.unknown_property ?? 0} | ${k.invalid_value ?? 0} | ${k.invalid_selector ?? 0} | ${k.unsupported_at_rule ?? 0} | ${other} |`);
}
for (const set of sets) {
	const r = result[set];
	console.log(`\n### ${set}\n`);
	if (!r.groups.length) {
		console.log("Nothing dropped.");
		continue;
	}
	console.log("| Kind | What | Count | First at | Chrome drops it too |");
	console.log("|---|---|---|---|---|");
	for (const g of r.groups) {
		console.log(`| ${g.kind} | ${esc(g.what)} | ${g.count} | ${g.where} | ${g.chrome_too ? "yes" : ""} |`);
	}
}
