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

static bool truthy(const Variant &p_value) {
	if (p_value.get_type() == Variant::BOOL) {
		return p_value;
	}
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		return (double)p_value != 0.0; // version 1 wrote a loop count
	}
	return false;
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
		if (id.is_empty() || !(type == "Color" || type == "Scalar" || type == "Vector")) {
			continue;
		}
		if (rule.get("animations", Variant()).get_type() == Variant::ARRAY && !p_animation_id.is_empty()) {
			const Array only = rule["animations"];
			if (!only.is_empty() && !only.has(p_animation_id)) {
				continue;
			}
		}
		Dictionary property;
		if (rule.get("keyframes", Variant()).get_type() == Variant::ARRAY) {
			property["a"] = 1;
			property["k"] = rule["keyframes"];
		} else if (rule.has("value")) {
			property["a"] = 0;
			property["k"] = rule["value"];
		} else {
			continue;
		}
		Dictionary slot;
		slot["p"] = property;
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
	for (const String &f : p_zip->get_files()) {
		if ((f.begins_with("s/") || f.begins_with("states/")) && f.ends_with(".json")) {
			r_info.state_machine_count++;
		}
	}
}

Error DotLottie::read(const String &p_path, Vector<uint8_t> &r_json, Info *r_info) {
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
		}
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

Error DotLottie::read(const String &, Vector<uint8_t> &, Info *) {
	return ERR_UNAVAILABLE;
}

String DotLottie::theme_to_slots(const Variant &, const String &) {
	return String();
}

#endif // MODULE_ZIP_ENABLED

} // namespace HtmlUI
