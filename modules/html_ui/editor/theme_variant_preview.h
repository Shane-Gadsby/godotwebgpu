/**************************************************************************/
/*  theme_variant_preview.h                                               */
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

#include "scene/gui/popup_menu.h"

// Project > Tools > Preview Theme Variant: the editor shows the project as one of its theme variants (ThemeDB.theme_variant) and at a
// root font size (ThemeDB.root_font_scale), so the 2D canvas, the native Controls of the edited scene and every HtmlView page can be
// looked at in dark, high-contrast or a larger rem without running the game. It is the editor's own state: nothing is written into a
// scene or a theme, a game run from the editor starts from the project settings (gui/theme/variant, gui/theme/root_font_scale), and
// the choice is remembered for this project in the editor's project metadata.

namespace HtmlUI {

class ThemeVariantPreview : public PopupMenu {
	GDCLASS(ThemeVariantPreview, PopupMenu);

	enum {
		ID_PROJECT_DEFAULT = 0,
		ID_VARIANT_BASE = 100,
		ID_SIZE_PROJECT_DEFAULT = 200,
		ID_SIZE_BASE = 201,
	};

	Vector<String> variant_names;

	static ThemeVariantPreview *singleton;
	static const float SIZES[];
	static const int SIZE_COUNT;

	void _rebuild();
	void _id_pressed(int p_id);
	void _restore();
	// A scene is saved as the project is, not as it is previewed: a property linked to a style variable would otherwise be written
	// with the previewed value (a dark background colour in a scene that is light by default).
	bool saving_from_preview = false;
	String preview_variant;
	float preview_scale = 1.0f;
	void _scene_pre_save(const String &p_path);
	void _scene_post_save(const String &p_path);
	void _remember(const String &p_variant, float p_scale, bool p_variant_set, bool p_scale_set);

protected:
	static void _bind_methods();

public:
	// The variants the menu offers: what the themes' style sheets have rules for, plus light, dark and high-contrast.
	static Vector<String> get_offered_variants();
	static String get_project_variant();
	static float get_project_scale();

	// What choosing an item does, for a test without a pointer.
	void choose_variant(const String &p_variant); // "" is the project's own
	void choose_scale(float p_scale); // 0 is the project's own

	static void install();
	static void uninstall();

	ThemeVariantPreview();
};

} // namespace HtmlUI
