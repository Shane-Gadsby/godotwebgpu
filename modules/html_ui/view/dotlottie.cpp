/**************************************************************************/
/*  dotlottie.cpp                                                       */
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

// Godot's JSON reads every number as a float and writes "2.0" back, which ThorVG's reader takes for something other than the integer
// a layer type or a flag is: put back the integers (a number outside a string that ends in ".0").
static Vector<uint8_t> integers_restored(const String &p_json) {
	const CharString in = p_json.utf8();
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

Error DotLottie::read(const String &p_path, Vector<uint8_t> &r_json) {
	Ref<ZIPReader> zip;
	zip.instantiate();
	if (zip->open(p_path) != OK) {
		return ERR_PARSE_ERROR;
	}
	// The manifest names the animations; the first one plays. Without one the first animation file of the zip does.
	String id;
	String dir = "animations/";
	String image_dir = "images/";
	if (zip->file_exists("manifest.json", true)) {
		const PackedByteArray manifest_bytes = zip->read_file("manifest.json", true);
		Ref<JSON> manifest;
		manifest.instantiate();
		if (manifest->parse(String::utf8((const char *)manifest_bytes.ptr(), manifest_bytes.size())) == OK && manifest->get_data().get_type() == Variant::DICTIONARY) {
			const Dictionary m = manifest->get_data();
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
	r_json = integers_restored(JSON::stringify(root, "", true, true));
	return OK;
}

#else // MODULE_ZIP_ENABLED

bool DotLottie::is_supported() {
	return false;
}

Error DotLottie::read(const String &, Vector<uint8_t> &) {
	return ERR_UNAVAILABLE;
}

#endif // MODULE_ZIP_ENABLED

} // namespace HtmlUI
