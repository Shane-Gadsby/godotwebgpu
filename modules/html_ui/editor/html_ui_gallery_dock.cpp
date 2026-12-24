/**************************************************************************/
/*  html_ui_gallery_dock.cpp                                              */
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

#ifdef TOOLS_ENABLED

#include "html_ui_gallery_dock.h"

#include "html_ui_gallery.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_node.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/image_texture.h"

HtmlUIGalleryDock *HtmlUIGalleryDock::singleton = nullptr;

template <typename... Args>
static Array list_of(Args... p_args) {
	Array a;
	(a.push_back(Variant(p_args)), ...);
	return a;
}

static const int MAX_TILES = 400; // a page of the grid: more would be minutes of drawing

HtmlUIGalleryDock::HtmlUIGalleryDock() {
	singleton = this;
	set_name(TTRC("HTML Gallery"));
	set_layout_key("HTML Gallery");
	set_icon_name("Image");
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_custom_minimum_size(Size2(0, 260 * EDSCALE));
	set_available_layouts(EditorDock::DOCK_LAYOUT_ALL);
	if (EditorSettings::get_singleton()) {
		set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("docks/open_html_gallery", TTRC("Open HTML Gallery Dock")));
	} else {
		set_dock_shortcut(ED_SHORTCUT("docks/open_html_gallery", TTRC("Open HTML Gallery Dock"), Key::NONE));
	}

	gallery = memnew(HtmlUIGallery);
	add_child(gallery);
	gallery->connect("cell_rendered", callable_mp(this, &HtmlUIGalleryDock::_on_cell_rendered));
	gallery->connect("cell_failed", callable_mp(this, &HtmlUIGalleryDock::_on_cell_failed));
	gallery->connect("queue_finished", callable_mp(this, &HtmlUIGalleryDock::_on_queue_finished));

	VBoxContainer *box = memnew(VBoxContainer);
	box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	add_child(box);

	HBoxContainer *source_row = memnew(HBoxContainer);
	box->add_child(source_row);
	Label *root_label = memnew(Label(TTR("Folder")));
	source_row->add_child(root_label);
	root_edit = memnew(LineEdit);
	root_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	root_edit->set_tooltip_text(TTR("The folder whose pages are shown: screens, components (a page named <tag>.sample.html next to the template) and any other .html file."));
	root_edit->connect("text_submitted", callable_mp(this, &HtmlUIGalleryDock::_scan).unbind(1));
	source_row->add_child(root_edit);
	Button *scan_button = memnew(Button(TTR("Scan")));
	scan_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIGalleryDock::_scan));
	source_row->add_child(scan_button);
	Label *golden_label = memnew(Label(TTR("Goldens")));
	source_row->add_child(golden_label);
	golden_edit = memnew(LineEdit);
	golden_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	golden_edit->set_tooltip_text(TTR("The folder of the golden pictures: <folder>/<page>/<state>.png. The gallery test (modules/html_ui/tests/gallery/run.sh) compares against the same files."));
	source_row->add_child(golden_edit);
	compare_check = memnew(CheckBox(TTR("Compare")));
	compare_check->set_pressed(true);
	compare_check->set_tooltip_text(TTR("Mark each picture that differs from its golden."));
	source_row->add_child(compare_check);

	HBoxContainer *pick_row = memnew(HBoxContainer);
	box->add_child(pick_row);
	page_pick = memnew(OptionButton);
	page_pick->set_tooltip_text(TTR("The page, or all of them."));
	pick_row->add_child(page_pick);
	states_menu = memnew(MenuButton);
	states_menu->set_text(TTR("States"));
	states_menu->set_flat(false);
	{
		PopupMenu *pm = states_menu->get_popup();
		pm->set_hide_on_checkable_item_selection(false);
		const PackedStringArray names = HtmlUIGallery::get_state_names();
		for (int i = 0; i < names.size(); i++) {
			pm->add_check_item(String(names[i]).replace("_", " ").capitalize(), i);
			pm->set_item_checked(i, true);
		}
		pm->connect("id_pressed", callable_mp(pm, &PopupMenu::toggle_item_checked));
	}
	pick_row->add_child(states_menu);
	style_pick = memnew(OptionButton);
	style_pick->set_tooltip_text(TTR("The look: the page as it is, one of the style sheets in the folder's styles/, or each."));
	pick_row->add_child(style_pick);
	variant_pick = memnew(OptionButton);
	variant_pick->set_tooltip_text(TTR("The theme variant: the page as it is, or each variant its style sheets have rules for."));
	pick_row->add_child(variant_pick);
	scheme_pick = memnew(OptionButton);
	scheme_pick->add_item(TTR("Scheme: as is"), 0);
	scheme_pick->add_item(TTR("Scheme: light"), 1);
	scheme_pick->add_item(TTR("Scheme: dark"), 2);
	scheme_pick->add_item(TTR("Scheme: light and dark"), 3);
	pick_row->add_child(scheme_pick);
	scale_pick = memnew(OptionButton);
	scale_pick->add_item(TTR("Text: 100%"), 0);
	scale_pick->add_item(TTR("Text: 150%"), 1);
	scale_pick->add_item(TTR("Text: 200%"), 2);
	scale_pick->add_item(TTR("Text: 100%, 150%, 200%"), 3);
	pick_row->add_child(scale_pick);
	draw_button = memnew(Button(TTR("Draw")));
	draw_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIGalleryDock::_draw));
	pick_row->add_child(draw_button);
	Button *stop_button = memnew(Button(TTR("Stop")));
	stop_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIGalleryDock::_stop));
	pick_row->add_child(stop_button);
	write_button = memnew(Button(TTR("Write Goldens")));
	write_button->set_tooltip_text(TTR("Save the pictures on screen as the golden pictures. Look at them first: they become what the gallery test expects."));
	write_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIGalleryDock::_write_goldens));
	pick_row->add_child(write_button);

	status = memnew(Label);
	status->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	box->add_child(status);

	scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	box->add_child(scroll);
	grid = memnew(HFlowContainer);
	grid->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->add_child(grid);

	zoom_dialog = memnew(AcceptDialog);
	zoom_dialog->set_title(TTR("Gallery cell"));
	zoom_picture = memnew(TextureRect);
	zoom_picture->set_expand_mode(TextureRect::EXPAND_FIT_WIDTH_PROPORTIONAL);
	zoom_picture->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	zoom_dialog->add_child(zoom_picture);
	add_child(zoom_dialog);

	_fill_pick_lists();
	_update_status(TTR("Scan a folder, pick what to see and press Draw."));
}

HtmlUIGalleryDock::~HtmlUIGalleryDock() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void HtmlUIGalleryDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (EditorSettings::get_singleton()) {
				const String root = EditorSettings::get_singleton()->get_project_metadata("html_ui_gallery", "root", "");
				const String golden = EditorSettings::get_singleton()->get_project_metadata("html_ui_gallery", "golden", "");
				root_edit->set_text(root.is_empty() ? String(FileAccess::exists("res://ui_kit/kit.css") ? "res://ui_kit" : "res://") : root);
				golden_edit->set_text(golden.is_empty() ? String("res://tests/gallery/golden") : golden);
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree() && !scanned && gallery && !root_edit->get_text().is_empty()) {
				_scan();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (gallery) {
				gallery->clear_queue();
			}
		} break;
	}
}

void HtmlUIGalleryDock::set_root(const String &p_root) {
	root_edit->set_text(p_root);
}

void HtmlUIGalleryDock::_remember() {
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata("html_ui_gallery", "root", root_edit->get_text());
		EditorSettings::get_singleton()->set_project_metadata("html_ui_gallery", "golden", golden_edit->get_text());
	}
}

void HtmlUIGalleryDock::_update_status(const String &p_text) {
	status->set_text(p_text);
}

void HtmlUIGalleryDock::_scan() {
	_stop();
	_clear_tiles();
	const int count = gallery->scan(root_edit->get_text().strip_edges());
	scanned = true;
	_fill_pick_lists();
	_remember();
	String text = vformat(TTR("%d pages in %s."), count, root_edit->get_text());
	const PackedStringArray problems = gallery->get_problems();
	if (!problems.is_empty()) {
		text += " " + String(problems[0]);
	}
	_update_status(text);
}

void HtmlUIGalleryDock::_fill_pick_lists() {
	page_pick->clear();
	page_pick->add_item(TTR("All pages"), 0);
	style_pick->clear();
	style_pick->add_item(TTR("Look: as is"), 0);
	style_pick->add_item(TTR("Look: every style"), 1);
	variant_pick->clear();
	variant_pick->add_item(TTR("Variant: as is"), 0);
	variant_pick->add_item(TTR("Variant: every one"), 1);
	const TypedArray<Dictionary> entries = gallery->get_entries();
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary e = entries[i];
		page_pick->add_item(vformat("%s (%s)", String(e["id"]), String(e["kind"])), i + 1);
		page_pick->set_item_metadata(i + 1, e["id"]);
	}
}

Dictionary HtmlUIGalleryDock::_options() const {
	Dictionary o;
	const int page = page_pick->get_selected();
	if (page > 0) {
		PackedStringArray one;
		one.push_back(page_pick->get_item_metadata(page));
		o["entries"] = one;
	}
	PackedStringArray states;
	const PackedStringArray names = HtmlUIGallery::get_state_names();
	PopupMenu *pm = states_menu->get_popup();
	for (int i = 0; i < names.size(); i++) {
		if (pm->is_item_checked(i)) {
			states.push_back(names[i]);
		}
	}
	o["states"] = states;
	if (style_pick->get_selected() == 1) {
		o["styles"] = list_of("*");
	}
	if (variant_pick->get_selected() == 1) {
		o["variants"] = list_of("*");
	}
	switch (scheme_pick->get_selected()) {
		case 1:
			o["schemes"] = list_of("light");
			break;
		case 2:
			o["schemes"] = list_of("dark");
			break;
		case 3:
			o["schemes"] = list_of("light", "dark");
			break;
		default:
			break;
	}
	switch (scale_pick->get_selected()) {
		case 1:
			o["scales"] = list_of(1.5);
			break;
		case 2:
			o["scales"] = list_of(2.0);
			break;
		case 3:
			o["scales"] = list_of(1.0, 1.5, 2.0);
			break;
		default:
			break;
	}
	return o;
}

void HtmlUIGalleryDock::_clear_tiles() {
	for (int i = grid->get_child_count() - 1; i >= 0; i--) {
		Node *c = grid->get_child(i);
		grid->remove_child(c);
		memdelete(c);
	}
	tiles.clear();
	tile_of.clear();
}

void HtmlUIGalleryDock::_stop() {
	gallery->clear_queue();
}

void HtmlUIGalleryDock::_draw() {
	if (!scanned) {
		_scan();
	}
	_stop();
	_clear_tiles();
	TypedArray<Dictionary> cells = gallery->make_cells(_options());
	if (cells.is_empty()) {
		_update_status(TTR("Nothing to draw: no page matches, or the states picked have no element to act on."));
		return;
	}
	const int total = cells.size();
	if (total > MAX_TILES) {
		cells.resize(MAX_TILES);
	}
	for (int i = 0; i < cells.size(); i++) {
		Tile t;
		t.cell = cells[i];
		VBoxContainer *tile_box = memnew(VBoxContainer);
		tile_box->add_theme_constant_override("separation", 0);
		t.picture = memnew(TextureRect);
		t.picture->set_custom_minimum_size(Size2(320, 180) * EDSCALE);
		t.picture->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		t.picture->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
		t.picture->connect(SceneStringName(gui_input), callable_mp(this, &HtmlUIGalleryDock::_tile_input).bind(i));
		tile_box->add_child(t.picture);
		t.caption = memnew(Label);
		t.caption->set_text(String(t.cell["id"]));
		t.caption->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		t.caption->set_custom_minimum_size(Size2(320 * EDSCALE, 0));
		t.caption->set_tooltip_text(String(t.cell["id"]));
		t.caption->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		tile_box->add_child(t.caption);
		grid->add_child(tile_box);
		tile_of[String(t.cell["id"])] = tiles.size();
		tiles.push_back(t);
	}
	gallery->queue_cells(cells);
	_remember();
	_update_status(total > MAX_TILES ? vformat(TTR("Drawing the first %d of %d cells: pick fewer pages or states for the rest."), (int)MAX_TILES, total) : vformat(TTR("Drawing %d cells."), total));
}

void HtmlUIGalleryDock::_on_cell_rendered(const Dictionary &p_cell, const Ref<Image> &p_image) {
	HashMap<String, int>::Iterator it = tile_of.find(String(p_cell["id"]));
	if (!it) {
		return;
	}
	Tile &t = tiles.write[it->value];
	t.image = p_image;
	t.picture->set_texture(ImageTexture::create_from_image(p_image));
	if (compare_check->is_pressed()) {
		const String golden_dir = golden_edit->get_text().strip_edges();
		const String path = gallery->get_golden_path(p_cell, golden_dir);
		if (!FileAccess::exists(path)) {
			t.verdict = "new";
			t.caption->add_theme_color_override("font_color", Color(1.0, 0.8, 0.3));
			t.caption->set_text(String(p_cell["id"]) + "  (no golden)");
		} else if (gallery->compare_cell(p_cell, p_image, golden_dir)) {
			t.verdict = "same";
			t.caption->add_theme_color_override("font_color", Color(0.5, 0.9, 0.5));
		} else {
			t.verdict = "differs";
			t.caption->add_theme_color_override("font_color", Color(1.0, 0.45, 0.45));
			t.caption->set_text(String(p_cell["id"]) + "  (differs)");
			t.caption->set_tooltip_text(gallery->get_last_failure());
		}
	}
}

void HtmlUIGalleryDock::_on_cell_failed(const Dictionary &p_cell, const String &p_message) {
	HashMap<String, int>::Iterator it = tile_of.find(String(p_cell["id"]));
	if (it) {
		Tile &t = tiles.write[it->value];
		t.caption->set_text(String(p_cell["id"]) + "  (failed)");
		t.caption->set_tooltip_text(p_message);
		t.caption->add_theme_color_override("font_color", Color(1.0, 0.45, 0.45));
	}
	_update_status(p_message);
}

void HtmlUIGalleryDock::_on_queue_finished(int p_rendered) {
	int differs = 0;
	int fresh = 0;
	for (const Tile &t : tiles) {
		differs += t.verdict == "differs" ? 1 : 0;
		fresh += t.verdict == "new" ? 1 : 0;
	}
	String text = vformat(TTR("%d cells drawn."), p_rendered);
	if (compare_check->is_pressed()) {
		text += " " + vformat(TTR("%d differ from their golden, %d have none."), differs, fresh);
	}
	_update_status(text);
}

void HtmlUIGalleryDock::_write_goldens() {
	const String golden_dir = golden_edit->get_text().strip_edges();
	int written = 0;
	for (Tile &t : tiles) {
		if (t.image.is_valid() && gallery->compare_cell(t.cell, t.image, golden_dir, 0.0, true)) {
			t.verdict = "same";
			t.caption->set_text(String(t.cell["id"]));
			t.caption->add_theme_color_override("font_color", Color(0.5, 0.9, 0.5));
			written++;
		}
	}
	_remember();
	_update_status(vformat(TTR("Wrote %d golden pictures to %s."), written, golden_dir));
}

void HtmlUIGalleryDock::_tile_input(const Ref<InputEvent> &p_event, int p_index) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT && p_index >= 0 && p_index < tiles.size() && tiles[p_index].image.is_valid()) {
		zoom_dialog->set_title(String(tiles[p_index].cell["id"]));
		zoom_picture->set_texture(ImageTexture::create_from_image(tiles[p_index].image));
		zoom_picture->set_custom_minimum_size(Size2(tiles[p_index].image->get_size()));
		zoom_dialog->popup_centered();
	}
}

void HtmlUIGalleryDock::install() {
	if (singleton || !EditorDockManager::get_singleton()) {
		return;
	}
	EditorDockManager::get_singleton()->add_dock(memnew(HtmlUIGalleryDock));
}

#endif // TOOLS_ENABLED
