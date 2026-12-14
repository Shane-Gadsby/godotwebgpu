/**************************************************************************/
/*  theme_variant_preview.cpp                                             */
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

#include "theme_variant_preview.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/settings/editor_settings.h"
#include "scene/theme/theme_db.h"

namespace HtmlUI {

ThemeVariantPreview *ThemeVariantPreview::singleton = nullptr;

const float ThemeVariantPreview::SIZES[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 3.0f };
const int ThemeVariantPreview::SIZE_COUNT = 6;

Vector<String> ThemeVariantPreview::get_offered_variants() {
	HashSet<String> names;
	names.insert("light");
	names.insert("dark");
	names.insert("high-contrast");
	if (ThemeDB::get_singleton()) {
		for (const String &name : ThemeDB::get_singleton()->get_theme_variants()) {
			names.insert(name);
		}
	}
	Vector<String> sorted;
	for (const String &name : names) {
		sorted.push_back(name);
	}
	sorted.sort();
	return sorted;
}

String ThemeVariantPreview::get_project_variant() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return ps && ps->has_setting("gui/theme/variant") ? String(ps->get_setting("gui/theme/variant")).strip_edges() : String();
}

float ThemeVariantPreview::get_project_scale() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return ps && ps->has_setting("gui/theme/root_font_scale") ? CLAMP((float)(double)ps->get_setting("gui/theme/root_font_scale"), 0.25f, 4.0f) : 1.0f;
}

void ThemeVariantPreview::_bind_methods() {
	ClassDB::bind_method(D_METHOD("choose_variant", "variant"), &ThemeVariantPreview::choose_variant);
	ClassDB::bind_method(D_METHOD("choose_scale", "scale"), &ThemeVariantPreview::choose_scale);
}

void ThemeVariantPreview::_rebuild() {
	clear();
	variant_names = get_offered_variants();
	ThemeDB *db = ThemeDB::get_singleton();
	const String current = db ? db->get_theme_variant() : String();
	const float scale = db ? db->get_root_font_scale() : 1.0f;
	const String project_variant = get_project_variant();

	add_radio_check_item(vformat(TTR("Project Default (%s)"), project_variant.is_empty() ? TTR("none") : project_variant), ID_PROJECT_DEFAULT);
	set_item_checked(get_item_index(ID_PROJECT_DEFAULT), current == project_variant);
	for (int i = 0; i < variant_names.size(); i++) {
		if (variant_names[i] == project_variant) {
			continue;
		}
		add_radio_check_item(variant_names[i], ID_VARIANT_BASE + i);
		set_item_checked(get_item_index(ID_VARIANT_BASE + i), current == variant_names[i]);
	}
	add_separator(TTR("Root Font Size (rem)"));
	add_radio_check_item(vformat(TTR("Project Default (%d%%)"), (int)Math::round(get_project_scale() * 100.0f)), ID_SIZE_PROJECT_DEFAULT);
	set_item_checked(get_item_index(ID_SIZE_PROJECT_DEFAULT), Math::is_equal_approx(scale, get_project_scale()));
	for (int i = 0; i < SIZE_COUNT; i++) {
		if (Math::is_equal_approx(SIZES[i], get_project_scale())) {
			continue;
		}
		add_radio_check_item(vformat("%d%%", (int)Math::round(SIZES[i] * 100.0f)), ID_SIZE_BASE + i);
		set_item_checked(get_item_index(ID_SIZE_BASE + i), Math::is_equal_approx(scale, SIZES[i]));
	}
}

void ThemeVariantPreview::_id_pressed(int p_id) {
	if (p_id == ID_PROJECT_DEFAULT) {
		choose_variant(String());
	} else if (p_id >= ID_VARIANT_BASE && p_id < ID_SIZE_PROJECT_DEFAULT) {
		const int index = p_id - ID_VARIANT_BASE;
		if (index < variant_names.size()) {
			choose_variant(variant_names[index]);
		}
	} else if (p_id == ID_SIZE_PROJECT_DEFAULT) {
		choose_scale(0.0f);
	} else if (p_id >= ID_SIZE_BASE && p_id - ID_SIZE_BASE < SIZE_COUNT) {
		choose_scale(SIZES[p_id - ID_SIZE_BASE]);
	}
}

void ThemeVariantPreview::choose_variant(const String &p_variant) {
	ThemeDB *db = ThemeDB::get_singleton();
	ERR_FAIL_NULL(db);
	db->set_theme_variant(p_variant.is_empty() ? get_project_variant() : p_variant);
	_remember(p_variant, 0.0f, true, false);
}

void ThemeVariantPreview::choose_scale(float p_scale) {
	ThemeDB *db = ThemeDB::get_singleton();
	ERR_FAIL_NULL(db);
	db->set_root_font_scale(p_scale <= 0.0f ? get_project_scale() : p_scale);
	_remember(String(), p_scale, false, true);
}

// The choice is the editor's, kept with the project's other editor metadata; "" and 0 are the project's own and are not stored.
void ThemeVariantPreview::_remember(const String &p_variant, float p_scale, bool p_variant_set, bool p_scale_set) {
	if (!EditorSettings::get_singleton()) {
		return;
	}
	if (p_variant_set) {
		EditorSettings::get_singleton()->set_project_metadata("html_ui", "preview_theme_variant", p_variant);
	}
	if (p_scale_set) {
		EditorSettings::get_singleton()->set_project_metadata("html_ui", "preview_root_font_scale", p_scale);
	}
}

void ThemeVariantPreview::_restore() {
	if (EditorNode::get_singleton() && !EditorNode::get_singleton()->is_connected("scene_pre_save", callable_mp(this, &ThemeVariantPreview::_scene_pre_save))) {
		EditorNode::get_singleton()->connect("scene_pre_save", callable_mp(this, &ThemeVariantPreview::_scene_pre_save));
		EditorNode::get_singleton()->connect("scene_post_save", callable_mp(this, &ThemeVariantPreview::_scene_post_save));
	}
	ThemeDB *db = ThemeDB::get_singleton();
	if (!db || !EditorSettings::get_singleton()) {
		return;
	}
	const String variant = EditorSettings::get_singleton()->get_project_metadata("html_ui", "preview_theme_variant", String());
	const float scale = EditorSettings::get_singleton()->get_project_metadata("html_ui", "preview_root_font_scale", 0.0f);
	if (!variant.is_empty()) {
		db->set_theme_variant(variant);
	}
	if (scale > 0.0f) {
		db->set_root_font_scale(scale);
	}
}

void ThemeVariantPreview::_scene_pre_save(const String &p_path) {
	ThemeDB *db = ThemeDB::get_singleton();
	if (!db || saving_from_preview) {
		return;
	}
	preview_variant = db->get_theme_variant();
	preview_scale = db->get_root_font_scale();
	if (preview_variant == get_project_variant() && Math::is_equal_approx(preview_scale, get_project_scale())) {
		return;
	}
	saving_from_preview = true;
	db->set_theme_variant(get_project_variant());
	db->set_root_font_scale(get_project_scale());
}

void ThemeVariantPreview::_scene_post_save(const String &p_path) {
	ThemeDB *db = ThemeDB::get_singleton();
	if (!db || !saving_from_preview) {
		return;
	}
	saving_from_preview = false;
	db->set_theme_variant(preview_variant);
	db->set_root_font_scale(preview_scale);
}

void ThemeVariantPreview::install() {
	if (singleton || !EditorNode::get_singleton()) {
		return;
	}
	singleton = memnew(ThemeVariantPreview);
	EditorNode::get_singleton()->add_tool_submenu_item(TTR("Preview Theme Variant"), singleton);
	// After the editor has finished starting: its own signals do not exist yet while its constructor runs.
	callable_mp(singleton, &ThemeVariantPreview::_restore).call_deferred();
}

void ThemeVariantPreview::uninstall() {
	if (!singleton) {
		return;
	}
	if (EditorNode::get_singleton()) {
		EditorNode::get_singleton()->remove_tool_menu_item(TTR("Preview Theme Variant"));
	}
	singleton = nullptr;
}

ThemeVariantPreview::ThemeVariantPreview() {
	set_name("ThemeVariantPreview");
	connect("about_to_popup", callable_mp(this, &ThemeVariantPreview::_rebuild));
	connect("id_pressed", callable_mp(this, &ThemeVariantPreview::_id_pressed));
	// The items are made when the menu opens (about_to_popup), not here: the editor has no theme yet while it starts, and a
	// PopupMenu shapes each item's text as it is added, which without a font printed one TextLine error per item.
}

} // namespace HtmlUI
