// Decoders for the pictures the screencast and screenshot tests read: PNG (8 bit, all filters, no interlace) and baseline JPEG (8 bit, any
// sampling), enough to read what the editor sent back as pixels. Each returns { width, height, data } with data as RGB, three bytes a pixel.
import zlib from 'node:zlib';

export function decodePng(buf) {
	if (buf.readUInt32BE(0) !== 0x89504e47) throw new Error('not a PNG');
	let pos = 8, width = 0, height = 0, depth = 0, colour = 0, interlace = 0;
	const idat = [];
	let palette = null;
	while (pos < buf.length) {
		const len = buf.readUInt32BE(pos), type = buf.toString('latin1', pos + 4, pos + 8), body = buf.subarray(pos + 8, pos + 8 + len);
		if (type === 'IHDR') { width = body.readUInt32BE(0); height = body.readUInt32BE(4); depth = body[8]; colour = body[9]; interlace = body[12]; }
		else if (type === 'PLTE') palette = body;
		else if (type === 'IDAT') idat.push(body);
		else if (type === 'IEND') break;
		pos += 12 + len;
	}
	if (depth !== 8 || interlace !== 0 || ![0, 2, 3, 4, 6].includes(colour)) throw new Error(`unsupported PNG depth ${depth} colour ${colour}`);
	const channels = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[colour];
	const raw = zlib.inflateSync(Buffer.concat(idat));
	const stride = width * channels, out = Buffer.alloc(width * height * 3), prev = Buffer.alloc(stride), line = Buffer.alloc(stride);
	for (let y = 0; y < height; y++) {
		const f = raw[y * (stride + 1)], src = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
		for (let i = 0; i < stride; i++) {
			const a = i >= channels ? line[i - channels] : 0, b = prev[i], c = i >= channels ? prev[i - channels] : 0;
			let v = src[i];
			if (f === 1) v += a; else if (f === 2) v += b; else if (f === 3) v += (a + b) >> 1;
			else if (f === 4) { const p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
			line[i] = v & 255;
		}
		for (let x = 0; x < width; x++) {
			let r, g, b;
			if (colour === 0 || colour === 4) r = g = b = line[x * channels];
			else if (colour === 3) { const k = line[x] * 3; r = palette[k]; g = palette[k + 1]; b = palette[k + 2]; }
			else { r = line[x * channels]; g = line[x * channels + 1]; b = line[x * channels + 2]; }
			const o = (y * width + x) * 3; out[o] = r; out[o + 1] = g; out[o + 2] = b;
		}
		line.copy(prev);
	}
	return { width, height, data: out };
}

// The size of a JPEG without decoding it, or null.
export function jpegSize(buf) {
	if (buf[0] !== 0xff || buf[1] !== 0xd8) return null;
	let pos = 2;
	while (pos + 9 < buf.length) {
		if (buf[pos] !== 0xff) return null;
		const m = buf[pos + 1];
		if (m >= 0xc0 && m <= 0xcf && m !== 0xc4 && m !== 0xc8 && m !== 0xcc) return { height: buf.readUInt16BE(pos + 5), width: buf.readUInt16BE(pos + 7), progressive: m === 0xc2 };
		pos += 2 + buf.readUInt16BE(pos + 2);
	}
	return null;
}

const COS = Array.from({ length: 8 }, (_, x) => Array.from({ length: 8 }, (_, u) => Math.cos(((2 * x + 1) * u * Math.PI) / 16)));
export function decodeJpeg(buf) {
	if (buf[0] !== 0xff || buf[1] !== 0xd8) throw new Error('not a JPEG');
	const qt = [], hts = {}, comps = [];
	let pos = 2, width = 0, height = 0, restart = 0, hmax = 1, vmax = 1;
	const zz = [0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63];
	for (;;) {
		if (buf[pos] !== 0xff) throw new Error('bad marker at ' + pos);
		const m = buf[pos + 1], len = buf.readUInt16BE(pos + 2), body = buf.subarray(pos + 4, pos + 2 + len);
		if (m === 0xdb) {
			for (let i = 0; i < body.length;) { const id = body[i] & 15, prec = body[i] >> 4; i++; const t = new Array(64); for (let k = 0; k < 64; k++) { t[zz[k]] = prec ? body.readUInt16BE(i) : body[i]; i += prec ? 2 : 1; } qt[id] = t; }
		} else if (m === 0xc4) {
			for (let i = 0; i < body.length;) {
				const cls = body[i] >> 4, id = body[i] & 15; i++;
				const counts = body.subarray(i, i + 16); i += 16;
				const symbols = []; let n = 0; for (const c of counts) n += c;
				for (let k = 0; k < n; k++) symbols.push(body[i + k]); i += n;
				const codes = new Map(); let code = 0, s = 0;
				for (let bits = 1; bits <= 16; bits++) { for (let k = 0; k < counts[bits - 1]; k++) codes.set((bits << 16) | code++, symbols[s++]); code <<= 1; }
				hts[cls * 16 + id] = codes;
			}
		} else if (m === 0xc0 || m === 0xc1) {
			height = body.readUInt16BE(1); width = body.readUInt16BE(3);
			for (let i = 0; i < body[5]; i++) { const c = { id: body[6 + i * 3], h: body[7 + i * 3] >> 4, v: body[7 + i * 3] & 15, tq: body[8 + i * 3], pred: 0 }; comps.push(c); hmax = Math.max(hmax, c.h); vmax = Math.max(vmax, c.v); }
		} else if (m === 0xc2) throw new Error('progressive JPEG');
		else if (m === 0xdd) restart = body.readUInt16BE(0);
		else if (m === 0xda) {
			const sel = []; for (let i = 0; i < body[0]; i++) { const c = comps.find((x) => x.id === body[1 + i * 2]); c.dc = hts[body[2 + i * 2] >> 4]; c.ac = hts[16 + (body[2 + i * 2] & 15)]; sel.push(c); }
			pos += 2 + len; break;
		}
		pos += 2 + len;
	}
	// The entropy-coded data, with byte stuffing removed and restart markers noted.
	let bitBuf = 0, bitCnt = 0;
	const readBit = () => {
		if (bitCnt === 0) { let b = buf[pos++]; if (b === 0xff) { const n = buf[pos]; if (n === 0) pos++; else { pos--; b = 0; } } bitBuf = b; bitCnt = 8; }
		bitCnt--; return (bitBuf >> bitCnt) & 1;
	};
	const receive = (n) => { let v = 0; for (let i = 0; i < n; i++) v = (v << 1) | readBit(); return v; };
	const extend = (v, n) => (n === 0 ? 0 : v < 1 << (n - 1) ? v - (1 << n) + 1 : v);
	const decodeSym = (tbl) => { let code = 0; for (let bits = 1; bits <= 16; bits++) { code = (code << 1) | readBit(); const s = tbl.get((bits << 16) | code); if (s !== undefined) return s; } throw new Error('bad huffman code'); };
	const mcuW = 8 * hmax, mcuH = 8 * vmax, mcusX = Math.ceil(width / mcuW), mcusY = Math.ceil(height / mcuH);
	for (const c of comps) { c.w = mcusX * c.h * 8; c.hgt = mcusY * c.v * 8; c.px = new Float32Array(c.w * c.hgt); }
	const block = new Float32Array(64), tmp = new Float32Array(64);
	const idct = (c, bx, by) => {
		const q = qt[c.tq];
		for (let y = 0; y < 8; y++) for (let u = 0; u < 8; u++) { let s = 0; for (let v = 0; v < 8; v++) s += (v === 0 ? Math.SQRT1_2 : 1) * block[v * 8 + u] * q[v * 8 + u] * COS[y][v]; tmp[y * 8 + u] = s / 2; }
		for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) { let s = 0; for (let u = 0; u < 8; u++) s += (u === 0 ? Math.SQRT1_2 : 1) * tmp[y * 8 + u] * COS[x][u]; c.px[(by * 8 + y) * c.w + bx * 8 + x] = s / 2 + 128; }
	};
	let count = 0;
	for (let my = 0; my < mcusY; my++) for (let mx = 0; mx < mcusX; mx++) {
		if (restart && count > 0 && count % restart === 0) { bitCnt = 0; while (buf[pos] !== 0xff || buf[pos + 1] < 0xd0 || buf[pos + 1] > 0xd7) pos++; pos += 2; for (const c of comps) c.pred = 0; }
		count++;
		for (const c of comps) for (let v = 0; v < c.v; v++) for (let h = 0; h < c.h; h++) {
			block.fill(0);
			const t = decodeSym(c.dc); c.pred += extend(receive(t), t); block[0] = c.pred;
			for (let k = 1; k < 64;) { const rs = decodeSym(c.ac), r = rs >> 4, s = rs & 15; if (s === 0) { if (r === 15) { k += 16; continue; } break; } k += r; block[zz[k]] = extend(receive(s), s); k++; }
			idct(c, mx * c.h + h, my * c.v + v);
		}
	}
	const out = Buffer.alloc(width * height * 3), clamp = (v) => (v < 0 ? 0 : v > 255 ? 255 : Math.round(v));
	for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
		const s = comps.map((c) => c.px[Math.floor((y * c.v) / vmax) * c.w + Math.floor((x * c.h) / hmax)]);
		const o = (y * width + x) * 3;
		if (comps.length === 1) out[o] = out[o + 1] = out[o + 2] = clamp(s[0]);
		else { const Y = s[0], cb = s[1] - 128, cr = s[2] - 128; out[o] = clamp(Y + 1.402 * cr); out[o + 1] = clamp(Y - 0.344136 * cb - 0.714136 * cr); out[o + 2] = clamp(Y + 1.772 * cb); }
	}
	return { width, height, data: out };
}

export function decodeImage(buf) { return buf[0] === 0x89 ? decodePng(buf) : decodeJpeg(buf); }
export const pixel = (img, x, y) => { const o = (Math.floor(y) * img.width + Math.floor(x)) * 3; return [img.data[o], img.data[o + 1], img.data[o + 2]]; };
export const near = (a, b, tol = 6) => a.every((v, i) => Math.abs(v - b[i]) <= tol);
