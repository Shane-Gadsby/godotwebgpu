/**************************************************************************/
/*  lottie_json.cpp                                                       */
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

#include "lottie_json.h"

#include "core/io/json.h"
#include "core/variant/dictionary.h"

namespace HtmlUI {

Vector<uint8_t> LottieJson::stringify(const Variant &p_value) {
	const CharString in = JSON::stringify(p_value, "", true, true).utf8();
	const int len = in.length();
	Vector<uint8_t> out;
	bool in_string = false;
	for (int i = 0; i < len; i++) {
		const char c = in[i];
		if (in_string) {
			out.push_back(c);
			if (c == '\\' && i + 1 < len) {
				out.push_back(in[++i]);
			} else if (c == '"') {
				in_string = false;
			}
			continue;
		}
		if (c == '"') {
			in_string = true;
		} else if (c == '.' && i > 0 && in[i - 1] >= '0' && in[i - 1] <= '9' && i + 1 < len && in[i + 1] == '0') {
			// A fraction that is only zeros: drop it.
			int j = i + 1;
			while (j < len && in[j] == '0') {
				j++;
			}
			const bool more = j < len && ((in[j] >= '1' && in[j] <= '9') || in[j] == 'e' || in[j] == 'E');
			if (!more) {
				i = j - 1;
				continue;
			}
		}
		out.push_back(c);
	}
	return out;
}

// lottie-web's checkVersion(): whether the version string is below p_minimum (an equal or missing version is not).
static bool is_below_version(const String &p_version, const int (&p_minimum)[3]) {
	const Vector<String> parts = p_version.split(".");
	if (parts.is_empty() || p_version.is_empty()) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		const int have = i < parts.size() ? parts[i].to_int() : 0;
		if (p_minimum[i] > have) {
			return true;
		}
		if (have > p_minimum[i]) {
			return false;
		}
	}
	return false;
}

// What an old file needs, by the version it names: colours on a 0 to 1 scale (below 4.1.9) and its paths marked closed (below 4.4.18).
struct Legacy {
	bool colours = false;
	bool closing = false;
	bool any() const { return colours || closing; }
};

static Legacy legacy_of(const String &p_version) {
	static const int colours_from[3] = { 4, 1, 9 };
	static const int closing_from[3] = { 4, 4, 18 };
	Legacy l;
	l.colours = is_below_version(p_version, colours_from);
	l.closing = is_below_version(p_version, closing_from);
	return l;
}

static void divide_colour(Variant &r_colour) {
	if (r_colour.get_type() != Variant::ARRAY) {
		return;
	}
	Array c = r_colour;
	for (int i = 0; i < MIN(4, c.size()); i++) {
		c[i] = double(c[i]) / 255.0;
	}
	r_colour = c;
}

// An old file says a path is closed on the shape (`"closed"`) or the mask (`"cl"`), not in the path itself, where ThorVG reads it:
// a closed ellipse came out with its last segment a straight chord (lottie-web's checkShapes() puts the flag in, below 4.4.18).
static void set_path_closed(Variant &r_path_property, bool p_closed) {
	if (r_path_property.get_type() != Variant::DICTIONARY) {
		return;
	}
	Dictionary prop = r_path_property;
	Variant k = prop.get("k", Variant());
	if (k.get_type() == Variant::DICTIONARY) {
		Dictionary path = k;
		if (path.has("i")) {
			path["c"] = p_closed;
			prop["k"] = path;
		}
	} else if (k.get_type() == Variant::ARRAY) {
		Array keys = k;
		for (int j = 0; j < keys.size(); j++) {
			if (keys[j].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary key = keys[j];
			for (const char *which : { "s", "e" }) {
				if (key.has(which) && key[which].get_type() == Variant::ARRAY && Array(key[which]).size() > 0 && Array(key[which])[0].get_type() == Variant::DICTIONARY) {
					Array values = key[which];
					Dictionary path = values[0];
					path["c"] = p_closed;
					values[0] = path;
					key[which] = values;
				}
			}
			keys[j] = key;
		}
		prop["k"] = keys;
	}
	r_path_property = prop;
}

static void fix_shapes(Array &r_shapes, const Legacy &p_legacy) {
	for (int i = 0; i < r_shapes.size(); i++) {
		if (r_shapes[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary shape = r_shapes[i];
		const String type = shape.get("ty", "");
		if (type == "gr") {
			Array items = shape.get("it", Array());
			fix_shapes(items, p_legacy);
			shape["it"] = items;
		} else if (type == "sh" && p_legacy.closing && shape.has("ks")) {
			Variant ks = shape["ks"];
			set_path_closed(ks, bool(shape.get("closed", false)));
			shape["ks"] = ks;
		} else if (p_legacy.colours && (type == "fl" || type == "st") && shape.has("c") && shape["c"].get_type() == Variant::DICTIONARY) {
			Dictionary colour = shape["c"];
			Variant k = colour.get("k", Variant());
			if (k.get_type() == Variant::ARRAY && Array(k).size() > 0 && Array(k)[0].get_type() == Variant::DICTIONARY && Dictionary(Array(k)[0]).has("i")) {
				Array keys = k;
				for (int j = 0; j < keys.size(); j++) {
					if (keys[j].get_type() != Variant::DICTIONARY) {
						continue;
					}
					Dictionary key = keys[j];
					if (key.has("s")) {
						Variant s = key["s"];
						divide_colour(s);
						key["s"] = s;
					}
					if (key.has("e")) {
						Variant e = key["e"];
						divide_colour(e);
						key["e"] = e;
					}
					keys[j] = key;
				}
				colour["k"] = keys;
			} else {
				divide_colour(k);
				colour["k"] = k;
			}
			shape["c"] = colour;
		} else {
			continue;
		}
		r_shapes[i] = shape;
	}
}

static void fix_layers(Array &r_layers, const Legacy &p_legacy) {
	for (int i = 0; i < r_layers.size(); i++) {
		if (r_layers[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary layer = r_layers[i];
		if (int(layer.get("ty", 0)) == 4 && layer.has("shapes")) {
			Array shapes = layer["shapes"];
			fix_shapes(shapes, p_legacy);
			layer["shapes"] = shapes;
			r_layers[i] = layer;
		}
		if (p_legacy.closing && layer.has("masksProperties") && layer["masksProperties"].get_type() == Variant::ARRAY) {
			Array masks = layer["masksProperties"];
			for (int j = 0; j < masks.size(); j++) {
				if (masks[j].get_type() == Variant::DICTIONARY && Dictionary(masks[j]).has("pt")) {
					Dictionary mask = masks[j];
					Variant pt = mask["pt"];
					set_path_closed(pt, bool(mask.get("cl", false)));
					mask["pt"] = pt;
					masks[j] = mask;
				}
			}
			layer["masksProperties"] = masks;
			r_layers[i] = layer;
		}
	}
}

bool LottieJson::normalise_legacy_colours(const uint8_t *p_data, size_t p_size, Vector<uint8_t> &r_out) {
	// The version is the first `"v":"` (a string; the vertices of a path are arrays), so the usual file is not parsed at all.
	const String text = String::utf8((const char *)p_data, (int)p_size);
	int at = text.find("\"v\"");
	while (at >= 0) {
		int p = at + 3;
		while (p < text.length() && (text[p] == ' ' || text[p] == ':')) {
			p++;
		}
		if (p < text.length() && text[p] == '"') {
			break;
		}
		at = text.find("\"v\"", at + 3);
	}
	if (at < 0) {
		return false;
	}
	int start = at + 3;
	while (text[start] != '"') {
		start++;
	}
	const int end = text.find_char('"', start + 1);
	if (end < 0 || !legacy_of(text.substr(start + 1, end - start - 1)).any()) {
		return false;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return false;
	}
	Dictionary root = json->get_data();
	const Legacy legacy = legacy_of(String(root.get("v", "")));
	if (!legacy.any()) {
		return false; // that "v" was not the file's own
	}
	Array layers = root.get("layers", Array());
	fix_layers(layers, legacy);
	root["layers"] = layers;
	Array assets = root.get("assets", Array());
	for (int i = 0; i < assets.size(); i++) {
		if (assets[i].get_type() == Variant::DICTIONARY && Dictionary(assets[i]).has("layers")) {
			Dictionary asset = assets[i];
			Array inner = asset["layers"];
			fix_layers(inner, legacy);
			asset["layers"] = inner;
			assets[i] = asset;
		}
	}
	root["assets"] = assets;
	r_out = stringify(root);
	return true;
}

} // namespace HtmlUI
