/**************************************************************************/
/*  html_ui_matrix.cpp                                                    */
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

#include "html_ui_matrix.h"

#include "../view/html_element.h"
#include "../view/html_input_glyphs.h"
#include "../view/html_view.h"
#include "html_ui_commands.h"
#include "html_ui_designer.h"
#include "html_ui_editor_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/string/translation.h"
#include "core/string/translation_domain.h"
#include "core/string/translation_server.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/scene_string_names.h"
#include "servers/text/text_server.h"

namespace {

struct MatrixSize {
	const char *name;
	int w = 0;
	int h = 0;
	int cutout = 0;
};
const MatrixSize MATRIX_SIZES[] = {
	{ "TV 1920 x 1080 (safe zone)", 1920, 1080, HtmlUIMatrixCase::CUTOUT_TV },
	{ "Desktop 1920 x 1080", 1920, 1080 },
	{ "Desktop 1280 x 720", 1280, 720 },
	{ "Ultrawide 3440 x 1440", 3440, 1440 },
	{ "Handheld 1280 x 800", 1280, 800 },
	{ "Tablet 768 x 1024", 768, 1024 },
	{ "Phone 390 x 844 (notch)", 390, 844, HtmlUIMatrixCase::CUTOUT_NOTCH_PORTRAIT },
	{ "Phone 844 x 390 (notch)", 844, 390, HtmlUIMatrixCase::CUTOUT_NOTCH_LANDSCAPE },
};
const int MATRIX_SIZE_COUNT = 8;

const char *PRESET_NAMES[] = { "Screens", "Themes", "Languages", "Accessibility", "States of the selection", "Input prompts", nullptr };

// The cell sizes on screen: the box a page is shrunk to fit into (0: the page's own size).
const Size2i CELL_BOXES[] = { Size2i(300, 240), Size2i(440, 360), Size2i(700, 560), Size2i(0, 0) };
const char *CELL_BOX_NAMES[] = { "Small cells", "Medium cells", "Large cells", "Actual size" };
const int CELL_BOX_COUNT = 4;

const char *STATE_NAMES[] = { "Normal", "Hover", "Focus", "Pressed", "Disabled" };
const int STATE_COUNT = 5;

// Every entry of a cell's menu is category * 100 + value.
enum MenuCategory {
	MENU_SIZE = 1,
	MENU_THEME,
	MENU_CONTRAST,
	MENU_LANGUAGE,
	MENU_TEXT,
	MENU_MOTION,
	MENU_STATE,
	MENU_INPUT,
	MENU_CUTOUT,
	MENU_VARIANT,
	MENU_ACTION,
};
enum MenuAction {
	ACTION_SINGLE,
	ACTION_DUPLICATE,
	ACTION_REMOVE,
};

struct MatrixInput {
	const char *name;
	int device = -1;
	int family = 0;
};
const MatrixInput INPUTS[] = {
	{ "This computer's", -1, 0 },
	{ "Keyboard and mouse", HtmlInputDevice::DEVICE_KEYBOARD, 0 },
	{ "Xbox pad", HtmlInputDevice::DEVICE_GAMEPAD, HtmlInputDevice::FAMILY_XBOX },
	{ "PlayStation pad", HtmlInputDevice::DEVICE_GAMEPAD, HtmlInputDevice::FAMILY_PLAYSTATION },
	{ "Switch pad", HtmlInputDevice::DEVICE_GAMEPAD, HtmlInputDevice::FAMILY_SWITCH },
	{ "Touch", HtmlInputDevice::DEVICE_TOUCH, 0 },
};
const int INPUT_COUNT = 6;

const float TEXT_SCALES[] = { 1.0f, 1.5f, 2.0f };

const char *CUTOUT_NAMES[] = { "None", "TV safe zone (5%)", "Notch, upright", "Notch, on its side" };

// The insets a cut-out leaves (env(safe-area-inset-*)): top, right, bottom, left, in CSS px.
void _insets(int p_cutout, int p_width, int p_height, int r_insets[4]) {
	for (int i = 0; i < 4; i++) {
		r_insets[i] = 0;
	}
	switch (p_cutout) {
		case HtmlUIMatrixCase::CUTOUT_TV:
			r_insets[0] = r_insets[2] = p_height / 20;
			r_insets[1] = r_insets[3] = p_width / 20;
			break;
		case HtmlUIMatrixCase::CUTOUT_NOTCH_PORTRAIT:
			r_insets[0] = 47;
			r_insets[2] = 34;
			break;
		case HtmlUIMatrixCase::CUTOUT_NOTCH_LANDSCAPE:
			r_insets[1] = r_insets[3] = 47;
			r_insets[2] = 21;
			break;
		default:
			break;
	}
}

HtmlUIMatrixCase _sized(int p_size) {
	HtmlUIMatrixCase c;
	c.width = MATRIX_SIZES[p_size].w;
	c.height = MATRIX_SIZES[p_size].h;
	c.cutout = MATRIX_SIZES[p_size].cutout;
	return c;
}

} // namespace

// ---- A case ----

Dictionary HtmlUIMatrixCase::to_dictionary() const {
	Dictionary d;
	d["title"] = title;
	d["width"] = width;
	d["height"] = height;
	d["color_scheme"] = color_scheme;
	d["high_contrast"] = high_contrast;
	d["reduced_motion"] = reduced_motion;
	d["text_scale"] = text_scale;
	d["variant"] = variant;
	d["locale"] = locale;
	d["pseudo"] = pseudo;
	d["state"] = state;
	d["input"] = input;
	d["family"] = family;
	d["cutout"] = cutout;
	return d;
}

// Saved by hand or by an older build: what is missing or out of range is the default.
HtmlUIMatrixCase HtmlUIMatrixCase::from_dictionary(const Dictionary &p_data) {
	HtmlUIMatrixCase c;
	c.title = p_data.get("title", String());
	c.width = CLAMP((int)p_data.get("width", c.width), 64, 8192);
	c.height = CLAMP((int)p_data.get("height", c.height), 64, 8192);
	c.color_scheme = CLAMP((int)p_data.get("color_scheme", 0), 0, 2);
	c.high_contrast = p_data.get("high_contrast", false);
	c.reduced_motion = p_data.get("reduced_motion", false);
	c.text_scale = CLAMP((float)p_data.get("text_scale", 1.0f), 0.25f, 4.0f);
	c.variant = p_data.get("variant", String());
	c.locale = p_data.get("locale", String());
	c.pseudo = CLAMP((int)p_data.get("pseudo", 0), 0, (int)PSEUDO_BIDI);
	c.state = CLAMP((int)p_data.get("state", 0), 0, (int)STATE_DISABLED);
	c.input = CLAMP((int)p_data.get("input", -1), -1, (int)HtmlInputDevice::DEVICE_TOUCH);
	c.family = CLAMP((int)p_data.get("family", 0), 0, (int)HtmlInputDevice::FAMILY_SWITCH);
	c.cutout = CLAMP((int)p_data.get("cutout", 0), 0, (int)CUTOUT_NOTCH_LANDSCAPE);
	return c;
}

String HtmlUIMatrixCase::describe() const {
	Vector<String> parts;
	if (color_scheme != 0) {
		parts.push_back(color_scheme == HtmlView::COLOR_SCHEME_DARK ? TTR("dark") : TTR("light"));
	}
	if (!variant.is_empty()) {
		parts.push_back(variant);
	}
	if (high_contrast) {
		parts.push_back(TTR("high contrast"));
	}
	if (pseudo == PSEUDO_LONG) {
		parts.push_back(TTR("long pseudo-locale"));
	} else if (pseudo == PSEUDO_BIDI) {
		parts.push_back(TTR("right to left (pseudo)"));
	}
	if (!locale.is_empty()) {
		parts.push_back(locale);
	}
	if (text_scale != 1.0f) {
		parts.push_back(vformat(TTR("%d%% text"), (int)Math::round(text_scale * 100)));
	}
	if (reduced_motion) {
		parts.push_back(TTR("reduced motion"));
	}
	if (cutout == CUTOUT_TV) {
		parts.push_back(TTR("TV safe zone"));
	} else if (cutout != CUTOUT_NONE) {
		parts.push_back(TTR("notch"));
	}
	if (state != STATE_NORMAL) {
		parts.push_back(vformat(TTR("selection %s"), String(STATE_NAMES[state]).to_lower()));
	}
	if (input >= 0) {
		for (int i = 0; i < INPUT_COUNT; i++) {
			if (INPUTS[i].device == input && INPUTS[i].family == family) {
				parts.push_back(INPUTS[i].name);
			}
		}
	}
	return String(", ").join(parts);
}

// ---- The overlay of a cell ----

void HtmlUIMatrixOverlay::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	// Widths are in the page's pixels, which the cell shows shrunk: a line keeps its width on screen.
	const float px = MAX(1.0f, EDSCALE / MAX(0.05f, zoom));
	for (const Rect2 &r : overflows) {
		draw_rect(r, Color(1, 0.2, 0.2, 0.95), false, 2 * px);
	}
	for (const Rect2 &r : selected) {
		draw_rect(r, Color(0.3, 0.65, 1, 0.2));
		draw_rect(r, Color(0.3, 0.65, 1, 1), false, 2 * px);
	}
	int insets[4];
	_insets(cutout, size.x, size.y, insets);
	const Color zone(1, 0.75, 0.2, 0.8);
	if (cutout == HtmlUIMatrixCase::CUTOUT_TV) {
		draw_rect(Rect2(insets[3], insets[0], size.x - insets[1] - insets[3], size.y - insets[0] - insets[2]), zone, false, px);
	} else if (cutout == HtmlUIMatrixCase::CUTOUT_NOTCH_PORTRAIT) {
		draw_rect(Rect2((size.x - 126) * 0.5f, 0, 126, 34), Color(0, 0, 0));
		draw_line(Vector2(0, insets[0]), Vector2(size.x, insets[0]), zone, px);
		draw_line(Vector2(0, size.y - insets[2]), Vector2(size.x, size.y - insets[2]), zone, px);
		draw_rect(Rect2((size.x - 134) * 0.5f, size.y - 13, 134, 5), Color(1, 1, 1, 0.8));
	} else if (cutout == HtmlUIMatrixCase::CUTOUT_NOTCH_LANDSCAPE) {
		draw_rect(Rect2(0, (size.y - 126) * 0.5f, 34, 126), Color(0, 0, 0));
		draw_line(Vector2(insets[3], 0), Vector2(insets[3], size.y), zone, px);
		draw_line(Vector2(size.x - insets[1], 0), Vector2(size.x - insets[1], size.y), zone, px);
		draw_line(Vector2(0, size.y - insets[2]), Vector2(size.x, size.y - insets[2]), zone, px);
	}
}

void HtmlUIMatrixOverlay::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || !button->is_pressed() || !matrix || !view) {
		return;
	}
	const MouseButton index = button->get_button_index();
	if (index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_DOWN || index == MouseButton::WHEEL_LEFT || index == MouseButton::WHEEL_RIGHT) {
		// The page scrolls if it can; if not, the event goes on to the grid.
		const Vector2 before = view->get_scroll_offset();
		view->gui_input(p_event);
		view->update_now();
		if (view->get_scroll_offset() != before) {
			accept_event();
			matrix->selection_changed();
		}
		return;
	}
	if (index != MouseButton::LEFT && index != MouseButton::RIGHT) {
		return;
	}
	accept_event();
	if (index == MouseButton::LEFT && button->is_double_click()) {
		matrix->open_cell(this);
		return;
	}
	matrix->pick(this, button->get_position(), index == MouseButton::RIGHT, get_screen_transform().xform(button->get_position()));
}

HtmlUIMatrixOverlay::HtmlUIMatrixOverlay() {
	set_mouse_filter(MOUSE_FILTER_STOP);
}

// ---- The matrix ----

Vector<String> HtmlUIMatrix::get_preset_names() {
	Vector<String> names;
	for (int i = 0; PRESET_NAMES[i]; i++) {
		names.push_back(PRESET_NAMES[i]);
	}
	return names;
}

Vector<HtmlUIMatrixCase> HtmlUIMatrix::_preset(const String &p_name) {
	Vector<HtmlUIMatrixCase> list;
	HtmlUIMatrixCase base;
	base.width = (int)editor->width_spin->get_value();
	base.height = (int)editor->height_spin->get_value();
	if (p_name == "Screens") {
		for (int i : { 0, 2, 3, 4, 6, 7 }) {
			list.push_back(_sized(i));
		}
	} else if (p_name == "Themes") {
		HtmlUIMatrixCase c = base;
		c.color_scheme = HtmlView::COLOR_SCHEME_LIGHT;
		list.push_back(c);
		c.color_scheme = HtmlView::COLOR_SCHEME_DARK;
		list.push_back(c);
		c = base;
		c.high_contrast = true;
		list.push_back(c);
		// The variants the page's own style sheets have rules for.
		if (editor->view) {
			for (const String &variant : Object::cast_to<HtmlView>(editor->view)->get_theme_variants()) {
				if (variant != "light" && variant != "dark" && variant != "high_contrast" && list.size() < MAX_CELLS) {
					c = base;
					c.variant = variant;
					list.push_back(c);
				}
			}
		}
	} else if (p_name == "Languages") {
		list.push_back(base);
		HtmlUIMatrixCase c = base;
		c.pseudo = HtmlUIMatrixCase::PSEUDO_LONG;
		list.push_back(c);
		c.pseudo = HtmlUIMatrixCase::PSEUDO_BIDI;
		list.push_back(c);
		_load_project_locales();
		for (const String &locale : project_locales) {
			if (list.size() < MAX_CELLS) {
				c = base;
				c.locale = locale;
				list.push_back(c);
			}
		}
	} else if (p_name == "Accessibility") {
		list.push_back(base);
		HtmlUIMatrixCase c = base;
		c.text_scale = 2.0f;
		list.push_back(c);
		c = base;
		c.high_contrast = true;
		list.push_back(c);
		c = base;
		c.reduced_motion = true;
		list.push_back(c);
	} else if (p_name == "States of the selection") {
		for (int i = 0; i < STATE_COUNT; i++) {
			HtmlUIMatrixCase c = base;
			c.state = i;
			c.title = STATE_NAMES[i];
			list.push_back(c);
		}
	} else if (p_name == "Input prompts") {
		for (int i = 1; i < INPUT_COUNT; i++) {
			HtmlUIMatrixCase c = base;
			c.input = INPUTS[i].device;
			c.family = INPUTS[i].family;
			c.title = INPUTS[i].name;
			list.push_back(c);
		}
	}
	return list;
}

void HtmlUIMatrix::_load_project_locales() {
	project_locales.clear();
	const PackedStringArray files = GLOBAL_GET("internationalization/locale/translations");
	for (const String &file : files) {
		const Ref<Translation> translation = ResourceLoader::load(file, "Translation");
		if (translation.is_valid() && !translation->get_locale().is_empty() && !project_locales.has(translation->get_locale())) {
			project_locales.push_back(translation->get_locale());
		}
	}
}

int HtmlUIMatrix::_index_of(const Cell *p_cell) const {
	for (uint32_t i = 0; i < cells.size(); i++) {
		if (cells[i] == p_cell) {
			return i;
		}
	}
	return -1;
}

HtmlUIMatrix::Cell *HtmlUIMatrix::_make_cell(const HtmlUIMatrixCase &p_setup) {
	Cell *cell = memnew(Cell);
	cell->setup = p_setup;
	cell->box = memnew(VBoxContainer);
	grid->add_child(cell->box);

	HBoxContainer *head = memnew(HBoxContainer);
	cell->box->add_child(head);
	cell->title = memnew(Label);
	cell->title->set_h_size_flags(SIZE_EXPAND_FILL);
	cell->title->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	cell->title->set_mouse_filter(MOUSE_FILTER_PASS);
	cell->title->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	head->add_child(cell->title);
	cell->overflow_label = memnew(Label);
	cell->overflow_label->add_theme_color_override(SceneStringName(font_color), Color(1, 0.45, 0.4));
	cell->overflow_label->set_mouse_filter(MOUSE_FILTER_STOP);
	cell->overflow_label->hide();
	head->add_child(cell->overflow_label);
	cell->menu = memnew(MenuButton);
	cell->menu->set_text(U"⋮");
	cell->menu->set_flat(true);
	cell->menu->set_tooltip_text(TTR("What this cell shows: size, theme, language, text size, state, input prompts; or remove it."));
	cell->menu->set_accessibility_name(TTRC("Cell options"));
	head->add_child(cell->menu);

	cell->holder = memnew(Control);
	cell->holder->set_clip_contents(true);
	cell->box->add_child(cell->holder);
	cell->stage = memnew(Control);
	cell->stage->set_clip_contents(true);
	cell->stage->set_mouse_filter(MOUSE_FILTER_IGNORE);
	cell->holder->add_child(cell->stage);

	cell->view = memnew(HtmlView);
	cell->view->set_anchors_and_offsets_preset(PRESET_TOP_LEFT);
	cell->view->set_auto_translate_mode(AUTO_TRANSLATE_MODE_ALWAYS);
	// Its own translation domain, so that a cell can have a language of its own.
	cell->domain = vformat("godot.html_ui.matrix.%d.%d", (int64_t)get_instance_id(), next_domain++);
	cell->view->set_translation_domain(cell->domain);
	cell->view->set_script_handlers_enabled(false);
	cell->view->set_bind_preview(true);
	cell->stage->add_child(cell->view);
	cell->overlay = memnew(HtmlUIMatrixOverlay);
	cell->overlay->matrix = this;
	cell->overlay->view = cell->view;
	cell->overlay->set_anchors_and_offsets_preset(PRESET_TOP_LEFT);
	cell->stage->add_child(cell->overlay);

	cells.push_back(cell);
	cell->menu->connect("about_to_popup", callable_mp(this, &HtmlUIMatrix::_fill_cell_menu).bind(cell->menu->get_popup(), (int)cells.size() - 1));
	_apply_setup(cell);
	return cell;
}

void HtmlUIMatrix::_free_cell(Cell *p_cell) {
	grid->remove_child(p_cell->box);
	p_cell->box->queue_free();
	if (TranslationServer::get_singleton()) {
		TranslationServer::get_singleton()->remove_domain(p_cell->domain);
	}
	memdelete(p_cell);
}

void HtmlUIMatrix::_clear_cells() {
	for (Cell *cell : cells) {
		_free_cell(cell);
	}
	cells.clear();
}

// A cell's menu names it by its place, which moves when one before it goes: the whole grid is made again.
void HtmlUIMatrix::remove_case(int p_cell) {
	ERR_FAIL_INDEX(p_cell, (int)cells.size());
	Vector<HtmlUIMatrixCase> keep;
	for (int i = 0; i < (int)cells.size(); i++) {
		if (i != p_cell) {
			keep.push_back(cells[i]->setup);
		}
	}
	_clear_cells();
	for (const HtmlUIMatrixCase &c : keep) {
		_make_cell(c);
	}
	hint->set_visible(cells.is_empty());
	_save();
}

bool HtmlUIMatrix::add_case(const HtmlUIMatrixCase &p_case) {
	if ((int)cells.size() >= MAX_CELLS) {
		editor->show_message(vformat(TTR("The matrix holds %d cells: remove one first."), MAX_CELLS), true);
		return false;
	}
	_make_cell(p_case);
	hint->hide();
	_save();
	return true;
}

void HtmlUIMatrix::set_case(int p_cell, const HtmlUIMatrixCase &p_case) {
	ERR_FAIL_INDEX(p_cell, (int)cells.size());
	cells[p_cell]->setup = p_case;
	_apply_setup(cells[p_cell]);
	cells[p_cell]->stale = true;
	_save();
}

bool HtmlUIMatrix::apply_preset(const String &p_name) {
	const Vector<HtmlUIMatrixCase> list = _preset(p_name);
	if (list.is_empty()) {
		return false;
	}
	_clear_cells();
	for (const HtmlUIMatrixCase &c : list) {
		_make_cell(c);
	}
	hint->hide();
	_save();
	return true;
}

void HtmlUIMatrix::_apply_locale(Cell *p_cell) {
	const HtmlUIMatrixCase &c = p_cell->setup;
	const Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_or_add_domain(p_cell->domain);
	domain->clear();
	const PackedStringArray files = GLOBAL_GET("internationalization/locale/translations");
	for (const String &file : files) {
		const Ref<Translation> translation = ResourceLoader::load(file, "Translation");
		if (translation.is_valid()) {
			domain->add_translation(translation);
		}
	}
	// The project's language when the cell names none: not the editor's.
	String locale = c.locale;
	if (locale.is_empty()) {
		locale = GLOBAL_GET("internationalization/locale/test");
	}
	if (locale.is_empty()) {
		locale = GLOBAL_GET("internationalization/locale/fallback");
	}
	domain->set_locale_override(locale);
	domain->set_pseudolocalization_enabled(c.pseudo != HtmlUIMatrixCase::PSEUDO_NONE);
	domain->set_pseudolocalization_expansion_ratio(c.pseudo == HtmlUIMatrixCase::PSEUDO_LONG ? 0.4f : 0.0f);
	domain->set_pseudolocalization_accents_enabled(c.pseudo == HtmlUIMatrixCase::PSEUDO_LONG);
	domain->set_pseudolocalization_fake_bidi_enabled(c.pseudo == HtmlUIMatrixCase::PSEUDO_BIDI);
	const bool rtl = c.pseudo == HtmlUIMatrixCase::PSEUDO_BIDI || (!locale.is_empty() && TS->is_locale_right_to_left(locale));
	p_cell->view->set_layout_direction(rtl ? LAYOUT_DIRECTION_RTL : LAYOUT_DIRECTION_LTR);
	p_cell->view->notification(Node::NOTIFICATION_TRANSLATION_CHANGED);
}

void HtmlUIMatrix::_apply_setup(Cell *p_cell) {
	const HtmlUIMatrixCase &c = p_cell->setup;
	HtmlView *view = p_cell->view;
	view->set_color_scheme(HtmlView::ColorScheme(c.color_scheme));
	view->set_contrast(c.high_contrast ? HtmlView::CONTRAST_MORE : HtmlView::CONTRAST_AUTO);
	view->set_reduced_motion(c.reduced_motion ? HtmlView::MOTION_REDUCE : HtmlView::MOTION_AUTO);
	view->set_text_scale(c.text_scale);
	view->set_theme_variant(c.variant);
	view->set_preview_input_device(c.input, c.family);
	int insets[4];
	_insets(c.cutout, c.width, c.height, insets);
	static const char *sides[4] = { "top", "right", "bottom", "left" };
	for (int i = 0; i < 4; i++) {
		view->set_env_variable(String("safe-area-inset-") + sides[i], c.cutout == HtmlUIMatrixCase::CUTOUT_NONE ? String() : vformat("%dpx", insets[i]));
	}
	_apply_locale(p_cell);
	const String size = vformat("%d x %d", c.width, c.height);
	const String what = c.describe();
	const String title = !c.title.is_empty() ? vformat("%s (%s)", c.title, size) : (what.is_empty() ? size : vformat("%s, %s", size, what));
	p_cell->title->set_text(title);
	p_cell->title->set_tooltip_text(vformat("%s\n%s", title, what));
	p_cell->overlay->cutout = c.cutout;
	_layout_cell(p_cell);
}

void HtmlUIMatrix::_layout_cell(Cell *p_cell) {
	const Size2 size(p_cell->setup.width, p_cell->setup.height);
	const Size2 box = Size2(CELL_BOXES[CLAMP(size_option->get_selected(), 0, CELL_BOX_COUNT - 1)]) * EDSCALE;
	p_cell->zoom = box.x > 0 ? MIN(1.0f, MIN(box.x / size.x, box.y / size.y)) : 1.0f;
	p_cell->stage->set_size(size);
	p_cell->stage->set_scale(Vector2(p_cell->zoom, p_cell->zoom));
	p_cell->view->set_size(size);
	p_cell->overlay->set_size(size);
	p_cell->overlay->zoom = p_cell->zoom;
	p_cell->holder->set_custom_minimum_size((size * p_cell->zoom).ceil());
	p_cell->box->set_custom_minimum_size(Size2(220 * EDSCALE, 0));
	p_cell->holder->set_h_size_flags(SIZE_SHRINK_CENTER);
	p_cell->overlay->queue_redraw();
}

void HtmlUIMatrix::_apply_selection(Cell *p_cell) {
	HtmlView *view = p_cell->view;
	p_cell->overlay->selected.clear();
	Ref<HtmlElement> primary;
	for (int node : editor->selection) {
		const Ref<HtmlElement> element = view->query_selector(vformat("[data-hu-n=\"%d\"]", node));
		if (element.is_null()) {
			continue;
		}
		if (node == editor->selected_node) {
			primary = element;
		}
	}
	// The state of the case, or what the Styles pane holds the selection in.
	bool hover = p_cell->setup.state == HtmlUIMatrixCase::STATE_HOVER;
	bool active = p_cell->setup.state == HtmlUIMatrixCase::STATE_ACTIVE;
	bool focus = p_cell->setup.state == HtmlUIMatrixCase::STATE_FOCUS;
	if (p_cell->setup.state == HtmlUIMatrixCase::STATE_NORMAL && editor->view) {
		const Dictionary forced = Object::cast_to<HtmlView>(editor->view)->get_forced_state();
		hover = forced.get("hover", false);
		active = forced.get("active", false);
		focus = forced.get("focus", false);
	}
	view->set_forced_state(primary, hover, active, focus);
	if (p_cell->setup.state == HtmlUIMatrixCase::STATE_DISABLED && primary.is_valid()) {
		primary->set_attribute("disabled", "");
	}
	view->update_now();
	for (int node : editor->selection) {
		const Ref<HtmlElement> element = view->query_selector(vformat("[data-hu-n=\"%d\"]", node));
		if (element.is_valid()) {
			p_cell->overlay->selected.push_back(element->get_bounding_rect());
		}
	}
	p_cell->overlay->queue_redraw();
}

void HtmlUIMatrix::_refresh_overflow(Cell *p_cell) {
	p_cell->overlay->overflows.clear();
	int count = 0;
	String names;
	if (overflow_check->is_pressed()) {
		const Array found = p_cell->view->find_text_overflows();
		for (const Variant &entry : found) {
			const Ref<HtmlElement> element = Dictionary(entry)["element"];
			if (element.is_null()) {
				continue;
			}
			count++;
			p_cell->overlay->overflows.push_back(element->get_bounding_rect());
			const int node = editor->_node_for_element(element);
			names += "\n" + (node >= 0 ? editor->_node_label(node) : String("?"));
		}
	}
	p_cell->overflow_label->set_visible(count > 0);
	p_cell->overflow_label->set_text(vformat(TTRN("%d overflow", "%d overflows", count), count));
	p_cell->overflow_label->set_tooltip_text(TTR("Text that does not fit its box:") + names);
	p_cell->overlay->queue_redraw();
}

void HtmlUIMatrix::_reload_cell(Cell *p_cell) {
	p_cell->stale = false;
	p_cell->loads++;
	HtmlView *view = p_cell->view;
	if (editor->path.is_empty() || !editor->view) {
		view->load_html_string(String(), String());
	} else {
		view->set("stylesheets", editor->view->get("stylesheets"));
		view->load_html_string(editor->marked_source, editor->path);
		view->update_now();
		view->set_scroll_offset(Object::cast_to<HtmlView>(editor->view)->get_scroll_offset());
	}
	_apply_selection(p_cell);
	_refresh_overflow(p_cell);
}

void HtmlUIMatrix::mark_stale() {
	for (Cell *cell : cells) {
		cell->stale = true;
	}
}

void HtmlUIMatrix::selection_changed() {
	const bool moved = revealed_node != editor->selected_node;
	revealed_node = editor->selected_node;
	for (Cell *cell : cells) {
		if (cell->stale) {
			continue; // the reload applies the selection
		}
		if (cell->setup.state == HtmlUIMatrixCase::STATE_DISABLED && moved) {
			cell->stale = true; // the element that was disabled is not the selected one any more
			continue;
		}
		if (cell->paused) {
			cell->stale = true;
			continue;
		}
		_apply_selection(cell);
		if (moved && !cell->overlay->selected.is_empty() && !Rect2(Point2(), cell->view->get_size()).intersects(cell->overlay->selected[0])) {
			const Ref<HtmlElement> element = cell->view->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selected_node));
			if (element.is_valid()) {
				element->scroll_into_view();
				_apply_selection(cell);
			}
		}
		_refresh_overflow(cell);
	}
}

// The cells outside the grid's viewport do not run: no frames of the page's animations, no reload.
void HtmlUIMatrix::_update_visibility() {
	const Rect2 shown_area = scroll->get_global_rect();
	for (Cell *cell : cells) {
		const bool seen = shown_area.intersects(cell->box->get_global_rect());
		if (cell->paused == !seen) {
			continue;
		}
		cell->paused = !seen;
		cell->view->set_visible(seen);
		cell->view->set_process_mode(seen ? PROCESS_MODE_INHERIT : PROCESS_MODE_DISABLED);
	}
}

void HtmlUIMatrix::reload_all() {
	_update_visibility();
	for (Cell *cell : cells) {
		if (cell->stale && !cell->paused) {
			_reload_cell(cell);
		}
	}
}

void HtmlUIMatrix::_notification(int p_what) {
	if (p_what != NOTIFICATION_INTERNAL_PROCESS || !is_visible_in_tree()) {
		return;
	}
	// Design and Pick work on the single preview: switching one on goes back to it.
	if (editor->designer->is_active() || editor->pick_button->is_pressed()) {
		editor->set_matrix_active(false);
		return;
	}
	_update_visibility();
	// One cell a frame: typing in the Source stays smooth with every cell on screen.
	for (Cell *cell : cells) {
		if (cell->stale && !cell->paused) {
			_reload_cell(cell);
			break;
		}
	}
}

void HtmlUIMatrix::set_active(bool p_active) {
	if (p_active) {
		if (!restored) {
			restored = true;
			_restore();
		}
		mark_stale();
	}
	set_process_internal(p_active);
}

void HtmlUIMatrix::pick(HtmlUIMatrixOverlay *p_from, const Vector2 &p_point, bool p_menu, const Point2 &p_screen_position) {
	const Ref<HtmlElement> element = p_from->view->get_element_at_point(p_point);
	const int node = element.is_valid() ? editor->_node_for_element(element) : -1;
	// A right click on the selection keeps it (a multi-selection too), as on the single preview.
	if (node >= 0 && !(p_menu && editor->selection.has(node))) {
		editor->_select_node(node);
	}
	if (p_menu && node >= 0) {
		editor->open_context_menu(HtmlUI::EditorCommand::PAGE_MENU, p_screen_position);
	}
}

void HtmlUIMatrix::open_cell(HtmlUIMatrixOverlay *p_from) {
	for (Cell *cell : cells) {
		if (cell->overlay == p_from) {
			const int width = cell->setup.width;
			const int height = cell->setup.height;
			editor->set_matrix_active(false);
			editor->width_spin->set_value(width);
			editor->height_spin->set_value(height);
			return;
		}
	}
}

// ---- Menus ----

static PopupMenu *_submenu(PopupMenu *p_parent, const String &p_label, const Callable &p_pressed) {
	PopupMenu *menu = memnew(PopupMenu);
	menu->connect(SceneStringName(id_pressed), p_pressed);
	p_parent->add_submenu_node_item(p_label, menu);
	return menu;
}

static void _radio(PopupMenu *p_menu, const String &p_label, int p_category, int p_value, bool p_checked) {
	p_menu->add_radio_check_item(p_label, p_category * 100 + p_value);
	p_menu->set_item_checked(-1, p_checked);
}

void HtmlUIMatrix::_fill_cell_menu(PopupMenu *p_menu, int p_cell) {
	ERR_FAIL_INDEX(p_cell, (int)cells.size());
	const HtmlUIMatrixCase &c = cells[p_cell]->setup;
	const Callable pressed = callable_mp(this, &HtmlUIMatrix::_cell_menu_pressed).bind(p_cell);
	p_menu->clear(true);
	if (!p_menu->is_connected(SceneStringName(id_pressed), pressed)) {
		p_menu->connect(SceneStringName(id_pressed), pressed);
	}
	PopupMenu *size = _submenu(p_menu, TTR("Size"), pressed);
	for (int i = 0; i < MATRIX_SIZE_COUNT; i++) {
		_radio(size, MATRIX_SIZES[i].name, MENU_SIZE, i, c.width == MATRIX_SIZES[i].w && c.height == MATRIX_SIZES[i].h && c.cutout == MATRIX_SIZES[i].cutout);
	}
	PopupMenu *theme = _submenu(p_menu, TTR("Theme"), pressed);
	_radio(theme, TTR("Follow the system"), MENU_THEME, HtmlView::COLOR_SCHEME_AUTO, c.color_scheme == HtmlView::COLOR_SCHEME_AUTO);
	_radio(theme, TTR("Light"), MENU_THEME, HtmlView::COLOR_SCHEME_LIGHT, c.color_scheme == HtmlView::COLOR_SCHEME_LIGHT);
	_radio(theme, TTR("Dark"), MENU_THEME, HtmlView::COLOR_SCHEME_DARK, c.color_scheme == HtmlView::COLOR_SCHEME_DARK);
	theme->add_separator();
	theme->add_check_item(TTR("High contrast"), MENU_CONTRAST * 100);
	theme->set_item_checked(-1, c.high_contrast);
	const PackedStringArray variants = cells[p_cell]->view->get_theme_variants();
	if (!variants.is_empty()) {
		theme->add_separator(TTR("Variants of this page"));
		_radio(theme, TTR("No variant"), MENU_VARIANT, 0, c.variant.is_empty());
		for (int i = 0; i < variants.size() && i < 90; i++) {
			_radio(theme, variants[i], MENU_VARIANT, i + 1, c.variant == variants[i]);
		}
	}
	_load_project_locales();
	PopupMenu *language = _submenu(p_menu, TTR("Language"), pressed);
	const bool plain = c.pseudo == HtmlUIMatrixCase::PSEUDO_NONE;
	_radio(language, TTR("The project's"), MENU_LANGUAGE, 0, plain && c.locale.is_empty());
	_radio(language, TTR("Long pseudo-locale"), MENU_LANGUAGE, 1, c.pseudo == HtmlUIMatrixCase::PSEUDO_LONG);
	_radio(language, TTR("Right to left (pseudo)"), MENU_LANGUAGE, 2, c.pseudo == HtmlUIMatrixCase::PSEUDO_BIDI);
	for (int i = 0; i < project_locales.size() && i < 90; i++) {
		_radio(language, project_locales[i], MENU_LANGUAGE, 3 + i, plain && c.locale == project_locales[i]);
	}
	PopupMenu *text = _submenu(p_menu, TTR("Text size"), pressed);
	for (int i = 0; i < 3; i++) {
		_radio(text, vformat("%d%%", (int)(TEXT_SCALES[i] * 100)), MENU_TEXT, i, c.text_scale == TEXT_SCALES[i]);
	}
	PopupMenu *state = _submenu(p_menu, TTR("State of the selection"), pressed);
	for (int i = 0; i < STATE_COUNT; i++) {
		_radio(state, STATE_NAMES[i], MENU_STATE, i, c.state == i);
	}
	PopupMenu *input = _submenu(p_menu, TTR("Input prompts"), pressed);
	for (int i = 0; i < INPUT_COUNT; i++) {
		_radio(input, INPUTS[i].name, MENU_INPUT, i, c.input == INPUTS[i].device && c.family == INPUTS[i].family);
	}
	PopupMenu *cutout = _submenu(p_menu, TTR("Safe area"), pressed);
	for (int i = 0; i <= HtmlUIMatrixCase::CUTOUT_NOTCH_LANDSCAPE; i++) {
		_radio(cutout, CUTOUT_NAMES[i], MENU_CUTOUT, i, c.cutout == i);
	}
	p_menu->add_check_item(TTR("Reduced motion"), MENU_MOTION * 100);
	p_menu->set_item_checked(-1, c.reduced_motion);
	p_menu->add_separator();
	p_menu->add_item(TTR("Show in the Single Preview"), MENU_ACTION * 100 + ACTION_SINGLE);
	p_menu->add_item(TTR("Duplicate Cell"), MENU_ACTION * 100 + ACTION_DUPLICATE);
	p_menu->add_item(TTR("Remove Cell"), MENU_ACTION * 100 + ACTION_REMOVE);
}

void HtmlUIMatrix::_cell_menu_pressed(int p_id, int p_cell) {
	ERR_FAIL_INDEX(p_cell, (int)cells.size());
	HtmlUIMatrixCase c = cells[p_cell]->setup;
	const int category = p_id / 100;
	const int value = p_id % 100;
	c.title = String();
	switch (category) {
		case MENU_SIZE: {
			ERR_FAIL_INDEX(value, MATRIX_SIZE_COUNT);
			c.width = MATRIX_SIZES[value].w;
			c.height = MATRIX_SIZES[value].h;
			c.cutout = MATRIX_SIZES[value].cutout;
		} break;
		case MENU_THEME: {
			c.color_scheme = value;
		} break;
		case MENU_CONTRAST: {
			c.high_contrast = !c.high_contrast;
		} break;
		case MENU_VARIANT: {
			const PackedStringArray variants = cells[p_cell]->view->get_theme_variants();
			c.variant = value == 0 || value > variants.size() ? String() : variants[value - 1];
		} break;
		case MENU_LANGUAGE: {
			c.pseudo = value == 1 ? HtmlUIMatrixCase::PSEUDO_LONG : (value == 2 ? HtmlUIMatrixCase::PSEUDO_BIDI : HtmlUIMatrixCase::PSEUDO_NONE);
			c.locale = value >= 3 && value - 3 < project_locales.size() ? project_locales[value - 3] : String();
		} break;
		case MENU_TEXT: {
			ERR_FAIL_INDEX(value, 3);
			c.text_scale = TEXT_SCALES[value];
		} break;
		case MENU_MOTION: {
			c.reduced_motion = !c.reduced_motion;
		} break;
		case MENU_STATE: {
			c.state = value;
		} break;
		case MENU_INPUT: {
			ERR_FAIL_INDEX(value, INPUT_COUNT);
			c.input = INPUTS[value].device;
			c.family = INPUTS[value].family;
		} break;
		case MENU_CUTOUT: {
			c.cutout = value;
		} break;
		case MENU_ACTION: {
			// The menu that sent this goes with the cell, so the work waits for the next idle frame.
			if (value == ACTION_SINGLE) {
				callable_mp(this, &HtmlUIMatrix::open_cell).call_deferred(cells[p_cell]->overlay);
			} else if (value == ACTION_DUPLICATE) {
				add_case(cells[p_cell]->setup);
			} else if (value == ACTION_REMOVE) {
				callable_mp(this, &HtmlUIMatrix::remove_case).call_deferred(p_cell);
			}
			return;
		}
		default:
			return;
	}
	set_case(p_cell, c);
}

void HtmlUIMatrix::_fill_add_menu() {
	PopupMenu *menu = add_button->get_popup();
	menu->clear();
	menu->add_item(TTR("The single preview's size"), 0);
	menu->add_separator();
	for (int i = 0; i < MATRIX_SIZE_COUNT; i++) {
		menu->add_item(MATRIX_SIZES[i].name, i + 1);
	}
}

void HtmlUIMatrix::_add_menu_pressed(int p_id) {
	HtmlUIMatrixCase c;
	if (p_id == 0) {
		c.width = (int)editor->width_spin->get_value();
		c.height = (int)editor->height_spin->get_value();
	} else {
		ERR_FAIL_INDEX(p_id - 1, MATRIX_SIZE_COUNT);
		c = _sized(p_id - 1);
	}
	add_case(c);
}

void HtmlUIMatrix::_preset_selected(int p_index) {
	// Index 0 is the label of the menu.
	if (p_index > 0) {
		apply_preset(preset_option->get_item_metadata(p_index));
		preset_option->select(0);
	}
}

void HtmlUIMatrix::_size_selected(int p_index) {
	for (Cell *cell : cells) {
		_layout_cell(cell);
	}
	_save();
}

void HtmlUIMatrix::_overflow_toggled(bool p_on) {
	for (Cell *cell : cells) {
		if (!cell->stale) {
			_refresh_overflow(cell);
		}
	}
	_save();
}

// ---- The project's own matrix ----

void HtmlUIMatrix::_save() {
	if (!EditorSettings::get_singleton() || !restored) {
		return;
	}
	Array list;
	for (const Cell *cell : cells) {
		list.push_back(cell->setup.to_dictionary());
	}
	Dictionary stored;
	stored["cells"] = list;
	stored["cell_size"] = size_option->get_selected();
	stored["overflows"] = overflow_check->is_pressed();
	EditorSettings::get_singleton()->set_project_metadata("html_ui", "matrix", stored);
}

void HtmlUIMatrix::_restore() {
	Dictionary stored;
	if (EditorSettings::get_singleton()) {
		stored = EditorSettings::get_singleton()->get_project_metadata("html_ui", "matrix", Dictionary());
	}
	size_option->select(CLAMP((int)stored.get("cell_size", 1), 0, CELL_BOX_COUNT - 1));
	overflow_check->set_pressed_no_signal(stored.get("overflows", true));
	if (!stored.has("cells")) {
		apply_preset("Screens");
		return;
	}
	_clear_cells();
	const Array list = stored["cells"];
	for (int i = 0; i < list.size() && i < MAX_CELLS; i++) {
		_make_cell(HtmlUIMatrixCase::from_dictionary(list[i]));
	}
	hint->set_visible(cells.is_empty());
}

Array HtmlUIMatrix::get_report() const {
	Array out;
	for (const Cell *cell : cells) {
		Dictionary d;
		d["title"] = cell->title->get_text();
		d["setup"] = cell->setup.to_dictionary();
		d["rect"] = cell->holder->get_global_rect();
		d["zoom"] = cell->zoom;
		d["paused"] = cell->paused;
		d["stale"] = cell->stale;
		d["loads"] = cell->loads;
		d["overflows"] = cell->overlay->overflows.size();
		Array selected;
		for (const Rect2 &r : cell->overlay->selected) {
			selected.push_back(r);
		}
		d["selected"] = selected;
		d["view"] = cell->view;
		d["menu"] = cell->menu;
		out.push_back(d);
	}
	return out;
}

HtmlUIMatrix::HtmlUIMatrix(HtmlUIEditor *p_editor) {
	editor = p_editor;

	HFlowContainer *bar = memnew(HFlowContainer);
	add_child(bar);
	preset_option = memnew(OptionButton);
	preset_option->set_name("MatrixPreset");
	preset_option->add_item(TTR("Show a set..."));
	for (const String &name : get_preset_names()) {
		preset_option->add_item(name);
		preset_option->set_item_metadata(-1, name);
	}
	preset_option->set_tooltip_text(TTR("Fill the matrix with a set of cases: screen sizes, themes, languages, accessibility settings, states of the selected element or input prompts. It replaces the cells."));
	preset_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIMatrix::_preset_selected));
	bar->add_child(preset_option);
	add_button = memnew(MenuButton);
	add_button->set_text(TTR("Add Cell"));
	add_button->set_flat(false);
	add_button->set_tooltip_text(TTR("Add one more size to the matrix. Change what a cell shows with its own menu."));
	add_button->connect("about_to_popup", callable_mp(this, &HtmlUIMatrix::_fill_add_menu));
	add_button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &HtmlUIMatrix::_add_menu_pressed));
	bar->add_child(add_button);
	size_option = memnew(OptionButton);
	for (int i = 0; i < CELL_BOX_COUNT; i++) {
		size_option->add_item(CELL_BOX_NAMES[i]);
	}
	size_option->select(1);
	size_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIMatrix::_size_selected));
	bar->add_child(size_option);
	overflow_check = memnew(CheckBox);
	overflow_check->set_text(TTR("Outline text that does not fit"));
	overflow_check->set_pressed(true);
	overflow_check->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIMatrix::_overflow_toggled));
	bar->add_child(overflow_check);
	Label *help = memnew(Label);
	help->set_text(TTR("Click selects in every cell. Double-click opens that size in the single preview."));
	help->set_modulate(Color(1, 1, 1, 0.65));
	bar->add_child(help);

	hint = memnew(Label);
	hint->set_text(TTR("No cells. Choose a set, or Add Cell."));
	hint->hide();
	add_child(hint);
	scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->set_custom_minimum_size(Size2(200, 160) * EDSCALE);
	add_child(scroll);
	grid = memnew(HFlowContainer);
	grid->set_h_size_flags(SIZE_EXPAND_FILL);
	grid->add_theme_constant_override("h_separation", 16 * EDSCALE);
	grid->add_theme_constant_override("v_separation", 16 * EDSCALE);
	scroll->add_child(grid);
}

HtmlUIMatrix::~HtmlUIMatrix() {
	// The controls go with the node; only what is kept beside them is freed here.
	for (Cell *cell : cells) {
		if (TranslationServer::get_singleton()) {
			TranslationServer::get_singleton()->remove_domain(cell->domain);
		}
		memdelete(cell);
	}
}

#endif // TOOLS_ENABLED
