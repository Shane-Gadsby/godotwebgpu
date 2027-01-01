// Serves a web export on 127.0.0.1 (the VM reaches it through run.sh's ssh tunnel, so the page is a secure context).
import fs from "node:fs";
import http from "node:http";
import path from "node:path";

const [site, port] = [path.resolve(process.argv[2]), +process.argv[3]];
const types = {".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".png": "image/png"};
http.createServer((req, res) => {
	const file = path.join(site, decodeURIComponent(new URL(req.url, "http://x").pathname));
	if (!file.startsWith(site) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
		res.writeHead(404);
		res.end();
		return;
	}
	res.writeHead(200, {"content-type": types[path.extname(file)] || "application/octet-stream", "cross-origin-opener-policy": "same-origin", "cross-origin-embedder-policy": "require-corp"});
	fs.createReadStream(file).pipe(res);
}).listen(port, "127.0.0.1");
