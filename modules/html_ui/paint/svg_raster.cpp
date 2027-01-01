/**************************************************************************/
/*  svg_raster.cpp                                                        */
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

#include "svg_raster.h"

#include "../dom/html_limits.h"
#include "../layout/image_source.h"
#include "../style/computed_style.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"

#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
#include "scene/resources/image_texture.h"

namespace HtmlUI {

// ---- Reading a start tag ----

namespace {

struct TagAttr {
	String name; // as written
	String value;
	int start = 0; // the span `name="value"` in the source
	int end = 0;
};

bool is_name_char(char32_t p_c) {
	return p_c == '-' || p_c == '_' || p_c == ':' || p_c == '.' || (p_c >= '0' && p_c <= '9') || (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z');
}

bool is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

// The start tag of the root <svg> element: where it begins and ends (past the `>`), its attributes and whether it closes itself.
bool find_root_tag(const String &p_source, int &r_tag_start, int &r_attrs_start, int &r_tag_end, Vector<TagAttr> &r_attrs, bool &r_self_closing) {
	const int n = p_source.length();
	int i = 0;
	while (i < n) {
		const int lt = p_source.find_char('<', i);
		if (lt < 0) {
			return false;
		}
		if (p_source.substr(lt, 4) == "<!--") {
			const int e = p_source.find("-->", lt + 4);
			if (e < 0) {
				return false;
			}
			i = e + 3;
			continue;
		}
		if (lt + 1 < n && (p_source[lt + 1] == '?' || p_source[lt + 1] == '!')) {
			// <?xml ?> and <!DOCTYPE ...>, which may hold a [ ... ] subset with > inside.
			int depth = 0;
			int j = lt + 2;
			for (; j < n; j++) {
				if (p_source[j] == '[') {
					depth++;
				} else if (p_source[j] == ']') {
					depth--;
				} else if (p_source[j] == '>' && depth <= 0) {
					break;
				}
			}
			i = j + 1;
			continue;
		}
		int j = lt + 1;
		const int name_start = j;
		while (j < n && is_name_char(p_source[j])) {
			j++;
		}
		String tag = p_source.substr(name_start, j - name_start).to_lower();
		if (tag.contains(":")) {
			tag = tag.substr(tag.find(":") + 1);
		}
		if (tag != "svg") {
			return false; // the document's root is something else
		}
		r_tag_start = lt;
		r_attrs_start = j;
		r_self_closing = false;
		while (j < n) {
			while (j < n && is_space(p_source[j])) {
				j++;
			}
			if (j >= n) {
				return false;
			}
			if (p_source[j] == '>') {
				r_tag_end = j + 1;
				return true;
			}
			if (p_source[j] == '/') {
				r_self_closing = true;
				j++;
				continue;
			}
			TagAttr a;
			a.start = j;
			while (j < n && is_name_char(p_source[j])) {
				j++;
			}
			if (j == a.start) {
				j++; // a stray character: skip it
				continue;
			}
			a.name = p_source.substr(a.start, j - a.start);
			while (j < n && is_space(p_source[j])) {
				j++;
			}
			if (j < n && p_source[j] == '=') {
				j++;
				while (j < n && is_space(p_source[j])) {
					j++;
				}
				if (j < n && (p_source[j] == '"' || p_source[j] == '\'')) {
					const char32_t q = p_source[j];
					const int vs = j + 1;
					int ve = vs;
					while (ve < n && p_source[ve] != q) {
						ve++;
					}
					a.value = p_source.substr(vs, ve - vs);
					j = MIN(n, ve + 1);
				} else {
					const int vs = j;
					while (j < n && !is_space(p_source[j]) && p_source[j] != '>') {
						j++;
					}
					a.value = p_source.substr(vs, j - vs);
				}
			}
			a.end = j;
			r_attrs.push_back(a);
		}
		return false;
	}
	return false;
}

// An absolute SVG length in px; false for a percentage or a missing value.
bool length_px(const String &p_text, float &r_px) {
	const String t = p_text.strip_edges().to_lower();
	if (t.is_empty() || t.ends_with("%")) {
		return false;
	}
	int digits_end = 0;
	while (digits_end < t.length() && (t[digits_end] == '.' || t[digits_end] == '-' || t[digits_end] == '+' || t[digits_end] == 'e' || (t[digits_end] >= '0' && t[digits_end] <= '9'))) {
		// An exponent: `e` followed by a digit or sign; `em` and `ex` are units.
		if (t[digits_end] == 'e' && !(digits_end + 1 < t.length() && (t[digits_end + 1] == '-' || t[digits_end + 1] == '+' || (t[digits_end + 1] >= '0' && t[digits_end + 1] <= '9')))) {
			break;
		}
		digits_end++;
	}
	if (digits_end == 0 || !t.substr(0, digits_end).is_valid_float()) {
		return false;
	}
	const float v = t.substr(0, digits_end).to_float();
	const String unit = t.substr(digits_end).strip_edges();
	float k = 1.0f;
	if (unit.is_empty() || unit == "px") {
		k = 1.0f;
	} else if (unit == "pt") {
		k = 4.0f / 3.0f;
	} else if (unit == "pc") {
		k = 16.0f;
	} else if (unit == "mm") {
		k = 96.0f / 25.4f;
	} else if (unit == "cm") {
		k = 96.0f / 2.54f;
	} else if (unit == "in") {
		k = 96.0f;
	} else if (unit == "em") {
		k = 16.0f;
	} else if (unit == "ex") {
		k = 8.0f;
	} else {
		return false;
	}
	r_px = v * k;
	return v >= 0.0f;
}

bool parse_view_box(const String &p_text, Rect2 &r_box) {
	const Vector<String> parts = p_text.replace(",", " ").split(" ", false);
	if (parts.size() != 4) {
		return false;
	}
	float v[4] = {};
	for (int i = 0; i < 4; i++) {
		if (!parts[i].strip_edges().is_valid_float()) {
			return false;
		}
		v[i] = parts[i].to_float();
	}
	if (v[2] <= 0.0f || v[3] <= 0.0f) {
		return false;
	}
	r_box = Rect2(v[0], v[1], v[2], v[3]);
	return true;
}

} // namespace

SvgInfo svg_read_info(const String &p_source) {
	SvgInfo info;
	int tag_start = 0, attrs_start = 0, tag_end = 0;
	Vector<TagAttr> attrs;
	bool self_closing = false;
	if (!find_root_tag(p_source, tag_start, attrs_start, tag_end, attrs, self_closing)) {
		return info;
	}
	info.valid = true;
	for (const TagAttr &a : attrs) {
		if (a.name == "width") {
			length_px(a.value, info.width);
		} else if (a.name == "height") {
			length_px(a.value, info.height);
		} else if (a.name == "viewBox") {
			info.has_view_box = parse_view_box(a.value, info.view_box);
		}
	}
	if (info.width > 0.0f && info.height > 0.0f) {
		info.ratio = info.width / info.height;
	} else if (info.has_view_box) {
		info.ratio = info.view_box.size.x / info.view_box.size.y;
	}
	if (info.width == 0.0f || info.height == 0.0f) {
		info.width = info.height = -1.0f;
		info.ratio = 0.0f; // a zero side means the document draws nothing
	}
	return info;
}

String svg_with_root_size(const String &p_source, int p_width, int p_height, const Vector2 &p_view_box_size) {
	int tag_start = 0, attrs_start = 0, tag_end = 0;
	Vector<TagAttr> attrs;
	bool self_closing = false;
	if (!find_root_tag(p_source, tag_start, attrs_start, tag_end, attrs, self_closing)) {
		return p_source;
	}
	String out = p_source.substr(0, attrs_start);
	bool has_view_box = false;
	float old_w = -1.0f, old_h = -1.0f;
	for (const TagAttr &a : attrs) {
		if (a.name == "viewBox") {
			has_view_box = true;
		} else if (a.name == "width") {
			length_px(a.value, old_w);
		} else if (a.name == "height") {
			length_px(a.value, old_h);
		}
	}
	for (const TagAttr &a : attrs) {
		if (a.name == "width" || a.name == "height") {
			continue;
		}
		out += " " + p_source.substr(a.start, a.end - a.start);
	}
	if (!has_view_box) {
		const float vw = p_view_box_size.x < 0.0f ? old_w : p_view_box_size.x;
		const float vh = p_view_box_size.y < 0.0f ? old_h : p_view_box_size.y;
		if (vw > 0.0f && vh > 0.0f) {
			out += vformat(" viewBox=\"0 0 %s %s\"", css_format_number(vw), css_format_number(vh));
		}
	}
	out += vformat(" width=\"%d\" height=\"%d\"", p_width, p_height);
	out += self_closing ? "/>" : ">";
	out += p_source.substr(tag_end);
	return out;
}

// ---- The raster cache ----

namespace {

struct RasterEntry {
	Ref<Texture2D> texture;
	int64_t bytes = 0;
	uint64_t last_use = 0;
};

struct RasterCache {
	HashMap<uint64_t, RasterEntry> entries;
	int64_t bytes = 0;
	uint64_t clock = 0;
	int64_t rasterisations = 0;
	int64_t serialisations = 0;
	int64_t source_hashes = 0;
};

// Never destroyed: the textures must not be released after the engine's own teardown. svg_cache_clear() empties it.
RasterCache &cache() {
	static RasterCache *c = memnew(RasterCache);
	return *c;
}

} // namespace

uint64_t svg_source_hash(const String &p_source) {
	cache().source_hashes++;
	return p_source.hash64();
}

Ref<Texture2D> svg_raster_texture(const String &p_source, const Vector2i &p_pixels, const Vector2 &p_view_box_size, int p_max_dimension, int64_t p_budget_bytes, uint64_t p_source_hash) {
	RasterCache &c = cache();
	const int max_dim = p_max_dimension > 0 ? MIN(p_max_dimension, 16384) : 16384;
	Vector2i px(CLAMP(p_pixels.x, 1, max_dim), CLAMP(p_pixels.y, 1, max_dim));
	auto mix = [](uint64_t p_h, uint64_t p_v) { return (p_h ^ (p_v + 0x9E3779B97F4A7C15ull + (p_h << 6) + (p_h >> 2))) * 0xFF51AFD7ED558CCDull; };
	uint64_t key = mix(p_source_hash ? p_source_hash : svg_source_hash(p_source), ((uint64_t)px.x << 32) | (uint32_t)px.y);
	key = mix(key, ((uint64_t)hash_murmur3_one_float(p_view_box_size.x) << 32) | hash_murmur3_one_float(p_view_box_size.y));
	if (RasterEntry *e = c.entries.getptr(key)) {
		e->last_use = ++c.clock;
		return e->texture;
	}
	Ref<Image> img;
	img.instantiate();
	const String sized = svg_with_root_size(p_source, px.x, px.y, p_view_box_size);
	if (img->load_svg_from_string(sized, 1.0f) != OK || img->is_empty()) {
		// Cached as a failure too, so a broken file is not parsed on every repaint.
		RasterEntry fail;
		fail.last_use = ++c.clock;
		c.entries[key] = fail;
		return Ref<Texture2D>();
	}
	c.rasterisations++;
	RasterEntry e;
	e.texture = ImageTexture::create_from_image(img);
	e.bytes = (int64_t)img->get_width() * img->get_height() * 4;
	e.last_use = ++c.clock;
	c.entries[key] = e;
	c.bytes += e.bytes;
	// Over budget: the least recently used go, but never the one just made. One pass over the entries puts them in order of use, and the
	// oldest are let go until it fits (a scan for each one let go cost the entries it was let go from).
	const int64_t budget = MAX((int64_t)0, p_budget_bytes);
	if (c.bytes > budget && c.entries.size() > 1) {
		struct Use {
			uint64_t last_use;
			uint64_t key;
			bool operator<(const Use &p_other) const { return last_use < p_other.last_use; }
		};
		LocalVector<Use> by_use;
		by_use.reserve(c.entries.size());
		for (const KeyValue<uint64_t, RasterEntry> &kv : c.entries) {
			if (kv.key != key) {
				by_use.push_back({ kv.value.last_use, kv.key });
			}
		}
		by_use.sort();
		for (uint32_t i = 0; i < by_use.size() && c.bytes > budget; i++) {
			c.bytes -= c.entries[by_use[i].key].bytes;
			c.entries.erase(by_use[i].key);
		}
	}
	return e.texture;
}

void svg_cache_clear() {
	RasterCache &c = cache();
	c.entries.clear();
	c.bytes = 0;
}

SvgCacheStats svg_cache_stats() {
	SvgCacheStats s;
	s.entries = cache().entries.size();
	s.bytes = cache().bytes;
	s.rasterisations = cache().rasterisations;
	s.serialisations = cache().serialisations;
	s.source_hashes = cache().source_hashes;
	return s;
}

// ---- Files ----

namespace {
HashMap<String, SvgFile *> &file_cache() {
	static HashMap<String, SvgFile *> *c = memnew((HashMap<String, SvgFile *>));
	return *c;
}
constexpr int64_t MAX_SVG_FILE_BYTES = 8 * 1024 * 1024;
} // namespace

bool html_ui_decode_data_url(const String &p_url, String &r_mime, Vector<uint8_t> &r_bytes) {
	const String u = p_url.strip_edges();
	if (!u.to_lower().begins_with("data:")) {
		return false;
	}
	const int comma = u.find_char(',');
	if (comma < 0) {
		return false;
	}
	const String head = u.substr(5, comma - 5);
	const String body = u.substr(comma + 1);
	if ((int64_t)body.length() > MAX_SVG_FILE_BYTES * 2) {
		return false;
	}
	bool base64 = false;
	r_mime = String();
	const Vector<String> params = head.split(";");
	for (int i = 0; i < params.size(); i++) {
		const String p = params[i].strip_edges().to_lower();
		if (i == 0 && p.contains("/")) {
			r_mime = p;
		} else if (p == "base64") {
			base64 = true;
		}
	}
	if (base64) {
		const CharString text = body.uri_file_decode().strip_edges().utf8();
		r_bytes.resize(text.length() / 4 * 3 + 6);
		size_t written = 0;
		if (CryptoCore::b64_decode(r_bytes.ptrw(), r_bytes.size(), &written, (const uint8_t *)text.get_data(), text.length()) != OK) {
			return false;
		}
		r_bytes.resize(written);
	} else {
		r_bytes = body.uri_file_decode().to_utf8_buffer();
	}
	return !r_bytes.is_empty() && (int64_t)r_bytes.size() <= MAX_SVG_FILE_BYTES;
}

bool svg_is_svg_path(const String &p_url) {
	String u = p_url.strip_edges();
	if (u.length() > 5 && u.substr(0, 18).to_lower() == "data:image/svg+xml") {
		return true;
	}
	const int cut = MIN(u.find_char('?') < 0 ? u.length() : u.find_char('?'), u.find_char('#') < 0 ? u.length() : u.find_char('#'));
	u = u.substr(0, cut).to_lower();
	return u.ends_with(".svg");
}

void svg_clear_files() {
	HashMap<String, SvgFile *> &c = file_cache();
	for (KeyValue<String, SvgFile *> &kv : c) {
		memdelete(kv.value);
	}
	c.clear();
}

static const SvgFile *svg_load_file_unchecked(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	if (!svg_is_svg_path(p_url)) {
		return nullptr;
	}
	String url = p_url.strip_edges();
	if (url.to_lower().begins_with("data:")) {
		// The text is the URL itself: no file, so no path check, and cached under the URL.
		HashMap<String, SvgFile *> &dc = file_cache();
		if (SvgFile **known = dc.getptr(url)) {
			return *known;
		}
		SvgFile *file = nullptr;
		String mime;
		Vector<uint8_t> bytes;
		if (html_ui_decode_data_url(url, mime, bytes)) {
			const String text = String::utf8((const char *)bytes.ptr(), bytes.size());
			SvgInfo info = svg_read_info(text);
			if (info.valid) {
				file = memnew(SvgFile);
				file->path = url;
				file->source = text;
				file->hash = text.hash64();
				file->info = info;
			}
		}
		dc[url] = file;
		return file;
	}
	if (url.is_empty() || is_web_address(url)) {
		return nullptr;
	}
	String path = url;
	if (!url.contains("://") && !url.begins_with("/") && !p_base_path.is_empty()) {
		path = p_base_path.get_base_dir().path_join(url).simplify_path();
	}
	// The gate runs before the cache: another view may have read the file, which does not make it this view's to read.
	if (p_gate) {
		if (!p_gate->allows_path(path)) {
			p_gate->warn_once("path:" + path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", path));
			return nullptr;
		}
		if (!p_gate->allows_file_kind(ResourceGate::FILE_IMAGE, path)) {
			return nullptr;
		}
		if (!p_gate->count_image(path)) {
			return nullptr;
		}
	}
	HashMap<String, SvgFile *> &c = file_cache();
	if (SvgFile **known = c.getptr(path)) {
		return *known; // may be null: a file that did not read
	}
	SvgFile *file = nullptr;
	if (FileAccess::exists(path)) {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_valid() && (int64_t)f->get_length() <= MAX_SVG_FILE_BYTES) {
			const String text = f->get_as_text();
			SvgInfo info = svg_read_info(text);
			if (info.valid) {
				file = memnew(SvgFile);
				file->path = path;
				file->source = text;
				file->hash = text.hash64();
				file->info = info;
			}
		}
	}
	c[path] = file;
	return file;
}

// The root's own width and height are the header of an SVG: one past max_image_dimension is refused here, as a raster's header
// is, though the raster itself would be clamped. Checked on every call, so a limit raised later lets the file through.
const SvgFile *svg_load_file(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	const SvgFile *file = svg_load_file_unchecked(p_url, p_base_path, p_gate);
	if (file && p_gate && !p_gate->image_size_ok(file->path.begins_with("data:") ? String("data:image/svg+xml") : file->path, (int)MIN(MAX(file->info.width, 0.0f), 2.0e9f), (int)MIN(MAX(file->info.height, 0.0f), 2.0e9f), false)) {
		return nullptr;
	}
	return file;
}

// ---- An inline <svg> back to text ----

namespace {

// HTML lower-cases what SVG spells in camel case; the SVG loader wants it back.
const char *const CAMEL_NAMES[] = { "viewBox", "preserveAspectRatio", "gradientUnits", "gradientTransform", "spreadMethod", "clipPathUnits", "patternUnits", "patternTransform", "patternContentUnits", "maskUnits", "maskContentUnits", "markerWidth", "markerHeight", "markerUnits", "refX", "refY", "startOffset", "textLength", "lengthAdjust", "stdDeviation", "baseFrequency", "numOctaves", "filterUnits", "primitiveUnits", "linearGradient", "radialGradient", "clipPath", "textPath", "foreignObject", "pathLength", "xChannelSelector", "yChannelSelector", nullptr };

String camel_case(const String &p_lower) {
	static HashMap<String, String> *table = nullptr;
	if (!table) {
		table = memnew((HashMap<String, String>));
		for (int i = 0; CAMEL_NAMES[i]; i++) {
			(*table)[String(CAMEL_NAMES[i]).to_lower()] = CAMEL_NAMES[i];
		}
	}
	const String *c = table->getptr(p_lower.to_lower());
	return c ? *c : p_lower;
}

String escape_xml(const String &p_text, bool p_attribute) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '&') {
			out += "&amp;";
		} else if (c == '<') {
			out += "&lt;";
		} else if (c == '>') {
			out += "&gt;";
		} else if (c == '"' && p_attribute) {
			out += "&quot;";
		} else {
			out += c;
		}
	}
	return out;
}

String color_text(const Color &p_color) {
	return "#" + p_color.to_html(false);
}

// What an element's fill or stroke resolves to as an attribute value, and the opacity the colour carries.
String paint_text(const SvgPaint &p_paint, const Color &p_current, float &r_alpha, bool p_keep_current = false) {
	r_alpha = 1.0f;
	if (p_keep_current && p_paint.kind == SvgPaint::PAINT_CURRENT_COLOR) {
		return "currentColor";
	}
	switch (p_paint.kind) {
		case SvgPaint::PAINT_NONE:
			return "none";
		case SvgPaint::PAINT_URL:
			return "url(" + p_paint.url + ")";
		case SvgPaint::PAINT_CURRENT_COLOR:
			r_alpha = p_current.a;
			return color_text(p_current);
		default:
			r_alpha = p_paint.color.a;
			return color_text(p_paint.color);
	}
}

String replace_current_color(const String &p_value, const Color &p_color) {
	if (!p_value.to_lower().contains("currentcolor")) {
		return p_value;
	}
	String out;
	const String lower = p_value.to_lower();
	int i = 0;
	while (i < p_value.length()) {
		if (lower.substr(i, 12) == "currentcolor") {
			out += color_text(p_color);
			i += 12;
		} else {
			out += p_value[i++];
		}
	}
	return out;
}

// The SVG presentation properties the serialiser writes from the cascade, so the attribute and the declaration of the same name
// are not written twice.
bool is_resolved_property(const String &p_name) {
	static const char *names[] = { "fill", "stroke", "stroke-width", "fill-opacity", "stroke-opacity", "stroke-linecap", "stroke-linejoin", "stroke-miterlimit", "stroke-dasharray", "stroke-dashoffset", "fill-rule", "clip-rule", nullptr };
	for (int i = 0; names[i]; i++) {
		if (p_name == names[i]) {
			return true;
		}
	}
	return false;
}

// The `style` attribute without the declarations the cascade already resolved into attributes.
String strip_resolved_declarations(const String &p_style) {
	String out;
	for (const String &decl : p_style.split(";", false)) {
		const int colon = decl.find_char(':');
		if (colon < 0) {
			continue;
		}
		const String name = decl.substr(0, colon).strip_edges().to_lower();
		if (is_resolved_property(name)) {
			continue;
		}
		out += decl.strip_edges() + ";";
	}
	return out;
}

struct Serializer {
	const Dom &dom;
	const StyleResult &styles;
	int nodes = 0;
	String out;
	// Elements of other parts of the document the SVG refers to (a <use> of a symbol or shape in another <svg>, a gradient, clip
	// path, mask or filter defined elsewhere): written into a <defs> after the root's start tag, once each.
	NodeId root = INVALID_NODE;
	String external;
	int external_insert_at = 0;
	HashSet<String> included;
	int in_external = 0; // inside an element written for a reference: currentColor stays as written, the referring element sets `color`

	bool inside_root(NodeId p_node) const {
		for (NodeId n = p_node; n != INVALID_NODE; n = dom.get(n).parent) {
			if (n == root) {
				return true;
			}
		}
		return false;
	}

	// The id behind `#id` or `url(#id)`, or empty.
	static String reference_id(const String &p_value) {
		const String v = p_value.strip_edges();
		int start = -1;
		if (v.begins_with("#")) {
			start = 1;
		} else {
			const int at = v.find("url(#");
			if (at >= 0) {
				start = at + 5;
			}
		}
		if (start < 0) {
			return String();
		}
		int end = start;
		while (end < v.length() && v[end] != ')' && v[end] != '"' && v[end] != '\'' && v[end] != ' ') {
			end++;
		}
		return v.substr(start, end - start);
	}

	void include_external(const String &p_id) {
		if (p_id.is_empty() || included.has(p_id) || included.size() > 64) {
			return;
		}
		included.insert(p_id);
		const NodeId target = const_cast<Dom &>(dom).get_element_by_id(StringName(p_id));
		if (target == INVALID_NODE || inside_root(target)) {
			return;
		}
		// Written as it is where it lives, against its own parent's style: what the target's rules set it writes, what it only
		// inherits comes from the element that refers to it, as a use's clone does.
		const NodeId parent = dom.get(target).parent;
		const ComputedStyle *parent_style = parent != INVALID_NODE && dom.get(parent).type == NODE_ELEMENT ? styles.get(dom, parent) : nullptr;
		ComputedStyle *parent_owned = nullptr;
		if (!parent_style && parent != INVALID_NODE && dom.get(parent).type == NODE_ELEMENT && styles.engine) {
			parent_owned = memnew(ComputedStyle);
			if (styles.engine->compute_on_demand(dom, styles, parent, *parent_owned)) {
				parent_style = parent_owned;
			} else {
				memdelete(parent_owned);
				parent_owned = nullptr;
			}
		}
		String saved = out;
		out = String();
		in_external++;
		element(target, parent_style, false);
		in_external--;
		if (parent_owned) {
			memdelete(parent_owned);
		}
		external += out;
		out = saved;
	}

	void element(NodeId p_node, const ComputedStyle *p_parent_style, bool p_root) {
		const Node &n = dom.get(p_node);
		const String tag = camel_case(String(n.tag));
		const String lower = String(n.tag).to_lower();
		if (lower == "style" || lower == "script" || lower == "title" || lower == "desc" || lower == "foreignobject" || lower == "metadata" || lower == "a" || ++nodes > 20000) {
			if (lower == "a") {
				children(p_node, p_parent_style); // links draw as their contents
			}
			return;
		}
		const ComputedStyle *cs = styles.get(dom, p_node);
		ComputedStyle *cs_owned = nullptr;
		if (!cs && styles.engine) {
			cs_owned = memnew(ComputedStyle);
			if (styles.engine->compute_on_demand(dom, styles, p_node, *cs_owned)) {
				cs = cs_owned;
			} else {
				memdelete(cs_owned);
				cs_owned = nullptr;
			}
		}
		out += "<" + tag;
		if (lower == "mask" && cs && cs->mask().mask_type == 1 && !dom.has_attribute(p_node, SNAME("mask-type"))) {
			out += " mask-type=\"alpha\""; // the mask-type property (CSS) of the element: the SVG attribute is what the renderer reads
		}
		if (p_root) {
			out += " xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\"";
		}
		const Color current = cs ? cs->color : Color(0, 0, 0, 1);
		dom.materialize_style_text(p_node);
		for (const Attribute &a : n.attributes) {
			const String name = String(a.name);
			if (is_resolved_property(name) || name == "xmlns" || (p_root && name == "xmlns:xlink") || (name == "color" && lower == "use" && cs)) {
				continue;
			}
			String value = a.value;
			if (name == "href" || name == "xlink:href" || value.contains("url(#")) {
				include_external(reference_id(value));
			}
			if (name == "style") {
				value = strip_resolved_declarations(value);
				if (value.is_empty()) {
					continue;
				}
			}
			out += " " + camel_case(name) + "=\"" + escape_xml(in_external > 0 ? value : replace_current_color(value, current), true) + "\"";
		}
		if (cs && lower == "use") {
			out += " color=\"" + color_text(cs->color) + "\""; // what the clone's currentColor resolves to
		}
		if (cs) {
			if (cs->fill.kind == SvgPaint::PAINT_URL) {
				include_external(reference_id(cs->fill.url));
			}
			if (cs->svg().stroke.kind == SvgPaint::PAINT_URL) {
				include_external(reference_id(cs->svg().stroke.url));
			}
			float fa = 1.0f, sa = 1.0f;
			const String fill = paint_text(cs->fill, current, fa, in_external > 0);
			const String stroke = paint_text(cs->svg().stroke, current, sa, in_external > 0);
			float pfa = 1.0f, psa = 1.0f;
			const String pfill = p_parent_style ? paint_text(p_parent_style->fill, p_parent_style->color, pfa) : String();
			const String pstroke = p_parent_style ? paint_text(p_parent_style->svg().stroke, p_parent_style->color, psa) : String();
			// The paint's own alpha (a colour with alpha, currentColor of one) and fill-opacity multiply.
			const bool paint_changed = p_root || fill != pfill || cs->svg().fill_opacity != (p_parent_style ? p_parent_style->svg().fill_opacity : 1.0f);
			if (paint_changed) {
				out += " fill=\"" + escape_xml(fill, true) + "\"";
				const float alpha = fa * cs->svg().fill_opacity;
				if (alpha < 1.0f) {
					out += " fill-opacity=\"" + css_format_number(alpha) + "\"";
				}
			}
			if (p_root || stroke != pstroke || cs->svg().stroke_opacity != (p_parent_style ? p_parent_style->svg().stroke_opacity : 1.0f)) {
				out += " stroke=\"" + escape_xml(stroke, true) + "\"";
				const float alpha = sa * cs->svg().stroke_opacity;
				if (alpha < 1.0f) {
					out += " stroke-opacity=\"" + css_format_number(alpha) + "\"";
				}
			}
			if (p_root || !p_parent_style || cs->svg().stroke_width != p_parent_style->svg().stroke_width) {
				out += " stroke-width=\"" + css_format_number(cs->svg().stroke_width) + "\"";
			}
			static const ComputedStyle *initial_style = memnew(ComputedStyle); // (built once: a style is a kilobyte, and this ran for every element)
			const ComputedStyle &base = p_parent_style ? *p_parent_style : *initial_style;
			if (cs->svg().stroke_linecap != base.svg().stroke_linecap || (p_root && cs->svg().stroke_linecap != 0)) {
				static const char *caps[] = { "butt", "round", "square" };
				out += String(" stroke-linecap=\"") + caps[MIN((int)cs->svg().stroke_linecap, 2)] + "\"";
			}
			if (cs->svg().stroke_linejoin != base.svg().stroke_linejoin || (p_root && cs->svg().stroke_linejoin != 0)) {
				static const char *joins[] = { "miter", "round", "bevel", "miter-clip", "arcs" };
				out += String(" stroke-linejoin=\"") + joins[MIN((int)cs->svg().stroke_linejoin, 4)] + "\"";
			}
			if (cs->svg().stroke_miterlimit != base.svg().stroke_miterlimit || (p_root && cs->svg().stroke_miterlimit != 4.0f)) {
				out += " stroke-miterlimit=\"" + css_format_number(cs->svg().stroke_miterlimit) + "\"";
			}
			if (cs->svg().stroke_dasharray != base.svg().stroke_dasharray) {
				String dashes;
				for (int i = 0; i < cs->svg().stroke_dasharray.size(); i++) {
					dashes += (i ? "," : "") + css_format_number(cs->svg().stroke_dasharray[i]);
				}
				out += " stroke-dasharray=\"" + (dashes.is_empty() ? String("none") : dashes) + "\"";
			}
			if (cs->svg().stroke_dashoffset != base.svg().stroke_dashoffset) {
				out += " stroke-dashoffset=\"" + css_format_number(cs->svg().stroke_dashoffset) + "\"";
			}
			if (cs->svg().fill_rule != base.svg().fill_rule || (p_root && cs->svg().fill_rule != 0)) {
				out += String(" fill-rule=\"") + (cs->svg().fill_rule ? "evenodd" : "nonzero") + "\"";
			}
			if (cs->svg().clip_rule != base.svg().clip_rule || (p_root && cs->svg().clip_rule != 0)) {
				out += String(" clip-rule=\"") + (cs->svg().clip_rule ? "evenodd" : "nonzero") + "\"";
			}
		}
		out += ">";
		if (p_root) {
			external_insert_at = out.length();
		}
		children(p_node, cs);
		if (cs_owned) {
			memdelete(cs_owned);
		}
		out += "</" + tag + ">";
	}

	void children(NodeId p_node, const ComputedStyle *p_style) {
		for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			const Node &cn = dom.get(c);
			if (cn.type == NODE_ELEMENT) {
				element(c, p_style, false);
			} else if (cn.type == NODE_TEXT) {
				out += escape_xml(cn.text, false);
			}
		}
	}
};

} // namespace

String svg_serialize_reference(const Dom &p_dom, const StyleResult &p_styles, const String &p_id, bool p_mask, const Vector2 &p_size) {
	if (p_id.is_empty() || p_size.x <= 0.0f || p_size.y <= 0.0f) {
		return String();
	}
	const NodeId target = const_cast<Dom &>(p_dom).get_element_by_id(StringName(p_id));
	if (target == INVALID_NODE || !p_dom.is_alive(target) || String(p_dom.get(target).tag).to_lower() != (p_mask ? "mask" : "clippath")) {
		return String();
	}
	Serializer s{ p_dom, p_styles, 0, String(), INVALID_NODE, String(), 0, HashSet<String>() };
	const String w = css_format_number(p_size.x), h = css_format_number(p_size.y);
	const String root = "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"" + w + "\" height=\"" + h + "\" viewBox=\"0 0 " + w + " " + h + "\">";
	if (p_mask) {
		// The renderer takes every <mask> as a luminance mask. A mask-type: alpha one is drawn as the group it holds instead, and the
		// alpha of that picture is the mask.
		const ComputedStyle *cs = p_styles.get(p_dom, target);
		ComputedStyle *cs_owned = nullptr;
		if (!cs && p_styles.engine) {
			cs_owned = memnew(ComputedStyle);
			if (p_styles.engine->compute_on_demand(p_dom, p_styles, target, *cs_owned)) {
				cs = cs_owned;
			} else {
				memdelete(cs_owned);
				cs_owned = nullptr;
			}
		}
		const bool alpha = (cs && cs->mask().mask_type == 1) || (p_dom.get_attribute(target, SNAME("mask-type")) && p_dom.get_attribute(target, SNAME("mask-type"))->strip_edges().to_lower() == "alpha");
		if (cs_owned) {
			memdelete(cs_owned);
		}
		if (alpha) {
			const NodeId parent = p_dom.get(target).parent;
			const ComputedStyle *parent_style = parent != INVALID_NODE && p_dom.get(parent).type == NODE_ELEMENT ? p_styles.get(p_dom, parent) : nullptr;
			ComputedStyle *parent_owned = nullptr;
			if (!parent_style && parent != INVALID_NODE && p_dom.get(parent).type == NODE_ELEMENT && p_styles.engine) {
				parent_owned = memnew(ComputedStyle);
				if (p_styles.engine->compute_on_demand(p_dom, p_styles, parent, *parent_owned)) {
					parent_style = parent_owned;
				} else {
					memdelete(parent_owned);
					parent_owned = nullptr;
				}
			}
			s.included.insert(p_id);
			s.in_external++;
			s.element(target, parent_style, false);
			s.in_external--;
			if (parent_owned) {
				memdelete(parent_owned);
			}
			String xml = s.out;
			if (!xml.begins_with("<mask") || !xml.ends_with("</mask>")) {
				return String();
			}
			xml = "<g" + xml.substr(5, xml.length() - 5 - 7) + "</g>";
			const String *units = p_dom.get_attribute(target, SNAME("maskcontentunits"));
			if (units && units->strip_edges() == "objectBoundingBox") {
				xml = "<g transform=\"scale(" + w + " " + h + ")\">" + xml + "</g>";
			}
			return root + (s.external.is_empty() ? String() : "<defs>" + s.external + "</defs>") + xml + "</svg>";
		}
	}
	s.include_external(p_id);
	if (s.external.is_empty()) {
		return String();
	}
	return root + "<defs>" + s.external + "</defs><rect width=\"" + w + "\" height=\"" + h + "\" fill=\"#fff\" " + (p_mask ? "mask" : "clip-path") + "=\"url(#" + p_id + ")\"/></svg>";
}

String svg_external_reference(const String &p_source, const String &p_id, bool p_mask, const Vector2 &p_size) {
	if (p_id.is_empty() || p_size.x <= 0.0f || p_size.y <= 0.0f) {
		return String();
	}
	// The root's start tag ends at the first '>' outside a quoted value; what is inside the root goes into <defs> of a root of our own.
	const int svg_at = p_source.find("<svg");
	const int close_at = p_source.rfind("</svg>");
	if (svg_at < 0 || close_at < svg_at) {
		return String();
	}
	int tag_end = -1;
	char32_t quote = 0;
	for (int i = svg_at; i < close_at; i++) {
		const char32_t c = p_source[i];
		if (quote != 0) {
			quote = c == quote ? 0 : quote;
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '>') {
			tag_end = i;
			break;
		}
	}
	if (tag_end < 0) {
		return String();
	}
	String inner = p_source.substr(tag_end + 1, close_at - tag_end - 1);
	// The element with that id, and its start tag.
	int id_at = -1;
	for (const char *q : { "\"", "'" }) {
		const String needle = " id=" + String(q) + p_id + String(q);
		int from = 0;
		while (from >= 0) {
			from = inner.find(needle, from);
			if (from < 0) {
				break;
			}
			const int open = inner.rfind("<", from);
			const int gt = inner.find(">", from);
			if (open >= 0 && gt > from && inner.substr(open, gt - open).find("<") == 0 && !inner.substr(open + 1, 1).is_empty() && inner[open + 1] != '/' && inner[open + 1] != '!') {
				id_at = open;
				break;
			}
			from += needle.length();
		}
		if (id_at >= 0) {
			break;
		}
	}
	if (id_at < 0) {
		return String();
	}
	const int start_end = inner.find(">", id_at);
	int name_end = id_at + 1;
	while (name_end < start_end && !is_whitespace(inner[name_end]) && inner[name_end] != '/') {
		name_end++;
	}
	String name = inner.substr(id_at + 1, name_end - id_at - 1).to_lower();
	if (name.contains(":")) {
		name = name.get_slice(":", 1);
	}
	if (name != (p_mask ? "mask" : "clippath")) {
		return String();
	}
	const String start_tag = inner.substr(id_at, start_end - id_at + 1);
	const String w = css_format_number(p_size.x), h = css_format_number(p_size.y);
	const String root = "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"" + w + "\" height=\"" + h + "\" viewBox=\"0 0 " + w + " " + h + "\">";
	if (p_mask) {
		// As for the document's own masks: the renderer takes every <mask> as luminance, so a mask-type: alpha one becomes the group it holds.
		const String squeezed = start_tag.replace(" ", "").replace("\"", "").replace("'", "").to_lower();
		if (squeezed.contains("mask-type=alpha") || squeezed.contains("mask-type:alpha")) {
			const int end_tag = inner.find("</mask>", start_end);
			if (end_tag < 0) {
				return String();
			}
			const String content = inner.substr(start_end + 1, end_tag - start_end - 1);
			String group = "<g>" + content + "</g>";
			if (squeezed.contains("maskcontentunits=objectboundingbox")) {
				group = "<g transform=\"scale(" + w + " " + h + ")\">" + content + "</g>";
			}
			return root + "<defs>" + inner.substr(0, id_at) + inner.substr(end_tag + 7) + "</defs>" + group + "</svg>";
		}
	}
	return root + "<defs>" + inner + "</defs><rect width=\"" + w + "\" height=\"" + h + "\" fill=\"#fff\" " + (p_mask ? "mask" : "clip-path") + "=\"url(#" + p_id + ")\"/></svg>";
}

String svg_serialize_inline(const Dom &p_dom, NodeId p_node, const StyleResult &p_styles, bool *r_self_contained) {
	cache().serialisations++;
	if (r_self_contained) {
		*r_self_contained = false;
	}
	if (p_node == INVALID_NODE || !p_dom.is_alive(p_node)) {
		return String();
	}
	Serializer s{ p_dom, p_styles, 0, String(), INVALID_NODE, String(), 0, HashSet<String>() };
	s.root = p_node;
	s.element(p_node, nullptr, true);
	if (r_self_contained) {
		*r_self_contained = s.external.is_empty();
	}
	if (!s.external.is_empty()) {
		return s.out.substr(0, s.external_insert_at) + "<defs>" + s.external + "</defs>" + s.out.substr(s.external_insert_at);
	}
	return s.out;
}

} // namespace HtmlUI
