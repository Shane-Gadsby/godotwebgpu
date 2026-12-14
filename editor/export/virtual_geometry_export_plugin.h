/**************************************************************************/
/*  virtual_geometry_export_plugin.h                                      */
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

// What an export does with virtual geometry's page files (rendering/virtual_geometry/page_files). A scene is imported with its
// meshes saved without their arrays and its page file beside it (in res://.godot/imported/), and no export packs that file by
// itself: an import lists it among its files, which an export does not read. Without it the scene loses its meshes.
// - A platform that may stream pages (native) gets the file added to its pack.
// - The web has no virtual geometry: the file would be packed only to be read once, for the arrays, when the mesh loads, and
//   the scene carries data nothing there draws. The scene is exported with whole meshes instead (every array in the resource,
//   no virtual geometry data), and the file is left out.
class VirtualGeometryExportPlugin : public EditorExportPlugin {
	GDSOFTCLASS(VirtualGeometryExportPlugin, EditorExportPlugin);

public:
	// Whether a platform with these export features cannot draw virtual geometry.
	static bool platform_lacks_virtual_geometry(const HashSet<String> &p_features);
	// The page files an imported scene lists among its files (its .import file), empty if it has none.
	static Vector<String> get_scene_page_files(const String &p_scene_path);
	// Replaces every mesh reachable from the scene that is saved without its arrays by a whole copy (one per mesh, so sharing
	// stays). Whether anything changed.
	static bool make_meshes_whole(Node *p_root);

private:
	void _add_page_files(const Vector<String> &p_files);
	Vector<uint8_t> _make_whole_scene(const String &p_path);

protected:
	String get_name() const override { return "VirtualGeometry"; }

	void _export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) override;
};
