// The bounding box Chrome gives #a in the transformed fixtures of the ghost test (node bbox.mjs): the numbers its unit test holds.
import fs from "node:fs";
import path from "node:path";
import {execFileSync} from "node:child_process";
import {createRequire} from "node:module";
import {chromeExecutable, launchChrome} from "../../../../webgpu_tests/lib/launch.mjs";

const HERE = path.dirname(new URL(import.meta.url).pathname);
const common = execFileSync("git", ["rev-parse", "--git-common-dir"], {cwd: HERE, encoding: "utf8"}).trim();
const mainRoot = path.dirname(path.resolve(HERE, common));
let pwDir = null;
for (const d of fs.readdirSync(path.join(mainRoot, "webgpu_tests"))) {
	const c = path.join(mainRoot, "webgpu_tests", d, "node_modules");
	if (!pwDir && fs.existsSync(path.join(c, "playwright", "package.json"))) pwDir = c;
}
const pw = createRequire(path.join(pwDir, "x.js"))("playwright");
const FIXTURES = {
	rotate90: "<style>body{margin:0}#w{position:absolute;left:100px;top:100px;width:200px;height:100px;transform:rotate(90deg)}#a{width:100px;height:50px;background:#36f}</style><div id=w><div id=a></div></div>",
	rotate30_nested: "<style>body{margin:0}#w{position:absolute;left:100px;top:100px;width:200px;height:100px;transform:rotate(30deg)}#m{margin:10px 20px;transform:scale(1.5)}#a{width:100px;height:50px;background:#36f}</style><div id=w><div id=m><div id=a></div></div></div>",
	tilt_y: "<style>body{margin:0}#w{position:absolute;left:100px;top:50px;width:300px;height:200px;perspective:500px}#in{width:300px;height:200px;transform:rotateY(50deg)}#a{width:100px;height:100px;margin-left:20px;background:#36f}</style><div id=w><div id=in><div id=a></div></div></div>",
	tilt_x_preserve: "<style>body{margin:0}#w{position:absolute;left:100px;top:50px;width:300px;height:200px;perspective:600px;transform-style:preserve-3d;transform:rotateX(40deg)}#a{width:100px;height:100px;margin:20px;background:#36f;transform:translateZ(30px)}</style><div id=w><div id=a></div></div>",
};
const browser = await launchChrome({mode: "plain", headless: true, pw, args: ["--force-device-scale-factor=1"], executablePath: fs.existsSync(chromeExecutable()) ? chromeExecutable() : undefined});
const ctx = await browser.newContext({viewport: {width: 800, height: 600}, deviceScaleFactor: 1});
const page = await ctx.newPage();
const out = {};
for (const [name, html] of Object.entries(FIXTURES)) {
	await page.setContent(html);
	out[name] = await page.evaluate(() => {
		const r = document.getElementById("a").getBoundingClientRect();
		return [r.x, r.y, r.width, r.height].map((v) => Math.round(v * 100) / 100);
	});
	console.log(name, JSON.stringify(out[name]), JSON.stringify(FIXTURES[name]));
}
await browser.close();
