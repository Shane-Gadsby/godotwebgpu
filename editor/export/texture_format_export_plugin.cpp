/**************************************************************************/
/*  texture_format_export_plugin.cpp                                      */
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

#include "texture_format_export_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "editor/export/editor_export_platform.h"
#include "editor/import/resource_importer_texture.h"
#include "editor/import/resource_importer_texture_settings.h"
#include "scene/resources/compressed_texture.h"

// Bump to discard the cached conversions when what _convert() writes changes.
static const int CONVERSION_VERSION = 1;

// The variant to read when a texture has several: BC decompresses fastest and is what desktop editors import.
static const char *vram_features[] = { "s3tc", "bptc", "etc2", "astc" };

// Every importer whose files are a 36 byte header followed by CompressedTexture2D image blocks (the loaders in
// scene/resources/compressed_texture.cpp): .ctex, .ctexarray, .ccube, .ccubearray and .ctex3d.
static bool is_convertible_importer(const String &p_importer) {
	return p_importer == "texture" || p_importer == "2d_array_texture" || p_importer == "cubemap_texture" || p_importer == "cubemap_array_texture" || p_importer == "3d_texture";
}

// The cache lives in .godot/exported, so EditorExportPlatform::_prune_stale_export_caches() empties it once it has
// gained no file for a week: a rebuild on the next export, and stale conversions never pile up.
String TextureFormatExportPlugin::_convert(const String &p_source) {
	const String cache_dir = ProjectSettings::get_singleton()->get_project_data_path().path_join("exported/texture_fallback");
	const String key = vformat("%s|%d|%d", p_source, FileAccess::get_modified_time(p_source), CONVERSION_VERSION).md5_text();
	const String cached = cache_dir.path_join(key + "." + p_source.get_extension());
	if (FileAccess::exists(cached)) {
		return cached;
	}

	Ref<FileAccess> f = FileAccess::open(p_source, FileAccess::READ);
	if (f.is_null()) {
		return String();
	}
	uint8_t header[36] = {};
	if (f->get_buffer(header, 36) != 36 || header[0] != 'G' || header[1] != 'S' || header[2] != 'T') {
		return String();
	}
	// The number of image blocks after the header: one (.ctex), the layer count, or depth plus 3D mipmap images.
	int count = 1;
	if (header[3] == 'L') {
		count = decode_uint32(header + 8);
		if (p_source.get_extension() == "ctex3d") {
			count += decode_uint32(header + 24);
		}
	} else if (header[3] != '2') {
		return String();
	}

	Vector<Ref<Image>> images;
	for (int i = 0; i < count; i++) {
		Ref<Image> image = CompressedTexture2D::load_image_from_file(f);
		if (image.is_null() || image->is_empty()) {
			return String();
		}
		if (image->is_compressed()) {
			image->decompress();
			if (image->is_compressed()) {
				return String(); // No decompressor for this format in this editor.
			}
		}
		// One format for all of them: the smallest mipmap images of a 3D texture can be stored in another.
		if (!images.is_empty() && image->get_format() != images[0]->get_format()) {
			image->convert(images[0]->get_format());
		}
		images.push_back(image);
	}

	if (p_source.get_extension() == "ctex3d") {
		// A 3D texture's mipmaps are images of their own, and block-compressed ones smaller than a block were stored
		// padded to a whole block: decompressed, they must be their real size again.
		int w = images[0]->get_width();
		int h = images[0]->get_height();
		int d = decode_uint32(header + 8);
		int index = 0;
		while (index < images.size()) {
			for (int i = 0; i < d && index < images.size(); i++, index++) {
				if (images[index]->get_width() != w || images[index]->get_height() != h) {
					images.write[index]->crop(w, h);
				}
			}
			w = MAX(1, w >> 1);
			h = MAX(1, h >> 1);
			d = MAX(1, d >> 1);
		}
	}

	DirAccess::make_dir_recursive_absolute(cache_dir);
	const String temp = cached + ".tmp";
	Ref<FileAccess> out = FileAccess::open(temp, FileAccess::WRITE);
	if (out.is_null()) {
		return String();
	}
	out->store_buffer(header, 36);
	for (const Ref<Image> &image : images) {
		// WebP and PNG hold 8 bits a channel: HDR goes out as raw half or full floats.
		const bool is_float = image->get_format() >= Image::FORMAT_RF && image->get_format() <= Image::FORMAT_RGBE9995;
		ResourceImporterTexture::save_to_ctex_format(out, image, is_float ? ResourceImporterTexture::COMPRESS_VRAM_UNCOMPRESSED : ResourceImporterTexture::COMPRESS_LOSSLESS,
				Image::USED_CHANNELS_RGBA, Image::COMPRESS_S3TC, Image::COMPRESS_PROFILE_AUTOMATIC, 1.0, Image::BasisUniversalPackerParams(), Image::BPTC_DETECT);
	}
	out.unref();
	if (DirAccess::rename_absolute(temp, cached) != OK) {
		return String();
	}
	return cached;
}

bool TextureFormatExportPlugin::needs_fallback(bool p_ships_s3tc_bptc, bool p_ships_etc2_astc, String *r_formats) {
	const bool import_bc = ResourceImporterTextureSettings::should_import_s3tc_bptc();
	const bool import_etc_astc = ResourceImporterTextureSettings::should_import_etc2_astc();
	if (r_formats) {
		*r_formats = import_bc && import_etc_astc ? String("S3TC/BPTC, ETC2/ASTC") : (import_bc ? String("S3TC/BPTC") : String("ETC2/ASTC"));
	}
	return !((import_bc && p_ships_s3tc_bptc) || (import_etc_astc && p_ships_etc2_astc));
}

void TextureFormatExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	features = p_features;
	active = needs_fallback(features.has("s3tc") || features.has("bptc"), features.has("etc2") || features.has("astc"));
	converted.clear();
	failed.clear();
}

void TextureFormatExportPlugin::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	if (!active || !FileAccess::exists(p_path + ".import")) {
		return;
	}
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(p_path + ".import") != OK || !config->has_section("remap") || config->has_section_key("remap", "path")) {
		return; // Not VRAM-compressed: one file for every platform.
	}
	Vector<String> sources;
	for (const String &key : config->get_section_keys("remap")) {
		if (key.begins_with("path.") && features.has(key.get_slicec('.', 1))) {
			return; // The export ships a variant of its own.
		}
	}
	for (const char *feature : vram_features) {
		const String key = String("path.") + feature;
		if (config->has_section_key("remap", key)) {
			sources.push_back(config->get_value("remap", key));
		}
	}
	if (sources.is_empty()) {
		return;
	}

	String lossless;
	if (is_convertible_importer(config->get_value("remap", "importer", ""))) {
		for (int i = 0; i < sources.size() && lossless.is_empty(); i++) {
			lossless = _convert(sources[i]);
		}
	}
	if (lossless.is_empty()) {
		failed.push_back(p_path);
		return; // Exported as before: it will not load, and _export_end() says so.
	}

	// Ships the lossless file in place of the variants, beside the source's imported files, under a name the Web
	// exporter's per-family texture packs do not claim (they match ".s3tc." and the like).
	const String exported = sources[0].get_basename().get_basename() + ".lossless." + sources[0].get_extension();
	for (const String &key : config->get_section_keys("remap")) {
		if (key.begins_with("path")) {
			config->erase_section_key("remap", key);
		}
	}
	config->set_value("remap", "path", exported);
	if (config->has_section("deps")) {
		config->erase_section("deps");
	}
	if (config->has_section("params")) {
		config->erase_section("params");
	}
	add_file(p_path + ".import", config->encode_to_text().to_utf8_buffer(), false);
	add_file(exported, FileAccess::get_file_as_bytes(lossless), false);
	skip();
	converted.push_back(p_path);
}

void TextureFormatExportPlugin::_export_end() {
	Ref<EditorExportPlatform> platform = get_export_platform();
	if (platform.is_valid() && !converted.is_empty()) {
		String formats;
		needs_fallback(true, true, &formats);
		String list;
		for (int i = 0; i < MIN(converted.size(), 10); i++) {
			list += "\n  " + converted[i];
		}
		if (converted.size() > 10) {
			list += "\n  " + vformat(TTR("and %d more"), converted.size() - 10);
		}
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("Texture Formats"),
				vformat(TTR("This preset exports none of the VRAM texture formats this project imports (%s), so %d textures imported as \"VRAM Compressed\" were exported losslessly packed instead. They load everywhere, but download bigger and use more video memory. Turn texture compression on in the preset to ship them compressed:%s"), formats, converted.size(), list));
	}
	if (platform.is_valid() && !failed.is_empty()) {
		String list;
		for (const String &path : failed) {
			list += "\n  " + path;
		}
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Texture Formats"),
				vformat(TTR("These textures were imported only in VRAM formats this preset does not export and could not be converted, so they will not load. Turn texture compression on in the preset, or change their import mode to Lossless:%s"), list));
	}
	converted.clear();
	failed.clear();
	active = false;
}
