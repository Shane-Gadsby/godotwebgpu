/**************************************************************************/
/*  scene_feature_texture_scan.cpp                                        */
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

#include "scene_feature_texture_scan.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_compressed.h"
#include "servers/rendering/renderer_rd/scene_feature_textures.h"

using RendererRD::SceneFeatureTextures;

namespace {

struct SceneFeatureMarker {
	const char *text;
	SceneFeatureTextures::Feature feature;
};

// Godot saves only non-default properties, and each of these defaults to off, so a name in a scene means it is set.
// The same names as the web export's native-only warnings (platform/web/export/export_plugin.cpp).
const SceneFeatureMarker scene_feature_markers[] = {
	{ "atmosphere_enabled", SceneFeatureTextures::AERIAL_PERSPECTIVE },
	{ "environment_set_atmosphere", SceneFeatureTextures::AERIAL_PERSPECTIVE },
	{ "volumetric_clouds_enabled", SceneFeatureTextures::CLOUD_SHADOW },
	{ "environment_set_volumetric_clouds", SceneFeatureTextures::CLOUD_SHADOW },
	{ "Weather3D", SceneFeatureTextures::WEATHER },
	{ "WeatherPreset", SceneFeatureTextures::WEATHER },
	{ "weather_set_enabled", SceneFeatureTextures::WEATHER },
	{ "weather_set_parameter", SceneFeatureTextures::WEATHER },
	{ "shadow_clipmap_quality", SceneFeatureTextures::SHADOW_CLIPMAP },
	// The preset's lighting half turns both on from code.
	{ "CinematicPreset.apply(", SceneFeatureTextures::SHADOW_CLIPMAP },
	{ "CinematicPreset.apply(", SceneFeatureTextures::AERIAL_PERSPECTIVE },
	{ "CinematicPreset.apply_lighting(", SceneFeatureTextures::SHADOW_CLIPMAP },
	{ "CinematicPreset.apply_lighting(", SceneFeatureTextures::AERIAL_PERSPECTIVE },
};

bool bytes_contain(const Vector<uint8_t> &p_bytes, const char *p_needle) {
	const int64_t needle_len = strlen(p_needle);
	const int64_t size = p_bytes.size();
	const uint8_t *data = p_bytes.ptr();
	for (int64_t i = 0; i + needle_len <= size; i++) {
		const void *found = memchr(data + i, p_needle[0], size - needle_len - i + 1);
		if (found == nullptr) {
			return false;
		}
		i = (const uint8_t *)found - data;
		if (memcmp(data + i, p_needle, needle_len) == 0) {
			return true;
		}
	}
	return false;
}

Vector<uint8_t> read_for_scan(const String &p_path) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_null()) {
		return Vector<uint8_t>();
	}
	// Big binary files are meshes and textures, not scenes.
	constexpr uint64_t MAX_SCAN_BYTES = 64 * 1024 * 1024;
	if (f->get_length() > MAX_SCAN_BYTES) {
		return Vector<uint8_t>();
	}
	uint8_t header[4] = {};
	f->get_buffer(header, 4);
	if (header[0] == 'R' && header[1] == 'S' && header[2] == 'C' && header[3] == 'C') {
		// A compressed binary resource; the same unwrapping ResourceLoaderBinary does.
		Ref<FileAccessCompressed> fac;
		fac.instantiate();
		if (fac->open_after_magic(f) != OK) {
			return Vector<uint8_t>();
		}
		Vector<uint8_t> bytes;
		bytes.resize(fac->get_length());
		fac->get_buffer(bytes.ptrw(), bytes.size());
		return bytes;
	}
	f->seek(0);
	Vector<uint8_t> bytes;
	bytes.resize(f->get_length());
	f->get_buffer(bytes.ptrw(), bytes.size());
	return bytes;
}

void scan_dir(const String &p_dir, uint64_t &r_mask) {
	static const char *scanned_extensions[] = { "tscn", "tres", "scn", "res", "gd", "gdb", "cs" };
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	if (p_dir != "res://" && da->file_exists(".gdignore")) {
		return;
	}
	LocalVector<String> subdirs;
	da->list_dir_begin();
	for (String name = da->get_next(); !name.is_empty(); name = da->get_next()) {
		if (name.begins_with(".")) {
			continue; // ".", "..", ".godot", hidden folders.
		}
		const String path = p_dir.path_join(name);
		if (da->current_is_dir()) {
			subdirs.push_back(path);
			continue;
		}
		const String ext = name.get_extension().to_lower();
		bool scanned = false;
		for (const char *e : scanned_extensions) {
			scanned = scanned || ext == e;
		}
		if (!scanned) {
			continue;
		}
		const Vector<uint8_t> bytes = read_for_scan(path);
		for (const SceneFeatureMarker &marker : scene_feature_markers) {
			if (!(r_mask & marker.feature) && bytes_contain(bytes, marker.text)) {
				r_mask |= marker.feature;
			}
		}
	}
	da->list_dir_end();
	for (const String &subdir : subdirs) {
		scan_dir(subdir, r_mask);
	}
}

} // namespace

int64_t scene_feature_textures_for_export(const Ref<EditorExportPreset> &p_preset) {
	uint64_t mask = uint64_t(int64_t(p_preset->get_project_setting(SceneFeatureTextures::SETTING)));
	if (int(p_preset->get_project_setting("rendering/lights_and_shadows/directional_shadow/clipmap_quality")) > 0) {
		mask |= SceneFeatureTextures::SHADOW_CLIPMAP;
	}
	scan_dir("res://", mask);
	// The scan above skips hidden folders, so it never sees what importers produce (a glTF scene's imported .scn).
	scan_dir(ProjectSettings::get_singleton()->get_imported_files_path(), mask);
	// The clouds' shadow needs the atmosphere it belongs to.
	if (mask & SceneFeatureTextures::CLOUD_SHADOW) {
		mask |= SceneFeatureTextures::AERIAL_PERSPECTIVE;
	}
	return int64_t(mask);
}
