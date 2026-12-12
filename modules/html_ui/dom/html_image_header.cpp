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
	uint8_t h[24];
	if (!p_src.read(0, h, 24) || memcmp(h + 12, "IHDR", 4) != 0) {
		return false;
	}
	r_size = make_size(be32(h + 16), be32(h + 20));
	return true;
}

bool peek_jpeg(ByteSource &p_src, Vector2i &r_size) {
	int64_t pos = 2; // past FF D8
	uint8_t b[9];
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
	uint8_t h[30];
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
	uint8_t h[26];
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
	uint8_t h[20];
	if (!p_src.read(0, h, 20)) {
		return false;
	}
	r_size = make_size(le32(h + 16), le32(h + 12));
	return true;
}

bool peek_tga(ByteSource &p_src, Vector2i &r_size) {
	uint8_t h[18];
	if (!p_src.read(0, h, 18)) {
		return false;
	}
	r_size = make_size(le16(h + 12), le16(h + 14));
	return true;
}

bool peek(ByteSource &p_src, Vector2i &r_size, const String &p_file_name) {
	uint8_t sig[12];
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
