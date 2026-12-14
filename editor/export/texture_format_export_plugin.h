/**************************************************************************/
/*  texture_format_export_plugin.h                                        */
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

#pragma once

#include "editor/export/editor_export_plugin.h"

// A texture imported as "VRAM Compressed" exists only in the formats the project imports (S3TC/BPTC, ETC2/ASTC), and an
// export keeps only the ones its preset ships. A preset that ships none of them (a Web preset with both
// vram_texture_compression options off, say) used to export no data for such a texture at all, so it never loaded.
// This plugin ships those textures decompressed and losslessly packed instead, whatever their import settings, so
// texture compression can be switched on and off in the preset alone (webgpu_notes/TASKS.md 4.132).
class TextureFormatExportPlugin : public EditorExportPlugin {
	GDSOFTCLASS(TextureFormatExportPlugin, EditorExportPlugin);

	bool active = false;
	HashSet<String> features;
	Vector<String> converted;
	Vector<String> failed;

	// Writes a lossless copy of an imported VRAM texture file (any .ctex* kind) to a cache under .godot/exported.
	static String _convert(const String &p_source);

protected:
	String get_name() const override { return "TextureFormat"; }

	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	void _export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) override;
	void _export_end() override;

public:
	// True when an export that ships these VRAM format families (from its "s3tc"/"bptc" and "etc2"/"astc" features)
	// ships none of the ones this project imports textures in, so its VRAM-compressed textures go out losslessly packed
	// instead. r_formats names the families the project imports.
	static bool needs_fallback(bool p_ships_s3tc_bptc, bool p_ships_etc2_astc, String *r_formats = nullptr);
};
