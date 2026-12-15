/**************************************************************************/
/*  html_image_header.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "html_image_header.h"

#include "core/io/file_access.h"

namespace HtmlUI {

namespace {

// Where the bytes come from: memory or a file. Reads are small and at known offsets.
class ByteSource {
public:
	virtual ~ByteSource() {}
	virtual int64_t size() const = 0;
	virtual bool read(int64_t p_offset, uint8_t *r_out, int p_count) = 0;
	// As many of the p_max bytes at p_offset as there are (a text header has no fixed length).
	int read_some(int64_t p_offset, uint8_t *r_out, int p_max) {
		const int64_t left = size() - p_offset;
		if (p_offset < 0 || left <= 0) {
			return 0;
		}
		const int count = (int)MIN((int64_t)p_max, left);
		return read(p_offset, r_out, count) ? count : 0;
	}
};

class MemorySource : public ByteSource {
	const uint8_t *data;
	int64_t length;

public:
	MemorySource(const uint8_t *p_data, int64_t p_length) :
			data(p_data), length(p_length) {}
	int64_t size() const override { return length; }
	bool read(int64_t p_offset, uint8_t *r_out, int p_count) override {
		if (p_offset < 0 || p_offset + p_count > length) {
			return false;
		}
		memcpy(r_out, data + p_offset, p_count);
		return true;
	}
};

class FileSource : public ByteSource {
	Ref<FileAccess> file;
	int64_t length = 0;

public:
	explicit FileSource(const String &p_path) {
		if (FileAccess::exists(p_path)) {
			file = FileAccess::open(p_path, FileAccess::READ);
			if (file.is_valid()) {
				length = file->get_length();
			}
		}
	}
	bool is_open() const { return file.is_valid(); }
	int64_t size() const override { return length; }
	bool read(int64_t p_offset, uint8_t *r_out, int p_count) override {
		if (file.is_null() || p_offset < 0 || p_offset + p_count > length) {
			return false;
		}
		file->seek(p_offset);
		return file->get_buffer(r_out, p_count) == (uint64_t)p_count;
	}
};

uint32_t be32(const uint8_t *p) {
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
uint32_t le32(const uint8_t *p) {
	return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
}
uint32_t le16(const uint8_t *p) {
	return ((uint32_t)p[1] << 8) | p[0];
}

// Sizes past int range are clamped: they are over any limit anyway.
Vector2i make_size(int64_t p_w, int64_t p_h) {
	return Vector2i((int)MIN(p_w, (int64_t)INT32_MAX), (int)MIN(p_h, (int64_t)INT32_MAX));
}

bool peek_png(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[24] = {};
	if (!p_src.read(0, h, 24) || memcmp(h + 12, "IHDR", 4) != 0) {
		return false;
	}
	r_size = make_size(be32(h + 16), be32(h + 20));
	return true;
}

bool peek_jpeg(ByteSource &p_src, Vector2i &r_size) {
	int64_t pos = 2; // past FF D8
	uint8_t b[9] = {};
	for (int segments = 0; segments < 4096; segments++) {
		// Fill bytes: any number of FF before the marker code.
		if (!p_src.read(pos, b, 2)) {
			return false;
		}
		if (b[0] != 0xFF) {
			return false;
		}
		while (b[1] == 0xFF) {
			pos++;
			if (!p_src.read(pos, b, 2)) {
				return false;
			}
		}
		const uint8_t marker = b[1];
		pos += 2;
		if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
			continue; // no length
		}
		if (marker == 0xD9 || marker == 0xDA) {
			return false; // the end or the scan: no frame header came first
		}
		if (!p_src.read(pos, b, 2)) {
			return false;
		}
		const int length = (b[0] << 8) | b[1];
		const bool frame = (marker >= 0xC0 && marker <= 0xCF) && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
		if (frame) {
			if (!p_src.read(pos, b, 7)) { // length(2) precision(1) height(2) width(2)
				return false;
			}
			r_size = make_size((b[5] << 8) | b[6], (b[3] << 8) | b[4]);
			return true;
		}
		if (length < 2) {
			return false;
		}
		pos += length;
	}
	return false;
}

bool peek_webp(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[30] = {};
	if (!p_src.read(0, h, 30) || memcmp(h + 8, "WEBP", 4) != 0) {
		return false;
	}
	if (memcmp(h + 12, "VP8X", 4) == 0) {
		// Extended: the canvas, as 24 bit width - 1 and height - 1 (an animation's size too).
		r_size = make_size((int64_t)(h[24] | (h[25] << 8) | (h[26] << 16)) + 1, (int64_t)(h[27] | (h[28] << 8) | (h[29] << 16)) + 1);
		return true;
	}
	if (memcmp(h + 12, "VP8L", 4) == 0) {
		if (h[20] != 0x2F) {
			return false;
		}
		const uint32_t bits = le32(h + 21);
		r_size = make_size((int64_t)(bits & 0x3FFF) + 1, (int64_t)((bits >> 14) & 0x3FFF) + 1);
		return true;
	}
	if (memcmp(h + 12, "VP8 ", 4) == 0) {
		if (h[23] != 0x9D || h[24] != 0x01 || h[25] != 0x2A) {
			return false;
		}
		r_size = make_size(le16(h + 26) & 0x3FFF, le16(h + 28) & 0x3FFF);
		return true;
	}
	return false;
}

bool peek_bmp(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[26] = {};
	if (!p_src.read(0, h, 26)) {
		return false;
	}
	const uint32_t dib = le32(h + 14);
	if (dib == 12) { // BITMAPCOREHEADER: 16 bit sizes
		r_size = make_size(le16(h + 18), le16(h + 20));
		return true;
	}
	if (dib < 16) {
		return false;
	}
	const int64_t w = (int32_t)le32(h + 18);
	const int64_t hh = (int32_t)le32(h + 22); // negative for a top-down bitmap
	r_size = make_size(w < 0 ? -w : w, hh < 0 ? -hh : hh);
	return true;
}

bool peek_dds(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[20] = {};
	if (!p_src.read(0, h, 20)) {
		return false;
	}
	r_size = make_size(le32(h + 16), le32(h + 12));
	return true;
}

bool peek_tga(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[18] = {};
	if (!p_src.read(0, h, 18)) {
		return false;
	}
	r_size = make_size(le16(h + 12), le16(h + 14));
	return true;
}

// Radiance .hdr: a text header ("#?RADIANCE" or "#?RGBE", then VARIABLE=value lines, an empty line), then the resolution line,
// "-Y <height> +X <width>" in the usual orientation (the axes may come in either order and with either sign).
bool peek_hdr(ByteSource &p_src, Vector2i &r_size) {
	uint8_t buf[1024];
	const int n = p_src.read_some(0, buf, 1024);
	int i = 0;
	// Skip lines up to the first empty one.
	bool seen_empty = false;
	while (i < n) {
		int end = i;
		while (end < n && buf[end] != '\n') {
			end++;
		}
		if (end >= n) {
			return false; // the line is cut off
		}
		const bool empty = end == i || (end == i + 1 && buf[i] == '\r');
		i = end + 1;
		if (empty) {
			seen_empty = true;
			break;
		}
	}
	if (!seen_empty) {
		return false;
	}
	int64_t w = -1, h = -1;
	for (int axis = 0; axis < 2; axis++) {
		while (i < n && (buf[i] == ' ' || buf[i] == '\t')) {
			i++;
		}
		if (i + 1 >= n || (buf[i] != '+' && buf[i] != '-') || (buf[i + 1] != 'X' && buf[i + 1] != 'Y')) {
			return false;
		}
		const bool is_x = buf[i + 1] == 'X';
		i += 2;
		while (i < n && buf[i] == ' ') {
			i++;
		}
		int64_t value = 0;
		int digits = 0;
		while (i < n && buf[i] >= '0' && buf[i] <= '9' && digits < 12) {
			value = value * 10 + (buf[i] - '0');
			i++;
			digits++;
		}
		if (digits == 0) {
			return false;
		}
		(is_x ? w : h) = value;
	}
	if (w < 0 || h < 0) {
		return false;
	}
	r_size = make_size(w, h);
	return true;
}

// OpenEXR: magic, version, then attributes (name, type, size, value) up to an empty name; the data window is a box2i of
// inclusive minimum and maximum pixel coordinates. A multi-part file's first part is read.
bool peek_exr(ByteSource &p_src, Vector2i &r_size) {
	int64_t pos = 8; // past the magic and the version
	for (int attributes = 0; attributes < 128; attributes++) {
		uint8_t name[256] = {};
		const int got = p_src.read_some(pos, name, 256);
		int len = 0;
		while (len < got && name[len] != 0) {
			len++;
		}
		if (len >= got) {
			return false;
		}
		if (len == 0) {
			return false; // the end of the header: no data window
		}
		pos += len + 1;
		uint8_t type[256] = {};
		const int got_type = p_src.read_some(pos, type, 256);
		int type_len = 0;
		while (type_len < got_type && type[type_len] != 0) {
			type_len++;
		}
		if (type_len >= got_type) {
			return false;
		}
		pos += type_len + 1;
		uint8_t sz[4] = {};
		if (!p_src.read(pos, sz, 4)) {
			return false;
		}
		pos += 4;
		const int64_t size = le32(sz);
		if (len == 10 && memcmp(name, "dataWindow", 10) == 0) {
			uint8_t box[16] = {};
			if (size != 16 || !p_src.read(pos, box, 16)) {
				return false;
			}
			const int64_t x0 = (int32_t)le32(box), y0 = (int32_t)le32(box + 4), x1 = (int32_t)le32(box + 8), y1 = (int32_t)le32(box + 12);
			r_size = make_size(MAX(x1 - x0 + 1, (int64_t)0), MAX(y1 - y0 + 1, (int64_t)0));
			return true;
		}
		pos += size;
	}
	return false;
}

// KTX 1 (pixelWidth at 36, pixelHeight at 40, in the byte order its endianness field names) and KTX 2 (little endian, 20 and 24).
bool peek_ktx(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[44] = {};
	if (!p_src.read(0, h, 28)) {
		return false;
	}
	if (h[5] == '1') {
		if (!p_src.read(0, h, 44)) {
			return false;
		}
		const bool big = le32(h + 12) == 0x01020304u;
		const uint32_t w = big ? be32(h + 36) : le32(h + 36);
		const uint32_t hh = big ? be32(h + 40) : le32(h + 40);
		r_size = make_size(w, hh);
		return true;
	}
	if (h[5] == '2') {
		r_size = make_size(le32(h + 20), le32(h + 24));
		return true;
	}
	return false;
}

bool peek(ByteSource &p_src, Vector2i &r_size, const String &p_file_name) {
	uint8_t sig[12] = {};
	if (!p_src.read(0, sig, 4)) {
		return false;
	}
	if (sig[0] == 0x89 && memcmp(sig + 1, "PNG", 3) == 0) {
		return peek_png(p_src, r_size);
	}
	if (sig[0] == 0xFF && sig[1] == 0xD8) {
		return peek_jpeg(p_src, r_size);
	}
	if (memcmp(sig, "RIFF", 4) == 0) {
		return peek_webp(p_src, r_size);
	}
	if (sig[0] == 'B' && sig[1] == 'M') {
		return peek_bmp(p_src, r_size);
	}
	if (memcmp(sig, "DDS ", 4) == 0) {
		return peek_dds(p_src, r_size);
	}
	if (sig[0] == '#' && sig[1] == '?') {
		return peek_hdr(p_src, r_size);
	}
	if (sig[0] == 0x76 && sig[1] == 0x2F && sig[2] == 0x31 && sig[3] == 0x01) {
		return peek_exr(p_src, r_size);
	}
	if (sig[0] == 0xAB && sig[1] == 'K' && sig[2] == 'T' && sig[3] == 'X') {
		return peek_ktx(p_src, r_size);
	}
	if (p_file_name.get_extension().to_lower() == "tga") {
		return peek_tga(p_src, r_size);
	}
	return false;
}

} // namespace

bool html_ui_image_header_size(const uint8_t *p_data, int64_t p_length, Vector2i &r_size, const String &p_file_name) {
	if (!p_data || p_length <= 0) {
		return false;
	}
	MemorySource src(p_data, p_length);
	return peek(src, r_size, p_file_name);
}

bool html_ui_image_file_header_size(const String &p_path, Vector2i &r_size) {
	FileSource src(p_path);
	if (!src.is_open()) {
		return false;
	}
	return peek(src, r_size, p_path);
}

} // namespace HtmlUI
