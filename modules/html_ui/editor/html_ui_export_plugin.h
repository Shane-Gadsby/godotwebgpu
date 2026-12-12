/**************************************************************************/
/*  html_ui_export_plugin.h                                               */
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

#ifdef TOOLS_ENABLED

#include "editor/export/editor_export_plugin.h"

// Exports the .svg files a page names, as the source text HtmlView reads (task 233).
//
// The editor imports every .svg as a texture, and an export of an imported file holds the imported texture and not the file, so a
// project that ran fine from the editor found no SVG source once exported (`<img src="icon.svg">` was 0x0 and drew nothing, with
// no filter for non-resource files set). Without it, HtmlView could only show the texture, a raster at the import's scale, and
// the vector would be gone: no sharp scaling, no inline `currentColor`, nothing under an ancestor's transform.
//
// The setting `html_ui/export/svg_files` chooses which: 0 the .svg files the exported .html and .css files name (`src`, `href`,
// `url()`; relative paths are read against the file that names them), 1 every .svg file of the project, 2 none (the filter for
// non-resource files, or nothing). A file already added by another route is not added again.

class HtmlUIExportPlugin : public EditorExportPlugin {
	GDCLASS(HtmlUIExportPlugin, EditorExportPlugin);

	HashSet<String> added;
	int mode = 0;

protected:
	virtual void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	virtual void _export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) override;

public:
	virtual String get_name() const override { return "HtmlUI"; }

	// The paths of the .svg files a text names (an HTML or CSS source), resolved against p_base_dir; those that exist. Tests call it.
	static void find_svg_references(const String &p_text, const String &p_base_dir, Vector<String> &r_paths);
};

#endif // TOOLS_ENABLED
