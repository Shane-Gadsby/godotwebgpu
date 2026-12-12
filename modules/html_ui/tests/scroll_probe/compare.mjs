// Compares results/<name>.json (Godot) with references/<name>.json (Chrome): scroll size and client size to 1 px, scroll positions
// (rest, min, max) to 1 px. Exit status 1 when anything differs.
//
//   node compare.mjs [fixture ...]
import fs from "node:fs";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
let names = process.argv.slice(2).map((n) => n.replace(/\.html$/, ""));
if (names.length === 0) {
	names = fs.readdirSync(path.join(HERE, "references")).filter((f) => f.endsWith(".json")).map((f) => f.slice(0, -5)).sort();
}
let bad = 0, total = 0;
for (const name of names) {
	const ref = JSON.parse(fs.readFileSync(path.join(HERE, "references", `${name}.json`), "utf8"));
	const rp = path.join(HERE, "results", `${name}.json`);
	if (!fs.existsSync(rp)) {
		console.log(`FAIL ${name}: no Godot result`);
		bad++;
		continue;
	}
	const got = JSON.parse(fs.readFileSync(rp, "utf8"));
	const diffs = [];
	for (const [id, r] of Object.entries(ref)) {
		total++;
		const g = got[id];
		if (!g) {
			diffs.push(`#${id}: missing`);
			continue;
		}
		for (const key of ["scroll", "client", "rest", "min", "max"]) {
			for (let k = 0; k < 2; k++) {
				if (Math.abs(r[key][k] - g[key][k]) > 1.01) {
					diffs.push(`#${id} ${key}[${k}]: Chrome ${r[key][k]}, Godot ${g[key][k]}`);
				}
			}
		}
	}
	console.log(`${diffs.length ? "FAIL" : "PASS"} ${name}`);
	for (const d of diffs) {
		console.log("   " + d);
	}
	bad += diffs.length ? 1 : 0;
}
console.log(`scroll_probe: ${names.length - bad}/${names.length} fixtures match Chrome`);
process.exit(bad ? 1 : 0);
