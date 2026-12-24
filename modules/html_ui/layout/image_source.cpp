/**************************************************************************/
/*  image_source.cpp                                                      */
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

#include "image_source.h"

#include "../css/css_types.h"
#include "../style/computed_style.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"

// The selection follows Blink's srcset parser and PickBestImageCandidate (probed against Chrome 159): a candidate with no
// descriptor is 1x; one that mixes descriptors is dropped, and when widths and densities are both present the widths go; with
// widths each candidate's density is its width over the source size (`sizes`, 100vw when absent); `src` joins as a 1x candidate
// when the srcset has no widths and no 1x of its own; the pick is the smallest density at or over the device ratio, else the largest.

namespace HtmlUI {

namespace {

bool is_ascii_space(char32_t c) {
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

// A non-negative decimal as the srcset descriptors allow (no exponent signs in the mantissa beyond HTML's float grammar).
bool parse_number(const String &p_text, double &r_value) {
	if (p_text.is_empty() || !p_text.is_valid_float()) {
		return false;
	}
	const char32_t first = p_text[0];
	if (!(first == '.' || (first >= '0' && first <= '9'))) {
		return false; // a sign is not allowed
	}
	r_value = p_text.to_float();
	return true;
}

bool type_is_supported(const String &p_type) {
	const String t = p_type.strip_edges().to_lower();
	if (t.is_empty()) {
		return true;
	}
	static const char *ok[] = { "image/png", "image/jpeg", "image/jpg", "image/pjpeg", "image/webp", "image/svg+xml", "image/bmp", "image/x-tga", "image/tga", nullptr };
	for (int i = 0; ok[i]; i++) {
		if (t == ok[i]) {
			return true;
		}
	}
	return false;
}

float length_to_px(TokenReader r, const MediaEnvironment &p_env, bool &r_ok) {
	ComputedStyle scratch;
	StyleContext ctx;
	ctx.style = &scratch;
	ctx.font_basis = &scratch;
	ctx.root_font_size = p_env.root_font_size;
	ctx.viewport_w = p_env.viewport_size.x;
	ctx.viewport_h = p_env.viewport_size.y;
	float px = 0.0f;
	r_ok = css_parse_length(r, ctx, px, true) && r.at_end();
	return px;
}

} // namespace

void parse_srcset(const String &p_srcset, Vector<SrcsetCandidate> &r_out) {
	const int n = p_srcset.length();
	int i = 0;
	bool any_width = false;
	Vector<SrcsetCandidate> parsed;
	while (i < n) {
		while (i < n && (is_ascii_space(p_srcset[i]) || p_srcset[i] == ',')) {
			i++;
		}
		if (i >= n) {
			break;
		}
		int start = i;
		while (i < n && !is_ascii_space(p_srcset[i])) {
			i++;
		}
		String url = p_srcset.substr(start, i - start);
		Vector<String> descriptors;
		if (url.ends_with(",")) {
			while (url.ends_with(",")) {
				url = url.substr(0, url.length() - 1);
			}
		} else {
			// Descriptors up to the next comma outside parentheses.
			String current;
			int depth = 0;
			while (i < n) {
				const char32_t c = p_srcset[i];
				if (c == '(') {
					depth++;
				} else if (c == ')') {
					depth = MAX(0, depth - 1);
				}
				if (depth == 0 && c == ',') {
					i++;
					break;
				}
				if (depth == 0 && is_ascii_space(c)) {
					if (!current.is_empty()) {
						descriptors.push_back(current);
						current = String();
					}
				} else {
					current += c;
				}
				i++;
			}
			if (!current.is_empty()) {
				descriptors.push_back(current);
			}
		}
		if (url.is_empty()) {
			continue;
		}
		SrcsetCandidate cand;
		cand.url = url;
		bool bad = false, have_w = false, have_x = false;
		for (const String &d : descriptors) {
			const char32_t unit = d[d.length() - 1];
			double v = 0.0;
			if (unit == 'w' || unit == 'W') {
				// A width is a positive integer.
				const String num = d.substr(0, d.length() - 1);
				if (have_w || have_x || !parse_number(num, v) || num.contains(".") || v <= 0.0) {
					bad = true;
				} else {
					have_w = true;
					cand.width = (float)v;
				}
			} else if (unit == 'x' || unit == 'X') {
				if (have_w || have_x || !parse_number(d.substr(0, d.length() - 1), v) || v <= 0.0) {
					bad = true;
				} else {
					have_x = true;
					cand.density = (float)v;
				}
			} else {
				bad = true; // (includes the height descriptor, which is not supported)
			}
		}
		if (bad) {
			continue;
		}
		any_width = any_width || have_w;
		parsed.push_back(cand);
	}
	r_out.append_array(parsed);
}

float evaluate_sizes(const String &p_sizes, const MediaEnvironment &p_env) {
	css_note_viewport_read();
	const float fallback = p_env.viewport_size.x; // 100vw
	if (p_sizes.strip_edges().is_empty()) {
		return fallback;
	}
	CssTokenList tokens;
	css_tokenize(p_sizes, tokens);
	TokenReader all(tokens);
	TokenReader part;
	while (all.split_comma(part)) {
		// The length is the last component: a dimension, a number, or a function (calc, min, max, clamp) through its closing
		// parenthesis; what is before it is the media condition, if any.
		int end = part.n;
		while (end > 0 && (part.t[end - 1].type == CSS_TOKEN_WHITESPACE || part.t[end - 1].type == CSS_TOKEN_EOF)) {
			end--;
		}
		if (end == 0) {
			continue;
		}
		int start = end - 1;
		if (part.t[start].type == CSS_TOKEN_CLOSE_PAREN) {
			int depth = 0;
			for (int k = end - 1; k >= 0; k--) {
				if (part.t[k].type == CSS_TOKEN_CLOSE_PAREN) {
					depth++;
				} else if (part.t[k].type == CSS_TOKEN_FUNCTION || part.t[k].type == CSS_TOKEN_OPEN_PAREN) {
					depth--;
					if (depth == 0) {
						start = k;
						break;
					}
				}
			}
			if (part.t[start].type != CSS_TOKEN_FUNCTION) {
				continue; // a lone parenthesised group is a condition with no length
			}
		}
		bool ok = false;
		const float px = length_to_px(TokenReader(part.t + start, end - start), p_env, ok);
		if (!ok) {
			continue;
		}
		bool has_condition = false;
		CssTokenList condition;
		for (int k = 0; k < start; k++) {
			condition.push_back(part.t[k]);
			has_condition = has_condition || part.t[k].type != CSS_TOKEN_WHITESPACE;
		}
		if (!has_condition || css_media_query_matches(condition, p_env)) {
			return px;
		}
	}
	return fallback;
}

namespace {

bool candidates_from(const String &p_srcset, const String &p_sizes, const String &p_src, const MediaEnvironment &p_env, ImageSource &r_out) {
	Vector<SrcsetCandidate> raw;
	parse_srcset(p_srcset, raw);
	bool any_width = false, any_density = false;
	for (const SrcsetCandidate &c : raw) {
		any_width = any_width || c.width > 0.0f;
		any_density = any_density || c.width <= 0.0f;
	}
	const bool had_widths = any_width; // src does not join a srcset that was written with widths, even when a mix drops them
	struct Cand {
		String url;
		float density;
	};
	Vector<Cand> list;
	const float source_size = any_width ? evaluate_sizes(p_sizes, p_env) : 0.0f;
	for (const SrcsetCandidate &c : raw) {
		if (c.width > 0.0f) {
			list.push_back({ c.url, source_size > 0.0f ? c.width / source_size : 0.0f });
		} else {
			list.push_back({ c.url, c.density });
		}
	}
	if (any_width && any_density) {
		// A mixed list keeps the density candidates alone.
		list.clear();
		for (const SrcsetCandidate &c : raw) {
			if (c.width <= 0.0f) {
				list.push_back({ c.url, c.density });
			}
		}
		any_width = false;
	}
	if (!p_src.is_empty() && !had_widths) {
		bool has_one = false;
		for (const Cand &c : list) {
			has_one = has_one || c.density == 1.0f;
		}
		if (!has_one) {
			list.push_back({ p_src, 1.0f });
		}
	}
	if (list.is_empty()) {
		return false;
	}
	// Stable by density, the first of two equal densities wins.
	for (int a = 1; a < list.size(); a++) {
		const Cand key = list[a];
		int b = a - 1;
		while (b >= 0 && list[b].density > key.density) {
			list.write[b + 1] = list[b];
			b--;
		}
		list.write[b + 1] = key;
	}
	const float dpr = p_env.device_pixel_ratio > 0.0f ? p_env.device_pixel_ratio : 1.0f;
	int pick = list.size() - 1;
	for (int a = 0; a < list.size() - 1; a++) {
		if (list[a].density >= dpr) {
			pick = a;
			break;
		}
	}
	r_out.url = list[pick].url;
	r_out.density = list[pick].density > 0.0f ? list[pick].density : 1.0f;
	return true;
}

} // namespace

int video_can_play_type(const String &p_type) {
	const String t = p_type.strip_edges();
	const int semi = t.find_char(';');
	const String essence = (semi < 0 ? t : t.substr(0, semi)).strip_edges().to_lower();
	if (essence != "video/ogg" && essence != "application/ogg") {
		return 0;
	}
	if (semi < 0) {
		return 1;
	}
	int result = 1;
	for (const String &raw : t.substr(semi + 1).split(";")) {
		const String param = raw.strip_edges();
		const int eq = param.find_char('=');
		if (eq < 0 || param.substr(0, eq).strip_edges().to_lower() != "codecs") {
			continue;
		}
		String value = param.substr(eq + 1).strip_edges();
		if (value.begins_with("'")) {
			return 0;
		}
		if (value.length() >= 2 && value.begins_with("\"") && value.ends_with("\"")) {
			value = value.substr(1, value.length() - 2);
		}
		if (value.strip_edges().is_empty()) {
			continue; // codecs="" names nothing
		}
		for (const String &codec : value.split(",")) {
			const String c = codec.strip_edges().to_lower();
			if (c != "theora" && c != "vorbis") {
				return 0;
			}
		}
		result = 2;
	}
	return result;
}

void select_video_sources(const Dom &p_dom, NodeId p_video, const MediaEnvironment *p_env, Vector<String> &r_urls) {
	static const StringName src_name("src"), type_name("type"), media_name("media"), source_tag("source");
	static const MediaEnvironment default_env;
	const MediaEnvironment &env = p_env ? *p_env : default_env;
	for (NodeId s = p_dom.get(p_video).first_child; s != INVALID_NODE; s = p_dom.get(s).next_sibling) {
		const Node &sn = p_dom.get(s);
		if (sn.type != NODE_ELEMENT || sn.tag != source_tag || sn.internal) {
			continue;
		}
		const String *src = p_dom.get_attribute(s, src_name);
		if (!src || src->strip_edges().is_empty()) {
			continue;
		}
		if (const String *media = p_dom.get_attribute(s, media_name)) {
			CssTokenList tokens;
			css_tokenize(*media, tokens);
			if (!media->strip_edges().is_empty() && !css_media_query_matches(tokens, env)) {
				continue;
			}
		}
		if (const String *type = p_dom.get_attribute(s, type_name)) {
			if (!type->strip_edges().is_empty() && video_can_play_type(*type) == 0) {
				continue;
			}
		}
		r_urls.push_back(src->strip_edges());
	}
}

bool is_web_address(const String &p_url) {
	const String url = p_url.strip_edges().substr(0, 6).to_lower();
	return url.begins_with("http:") || url.begins_with("https:") || url.begins_with("//");
}

void get_web_resource_urls(const String &p_tag, const String &p_attribute, const String &p_value, const String &p_input_type, Vector<String> &r_urls) {
	const bool image_input = p_tag == "input" && p_input_type.to_lower() == "image";
	if (p_attribute == "srcset" && (p_tag == "img" || p_tag == "source")) {
		Vector<SrcsetCandidate> candidates;
		parse_srcset(p_value, candidates);
		for (const SrcsetCandidate &c : candidates) {
			if (is_web_address(c.url)) {
				r_urls.push_back(c.url);
			}
		}
		return;
	}
	const bool loads = (p_attribute == "src" && (p_tag == "img" || p_tag == "source" || p_tag == "video" || p_tag == "audio" || image_input)) || (p_attribute == "poster" && p_tag == "video");
	if (loads && is_web_address(p_value)) {
		r_urls.push_back(p_value.strip_edges());
	}
}

ImageSource select_image_source(const Dom &p_dom, NodeId p_img, const MediaEnvironment *p_env) {
	static const StringName src_name("src"), srcset_name("srcset"), sizes_name("sizes"), type_name("type"), media_name("media"), source_tag("source"), picture_tag("picture");
	ImageSource result;
	const String *src_attr = p_dom.get_attribute(p_img, src_name);
	const String src = src_attr ? src_attr->strip_edges() : String();
	const Node &img = p_dom.get(p_img);
	const bool in_picture = img.parent != INVALID_NODE && p_dom.get(img.parent).tag == picture_tag;
	const String *own_srcset = p_dom.get_attribute(p_img, srcset_name);
	if (!in_picture && (!own_srcset || own_srcset->strip_edges().is_empty())) {
		result.url = src_attr ? *src_attr : String();
		return result;
	}
	static const MediaEnvironment default_env;
	const MediaEnvironment &env = p_env ? *p_env : default_env;
	if (in_picture) {
		for (NodeId s = img.parent != INVALID_NODE ? p_dom.get(img.parent).first_child : INVALID_NODE; s != INVALID_NODE && s != p_img; s = p_dom.get(s).next_sibling) {
			const Node &sn = p_dom.get(s);
			if (sn.type != NODE_ELEMENT || sn.tag != source_tag) {
				continue;
			}
			const String *srcset = p_dom.get_attribute(s, srcset_name);
			if (!srcset || srcset->strip_edges().is_empty()) {
				continue;
			}
			if (const String *type = p_dom.get_attribute(s, type_name)) {
				if (!type_is_supported(*type)) {
					continue;
				}
			}
			if (const String *media = p_dom.get_attribute(s, media_name)) {
				CssTokenList tokens;
				css_tokenize(*media, tokens);
				if (!media->strip_edges().is_empty() && !css_media_query_matches(tokens, env)) {
					continue;
				}
			}
			const String *sizes = p_dom.get_attribute(s, sizes_name);
			if (candidates_from(*srcset, sizes ? *sizes : String(), String(), env, result)) {
				return result;
			}
		}
	}
	const String *sizes = p_dom.get_attribute(p_img, sizes_name);
	if (own_srcset && candidates_from(*own_srcset, sizes ? *sizes : String(), src, env, result)) {
		return result;
	}
	result = ImageSource();
	result.url = src_attr ? *src_attr : String();
	return result;
}

} // namespace HtmlUI
