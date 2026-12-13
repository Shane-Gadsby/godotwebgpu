/**************************************************************************/
/*  dotlottie.cpp                                                         */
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

#include "dotlottie.h"

#include "lottie_json.h"

#include "core/crypto/crypto_core.h"
#include "core/io/json.h"
#include "core/variant/dictionary.h"

#include "modules/modules_enabled.gen.h" // MODULE_ZIP_ENABLED

#ifdef MODULE_ZIP_ENABLED
#include "modules/zip/zip_reader.h"
#endif

namespace HtmlUI {

bool DotLottie::is_zip(const uint8_t *p_data, size_t p_size) {
	return p_size >= 4 && p_data[0] == 'P' && p_data[1] == 'K' && p_data[2] == 3 && p_data[3] == 4;
}

#ifdef MODULE_ZIP_ENABLED

bool DotLottie::is_supported() {
	return true;
}

static String image_mime(const String &p_name) {
	const String ext = p_name.get_extension().to_lower();
	if (ext == "jpg" || ext == "jpeg") {
		return "image/jpeg";
	}
	if (ext == "webp") {
		return "image/webp";
	}
	if (ext == "svg") {
		return "image/svg+xml";
	}
	return "image/png";
}

static bool is_dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY;
}

static bool is_number_variant(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

static bool truthy(const Variant &p_value) {
	if (p_value.get_type() == Variant::BOOL) {
		return p_value;
	}
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		return (double)p_value != 0.0; // version 1 wrote a loop count
	}
	return false;
}

// A number array of a rule (a colour has its three channels in a slot: dotlottie-rs drops the alpha), as Lottie writes it.
static Array number_array(const Variant &p_value, int p_max = -1) {
	Array out;
	if (p_value.get_type() != Variant::ARRAY) {
		return out;
	}
	const Array in = p_value;
	for (int i = 0; i < in.size() && (p_max < 0 || i < p_max); i++) {
		out.push_back(in[i]);
	}
	return out;
}

// A dotLottie keyframe ({frame, value, inTangent, outTangent, valueInTangent, valueOutTangent, hold}) as the Lottie keyframe ThorVG reads
// ({t, s, i, o, ti, to, h}). p_convert makes the value; a keyframe that is already in Lottie's own form ({t, s}) passes as it is.
static Array convert_keyframes(const Array &p_keyframes, Variant (*p_convert)(const Variant &)) {
	Array out;
	for (const Variant &item : p_keyframes) {
		if (!is_dict(item)) {
			continue;
		}
		const Dictionary kf = item;
		if (!kf.has("frame")) {
			out.push_back(kf);
			continue;
		}
		Dictionary k;
		k["t"] = kf["frame"];
		k["s"] = p_convert(kf.get("value", Variant()));
		if (is_dict(kf.get("inTangent", Variant()))) {
			k["i"] = kf["inTangent"];
		}
		if (is_dict(kf.get("outTangent", Variant()))) {
			k["o"] = kf["outTangent"];
		}
		if (kf.get("valueInTangent", Variant()).get_type() == Variant::ARRAY) {
			k["ti"] = kf["valueInTangent"];
		}
		if (kf.get("valueOutTangent", Variant()).get_type() == Variant::ARRAY) {
			k["to"] = kf["valueOutTangent"];
		}
		if (kf.has("hold")) {
			k["h"] = truthy(kf["hold"]) ? 1 : 0;
		}
		out.push_back(k);
	}
	return out;
}

static Variant convert_colour(const Variant &p_value) {
	return number_array(p_value, 3);
}
static Variant convert_same(const Variant &p_value) {
	return p_value;
}

// A gradient's stops [{offset, color: [r, g, b, a]}] as Lottie keeps them: every stop's offset and colour, then every stop's offset and alpha.
static Variant convert_gradient(const Variant &p_value) {
	Array colours, alphas;
	if (p_value.get_type() == Variant::ARRAY) {
		for (const Variant &stop : Array(p_value)) {
			if (!is_dict(stop)) {
				continue;
			}
			const Array c = number_array(Dictionary(stop).get("color", Variant()));
			if (c.size() < 4 || !is_number_variant(Dictionary(stop).get("offset", Variant()))) {
				continue;
			}
			colours.push_back(Dictionary(stop)["offset"]);
			colours.push_back(c[0]);
			colours.push_back(c[1]);
			colours.push_back(c[2]);
			alphas.push_back(Dictionary(stop)["offset"]);
			alphas.push_back(c[3]);
		}
	}
	colours.append_array(alphas);
	return colours;
}

// A bezier path value ({vertices, inTangents, outTangents, closed}, the tangents relative to their vertex and zero when left out) as the
// {i, o, v, c} object Lottie's path property holds. Empty when the vertices are not a list of points or a tangent list is not as long.
static Dictionary convert_path_object(const Variant &p_value) {
	Dictionary out;
	if (!is_dict(p_value)) {
		return out;
	}
	const Dictionary v = p_value;
	const auto points = [](const Variant &p_points, Array &r_out) {
		if (p_points.get_type() != Variant::ARRAY) {
			return false;
		}
		for (const Variant &pt : Array(p_points)) {
			const Array xy = number_array(pt, 2);
			if (xy.size() != 2) {
				return false;
			}
			r_out.push_back(xy);
		}
		return true;
	};
	Array vertices, in_tangents, out_tangents;
	if (!points(v.get("vertices", Variant()), vertices) || vertices.is_empty()) {
		return out;
	}
	if (v.has("inTangents") ? !points(v["inTangents"], in_tangents) : false) {
		return out;
	}
	if (v.has("outTangents") ? !points(v["outTangents"], out_tangents) : false) {
		return out;
	}
	const auto zeros = [&](Array &r_points) {
		if (r_points.is_empty()) {
			for (int i = 0; i < vertices.size(); i++) {
				Array z;
				z.push_back(0);
				z.push_back(0);
				r_points.push_back(z);
			}
		}
	};
	zeros(in_tangents);
	zeros(out_tangents);
	if (in_tangents.size() != vertices.size() || out_tangents.size() != vertices.size()) {
		return out;
	}
	out["i"] = in_tangents;
	out["o"] = out_tangents;
	out["v"] = vertices;
	out["c"] = truthy(v.get("closed", false));
	return out;
}

// A keyframed path wraps the path object in a one element array, a static one does not.
static Variant convert_path_keyframe(const Variant &p_value) {
	Array wrapped;
	wrapped.push_back(convert_path_object(p_value));
	return wrapped;
}

// A text value ({text, fontName, fontSize, fillColor, ...}) as a Lottie text document.
static Variant convert_text(const Variant &p_value) {
	Dictionary d;
	if (!is_dict(p_value)) {
		return d;
	}
	const Dictionary v = p_value;
	static const char *names[][2] = { { "text", "t" }, { "fontName", "f" }, { "fontSize", "s" }, { "fillColor", "fc" }, { "strokeColor", "sc" }, { "strokeWidth", "sw" }, { "strokeOverFill", "of" }, { "lineHeight", "lh" }, { "tracking", "tr" }, { "baselineShift", "ls" }, { "wrapSize", "sz" }, { "wrapPosition", "ps" } };
	for (const auto &n : names) {
		if (v.has(n[0])) {
			d[n[1]] = v[n[0]];
		}
	}
	static const char *justify[] = { "Left", "Right", "Center", "JustifyLastLeft", "JustifyLastRight", "JustifyLastCenter", "JustifyLastFull" };
	static const char *caps[] = { "Regular", "AllCaps", "SmallCaps" };
	for (int i = 0; i < 7; i++) {
		if (String(v.get("justify", "")) == justify[i]) {
			d["j"] = i;
		}
	}
	for (int i = 0; i < 3; i++) {
		if (String(v.get("textCaps", "")) == caps[i]) {
			d["ca"] = i;
		}
	}
	return d;
}

String DotLottie::merge_slots(const String &p_base, const String &p_over) {
	if (p_base.is_empty()) {
		return p_over;
	}
	if (p_over.is_empty()) {
		return p_base;
	}
	Dictionary merged;
	for (const String &text : { p_base, p_over }) {
		const Variant parsed = JSON::parse_string(text);
		if (!is_dict(parsed)) {
			continue;
		}
		const Dictionary d = parsed;
		for (const Variant &key : d.keys()) {
			merged[key] = d[key];
		}
	}
	if (merged.is_empty()) {
		return String();
	}
	const Vector<uint8_t> bytes = LottieJson::stringify(merged);
	return String::utf8((const char *)bytes.ptr(), bytes.size());
}

String DotLottie::theme_to_slots(const Variant &p_theme, const String &p_animation_id) {
	if (!is_dict(p_theme) || Dictionary(p_theme).get("rules", Variant()).get_type() != Variant::ARRAY) {
		return String();
	}
	const Array rules = Dictionary(p_theme)["rules"];
	Dictionary slots;
	for (int i = 0; i < rules.size(); i++) {
		if (!is_dict(rules[i])) {
			continue;
		}
		const Dictionary rule = rules[i];
		const String type = String(rule.get("type", ""));
		const String id = String(rule.get("id", ""));
		if (id.is_empty()) {
			continue;
		}
		if (rule.get("animations", Variant()).get_type() == Variant::ARRAY && !p_animation_id.is_empty()) {
			const Array only = rule["animations"];
			if (!only.is_empty() && !only.has(p_animation_id)) {
				continue;
			}
		}
		const bool has_keyframes = rule.get("keyframes", Variant()).get_type() == Variant::ARRAY;
		const bool has_value = rule.has("value");
		Dictionary slot;
		if (type == "Color" || type == "Scalar" || type == "Vector" || type == "Position") {
			Variant (*convert)(const Variant &) = type == "Color" ? convert_colour : convert_same;
			Dictionary property;
			if (has_keyframes) {
				property["a"] = 1;
				property["k"] = convert_keyframes(rule["keyframes"], convert);
			} else if (has_value) {
				property["a"] = 0;
				property["k"] = convert(rule["value"]);
			} else {
				continue;
			}
			slot["p"] = property;
		} else if (type == "Gradient") {
			// {"p": {"k": {"a": 0, "k": [stops]}, "p": how many stops}}
			Dictionary property, gradient;
			int stops = 0;
			if (has_keyframes) {
				const Array kfs = rule["keyframes"];
				stops = kfs.is_empty() || !is_dict(kfs[0]) ? 0 : Array(Dictionary(kfs[0]).get("value", Array())).size();
				gradient["a"] = 1;
				gradient["k"] = convert_keyframes(kfs, convert_gradient);
			} else if (has_value && rule["value"].get_type() == Variant::ARRAY) {
				stops = Array(rule["value"]).size();
				gradient["a"] = 0;
				gradient["k"] = convert_gradient(rule["value"]);
			} else {
				continue;
			}
			if (stops <= 0) {
				continue;
			}
			property["k"] = gradient;
			property["p"] = stops;
			slot["p"] = property;
		} else if (type == "BezierPath") {
			// {"p": {"a": 0, "k": {i, o, v, c}}}, or keyframes whose values are [{i, o, v, c}]
			Dictionary property;
			if (has_keyframes) {
				const Array kfs = convert_keyframes(rule["keyframes"], convert_path_keyframe);
				bool usable = !kfs.is_empty();
				for (const Variant &kf : kfs) {
					const Array s = is_dict(kf) ? Array(Dictionary(kf).get("s", Array())) : Array();
					if (s.size() != 1 || !is_dict(s[0]) || Dictionary(s[0]).is_empty()) {
						usable = false;
					}
				}
				if (!usable) {
					continue;
				}
				property["a"] = 1;
				property["k"] = kfs;
			} else if (has_value) {
				const Dictionary path = convert_path_object(rule["value"]);
				if (path.is_empty()) {
					continue;
				}
				property["a"] = 0;
				property["k"] = path;
			} else {
				continue;
			}
			slot["p"] = property;
		} else if (type == "Text") {
			// {"p": {"k": [{"t": frame, "s": document}]}}
			Array kfs;
			if (has_keyframes) {
				for (const Variant &item : Array(rule["keyframes"])) {
					const Variant text_value = is_dict(item) ? Dictionary(item).get("value", Variant()) : Variant();
					if (is_dict(text_value) && Dictionary(text_value).has("text")) {
						Dictionary k;
						k["t"] = Dictionary(item).get("frame", 0);
						k["s"] = convert_text(Dictionary(item)["value"]);
						kfs.push_back(k);
					}
				}
			} else if (has_value && is_dict(rule["value"]) && Dictionary(rule["value"]).has("text")) {
				Dictionary k;
				k["t"] = 0;
				k["s"] = convert_text(rule["value"]);
				kfs.push_back(k);
			}
			if (kfs.is_empty()) {
				continue;
			}
			Dictionary property;
			property["k"] = kfs;
			slot["p"] = property;
		} else if (type == "Image") {
			// {"p": {"w": 40, "h": 40, "u": "", "p": "data:image/png;base64,...", "e": 1}}: a picture the file holds, as ThorVG reads them
			if (!has_value || !is_dict(rule["value"])) {
				continue;
			}
			const Dictionary value = rule["value"];
			const String src = String(value.get("src", ""));
			if (!src.begins_with("data:")) {
				continue; // ThorVG reads embedded pictures only, no file by path and no URL
			}
			Dictionary image;
			if (value.has("width") && value.has("height")) {
				image["w"] = value["width"];
				image["h"] = value["height"];
			}
			image["u"] = "";
			image["p"] = src;
			image["e"] = 1;
			slot["p"] = image;
		} else {
			continue;
		}
		slots[id] = slot;
	}
	if (slots.is_empty()) {
		return String();
	}
	const Vector<uint8_t> bytes = LottieJson::stringify(slots);
	return String::utf8((const char *)bytes.ptr(), bytes.size());
}

// The manifest's entry for the animation, then its themes (version 2: t/<id>.json, an early draft had themes/<id>.json).
static void _read_info(const Ref<ZIPReader> &p_zip, const Dictionary &p_manifest, const String &p_id, bool p_v2, DotLottie::Info &r_info) {
	Dictionary entry;
	const Array animations = p_manifest.get("animations", Array());
	for (int i = 0; i < animations.size(); i++) {
		if (is_dict(animations[i]) && String(Dictionary(animations[i]).get("id", "")) == p_id) {
			entry = animations[i];
			break;
		}
	}
	if (entry.has("autoplay")) {
		r_info.has_autoplay = true;
		r_info.autoplay = truthy(entry["autoplay"]);
	}
	if (entry.has("loop")) {
		r_info.has_loop = true;
		r_info.loop = truthy(entry["loop"]);
	}
	if (entry.has("loopCount") && (entry["loopCount"].get_type() == Variant::INT || entry["loopCount"].get_type() == Variant::FLOAT)) {
		r_info.loop_count = MAX(0, (int)(double)entry["loopCount"]);
	}
	const String mode = String(entry.get("playMode", "")).to_lower();
	const String direction = String(entry.get("direction", ""));
	const bool reverse = mode == "reverse" || mode == "reverse-bounce" || direction == "-1" || direction.to_lower() == "reverse";
	r_info.bounce = mode == "bounce" || mode == "reverse-bounce";
	if (entry.has("speed") && (entry["speed"].get_type() == Variant::INT || entry["speed"].get_type() == Variant::FLOAT)) {
		r_info.has_speed = true;
		r_info.speed = Math::abs((float)(double)entry["speed"]);
	}
	if (reverse) {
		r_info.has_speed = true;
		r_info.speed = -r_info.speed;
	}
	// The themes this animation may use: the ones its entry lists (version 2), else every one whose own list is empty or has it.
	Vector<String> listed;
	if (entry.get("themes", Variant()).get_type() == Variant::ARRAY) {
		for (const Variant &t : Array(entry["themes"])) {
			listed.push_back(String(t));
		}
	}
	const Array themes = p_manifest.get("themes", Array());
	for (int i = 0; i < themes.size(); i++) {
		if (!is_dict(themes[i])) {
			continue;
		}
		const Dictionary t = themes[i];
		const String tid = String(t.get("id", ""));
		if (tid.is_empty() || r_info.themes.has(tid)) {
			continue;
		}
		if (!listed.is_empty() && !listed.has(tid)) {
			continue;
		}
		if (t.get("animations", Variant()).get_type() == Variant::ARRAY) {
			const Array only = t["animations"];
			if (!only.is_empty() && !only.has(p_id)) {
				continue;
			}
		}
		String file = String(p_v2 ? "t/" : "themes/") + tid + ".json";
		if (!p_zip->file_exists(file, true)) {
			file = (p_v2 ? "themes/" : "t/") + tid + ".json";
		}
		String slots;
		if (p_zip->file_exists(file, true)) {
			const PackedByteArray bytes = p_zip->read_file(file, true);
			Ref<JSON> theme;
			theme.instantiate();
			if (theme->parse(String::utf8((const char *)bytes.ptr(), bytes.size())) == OK) {
				slots = DotLottie::theme_to_slots(theme->get_data(), p_id);
			}
		}
		r_info.theme_ids.push_back(tid);
		r_info.themes[tid] = slots;
	}
	const String initial = String(entry.get("initialTheme", entry.get("defaultTheme", "")));
	if (!initial.is_empty() && r_info.themes.has(initial)) {
		r_info.initial_theme = initial;
	}
	// The state machines: the manifest's list gives the order, then any other file of s/ (version 2) or states/ (the early draft).
	Vector<String> ids;
	const Array listed_machines = p_manifest.get("stateMachines", Array());
	for (int i = 0; i < listed_machines.size(); i++) {
		if (is_dict(listed_machines[i])) {
			ids.push_back(String(Dictionary(listed_machines[i]).get("id", "")));
		}
	}
	for (const String &f : p_zip->get_files()) {
		if ((f.begins_with("s/") || f.begins_with("states/")) && f.ends_with(".json") && !ids.has(f.get_file().get_basename())) {
			ids.push_back(f.get_file().get_basename());
		}
	}
	for (const String &sid : ids) {
		String file = "s/" + sid + ".json";
		if (!p_zip->file_exists(file, true)) {
			file = "states/" + sid + ".json";
		}
		if (sid.is_empty() || !p_zip->file_exists(file, true) || r_info.state_machines.has(sid)) {
			continue;
		}
		const PackedByteArray bytes = p_zip->read_file(file, true);
		r_info.state_machines[sid] = String::utf8((const char *)bytes.ptr(), bytes.size());
		r_info.state_machine_ids.push_back(sid);
		r_info.state_machine_count++;
	}
}

Error DotLottie::read(const String &p_path, Vector<uint8_t> &r_json, Info *r_info, const String &p_animation_id) {
	Ref<ZIPReader> zip;
	zip.instantiate();
	if (zip->open(p_path) != OK) {
		return ERR_PARSE_ERROR;
	}
	// The manifest names the animations; the first one plays. Without one the first animation file of the zip does.
	String id;
	String dir = "animations/";
	String image_dir = "images/";
	Dictionary manifest_dict;
	if (zip->file_exists("manifest.json", true)) {
		const PackedByteArray manifest_bytes = zip->read_file("manifest.json", true);
		Ref<JSON> manifest;
		manifest.instantiate();
		if (manifest->parse(String::utf8((const char *)manifest_bytes.ptr(), manifest_bytes.size())) == OK && manifest->get_data().get_type() == Variant::DICTIONARY) {
			const Dictionary m = manifest->get_data();
			manifest_dict = m;
			if (String(m.get("version", "1")).begins_with("2")) {
				dir = "a/";
				image_dir = "i/";
			}
			const Array animations = m.get("animations", Array());
			if (!animations.is_empty() && animations[0].get_type() == Variant::DICTIONARY) {
				id = String(Dictionary(animations[0]).get("id", ""));
			}
			if (!p_animation_id.is_empty()) {
				id = p_animation_id; // a state machine's state names it
			}
		}
	}
	if (!p_animation_id.is_empty() && (id != p_animation_id || !zip->file_exists(dir + id + ".json", true))) {
		return ERR_FILE_NOT_FOUND; // asked for an animation this file does not have
	}
	if (id.is_empty() || !zip->file_exists(dir + id + ".json", true)) {
		id = String();
		for (const String &f : zip->get_files()) {
			if ((f.begins_with("animations/") || f.begins_with("a/")) && f.ends_with(".json")) {
				dir = f.left(f.find_char('/') + 1);
				image_dir = dir == "a/" ? "i/" : "images/";
				id = f.get_file().get_basename();
				break;
			}
		}
	}
	if (id.is_empty()) {
		return ERR_PARSE_ERROR;
	}
	const PackedByteArray animation = zip->read_file(dir + id + ".json", true);
	if (animation.is_empty()) {
		return ERR_PARSE_ERROR;
	}
	if (r_info) {
		*r_info = Info();
		_read_info(zip, manifest_dict, id, dir == "a/", *r_info);
		r_info->animation_id = id;
		const Array listed = manifest_dict.get("animations", Array());
		for (int i = 0; i < listed.size(); i++) {
			if (is_dict(listed[i])) {
				r_info->animation_ids.push_back(String(Dictionary(listed[i]).get("id", "")));
			}
		}
		if (r_info->animation_ids.is_empty()) {
			r_info->animation_ids.push_back(id);
		}
		// Fonts (version 2's f/ folder): what a text layer's fPath names, which the player cannot read from a path.
		for (const String &f : zip->get_files()) {
			const String ext = f.get_extension().to_lower();
			if (f.begins_with("f/") && (ext == "ttf" || ext == "otf") && f.get_file() != String()) {
				const PackedByteArray bytes = zip->read_file(f, true);
				if (!bytes.is_empty() && bytes.size() <= 16 * 1024 * 1024) {
					r_info->fonts[f] = bytes;
					r_info->fonts[f.get_file()] = bytes;
				}
			}
		}
	}

	// Images: ThorVG reads embedded ones only (a file is refused), so an asset that names a file in the zip gets the file's bytes as a data URI.
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(String::utf8((const char *)animation.ptr(), animation.size())) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return ERR_PARSE_ERROR;
	}
	Dictionary root = json->get_data();
	bool changed = false;
	Array assets = root.get("assets", Array());
	for (int i = 0; i < assets.size(); i++) {
		if (assets[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary asset = assets[i];
		if (!asset.has("p") || asset.get("e", 0).operator int() == 1 || String(asset["p"]).begins_with("data:")) {
			continue;
		}
		const String name = String(asset["p"]);
		const String file = image_dir + name.get_file();
		if (!zip->file_exists(file, true)) {
			continue;
		}
		const PackedByteArray bytes = zip->read_file(file, true);
		asset["p"] = "data:" + image_mime(name) + ";base64," + CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
		asset["u"] = "";
		asset["e"] = 1;
		assets[i] = asset;
		changed = true;
	}
	if (!changed) {
		r_json.resize(animation.size());
		memcpy(r_json.ptrw(), animation.ptr(), animation.size());
		return OK;
	}
	root["assets"] = assets;
	r_json = LottieJson::stringify(root);
	return OK;
}

#else // MODULE_ZIP_ENABLED

bool DotLottie::is_supported() {
	return false;
}

Error DotLottie::read(const String &, Vector<uint8_t> &, Info *, const String &) {
	return ERR_UNAVAILABLE;
}

String DotLottie::theme_to_slots(const Variant &, const String &) {
	return String();
}

#endif // MODULE_ZIP_ENABLED

} // namespace HtmlUI
