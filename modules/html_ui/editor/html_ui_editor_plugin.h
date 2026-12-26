/**************************************************************************/
/*  html_ui_editor_plugin.h                                               */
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

#include "html_preview_map.h"
#include "html_source_tree.h"
#include "html_ui_commands.h"
#include "html_ui_element_inspector.h"
#include "source_edit.h"

#include "core/templates/hash_map.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"
#include "editor/scene/3d/node_3d_editor_gizmos.h"

// The "UI" main screen: a live preview of an .html document, its DOM tree, a styles panel, attributes and events,
// an element palette and the source text. Every edit is a text patch (html_source_patcher / css_source_patcher)
// applied to the file, so the source stays the truth; the file is saved and the preview reloaded after each one.
//
// The preview is an HtmlView created through ClassDB and driven only through the script API in DESIGN.md (calls by
// name), so this file needs none of the view package's headers. See the report of the editor package for the exact
// methods used.

class Button;
class ConfirmationDialog;
class EditorFileDialog;
class CheckButton;
class HBoxContainer;
class CodeEdit;
class HtmlCodeEditor;
class HtmlSourceEditor;
class FindReplaceBar;
class ItemList;
class LineEdit;
class MenuButton;
class OptionButton;
class ScrollContainer;
class SpinBox;
class TabContainer;
class TextEdit;
class Timer;
class Tree;
class VBoxContainer;
class TreeItem;
class Label;
class PopupMenu;
class SplitContainer;
class HtmlUIEditorTools;
class HtmlUIDesigner;
class HtmlUIDesignOverlay;
class HtmlUIDesignPane;
class HtmlUIStylesPane;
class HtmlUIComputedPane;
class HtmlUILayoutPane;
class HtmlUIChangesPane;
class HtmlUITokensPane;
class HtmlUILayoutOverlay;
class HtmlUICdp;
class HtmlUIElementsDock;
class HtmlUISourceDock;
class HtmlUIStylesDock;

namespace HtmlUI {
struct DesignerWrite;
}

// Draws the devtools-style highlight of the selected element in the preview's coordinate space.
class HtmlUIOverlay : public Control {
	GDCLASS(HtmlUIOverlay, Control);

public:
	struct Box {
		Rect2 border_box; // View space.
		float margin[4] = {}; // top, right, bottom, left.
		float border[4] = {};
		float padding[4] = {};
	};
	// How the hover is drawn when something other than the pointer asked for it (Chrome DevTools' highlightNode): whether the name tag is
	// drawn, and a colour for any of the four layers (margin, border, padding, content). A new hover is drawn the usual way.
	struct HoverStyle {
		bool show_info = true;
		bool has_colors[4] = {};
		Color colors[4];
	};

private:
	bool has_selection = false;
	Box selection;
	bool has_hover = false;
	Box hover_box;
	String hover_label;
	String label;
	HoverStyle hover_style;
	Vector<Rect2> matches; // The elements the style rule under the code's caret applies to.
	String matches_label;
	float zoom = 1.0;
	int highlight_layer = -1;

protected:
	void _notification(int p_what);

public:
	void set_hover_style(const HoverStyle &p_style);
	const HoverStyle &get_hover_style() const { return hover_style; }

	// Which layer of the selection's box the pointer is on in the box model diagram: 0 margin, 1 border, 2 padding, 3 content; -1
	// none. The overlay then paints that layer and dims the other three, as the dev tools do.
	void set_highlight_layer(int p_layer);
	int get_highlight_layer() const { return highlight_layer; }
	void set_selection(const Box &p_box, const String &p_label);
	bool has_hover_box() const { return has_hover; }
	const String &get_hover_label() const { return hover_label; }
	void clear_selection();
	void set_hover(const Rect2 &p_rect);
	// The pointer is over an element: its margin, border, padding and content, and its name tag, as the dev tools draw them.
	void set_hover_box(const Box &p_box, const String &p_label);
	void clear_hover();
	void set_zoom(float p_zoom);
	// The elements of the style rule the caret is in, outlined in a second colour (live preview, DESIGN.md "Live preview and picking").
	void set_matches(const Vector<Rect2> &p_rects, const String &p_label);
	void clear_matches();
	const Vector<Rect2> &get_matches() const { return matches; }

	HtmlUIOverlay();
};

// The margin / border / padding / content numbers of the selected element. With set_editable(true) each number is a field, as in the
// browsers' dev tools: click it, type a value, Enter writes it (Esc puts the old one back, "-" removes the declaration), and the owner
// turns `field_edited(property, text)` into a declaration (layout_model.h, LayoutModel::box_edit).
class HtmlUIBoxModel : public Control {
	GDCLASS(HtmlUIBoxModel, Control);

	struct Field {
		Rect2 rect;
		String property; // margin-top, border-left-width, padding-bottom, width, height.
		String text;
	};

	HtmlUIOverlay::Box box;
	bool valid = false;
	bool editable = false;
	int hover_field = -1;
	int hover_layer = -1;
	LineEdit *field_editor = nullptr;
	int edit_field = -1;
	String edit_original;

	void _layout(Rect2 *r_layers, Vector<Field> &r_fields) const;
	int _field_at(const Point2 &p_point) const;
	int _layer_at(const Point2 &p_point) const;
	void _set_hover_layer(int p_layer);
	void _begin_edit(int p_field);
	void _end_edit(bool p_commit);
	void _editor_submitted(const String &p_text);
	void _editor_focus_exited();
	void _editor_gui_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_box(const HtmlUIOverlay::Box &p_box);
	void clear();
	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }
	virtual Size2 get_minimum_size() const override;
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2i()) const override;

	// The fields as `property=text`, for the tests, and the centre of one in this control's own coordinates (the harness clicks it).
	Vector<String> describe_fields() const;
	bool get_field_center(const String &p_property, Point2 &r_center) const;
	// The layer (0 margin, 1 border, 2 padding, 3 content, -1 none) under a point, and the one the pointer is on now.
	int get_layer_at(const Point2 &p_point) const { return _layer_at(p_point); }
	int get_hover_layer() const { return hover_layer; }
	void test_hover_layer(const Point2 &p_point);
	// A user types p_text into the field: emits field_edited. False when no such field is shown or the box is not editable.
	bool test_edit(const String &p_property, const String &p_text);
	bool is_editing() const { return edit_field >= 0; }
	// A user clicks a field, types into it, and presses Tab (or Shift+Tab). The property of the field being edited, empty when none.
	bool test_begin_edit(const String &p_property);
	void test_type(const String &p_text);
	void test_press_tab(bool p_shift);
	String get_editing_property() const;
	HtmlUIBoxModel();
};

class HtmlUIMatrix;

class HtmlUIEditor : public EditorDock, public HtmlUIElementHost {
	GDCLASS(HtmlUIEditor, EditorDock);

public:
	static constexpr int SOURCE_COLUMNS = 70; // The Source view is never narrower than this many characters of its font.
	struct PreviewStats {
		int reloads = 0; // Full reloads of the preview.
		int scans = 0; // HtmlSourceTree::scan() runs: opening a file and an edit of ours, never typing.
		int writes = 0; // Files written.
		double last_reload_ms = 0;
		double worst_reload_ms = 0;
	};

private:
	friend class HtmlUIMatrix; // the preview matrix (html_ui_matrix.cpp)
	friend class HtmlUIEditorTools; // tooling: visual editing, the lint panel and the keyframes editor (html_ui_tools.cpp)
	friend class HtmlUIKeyframesPanel;
	friend class HtmlUIDesigner; // the visual page designer (html_ui_designer.cpp)
	friend class HtmlUIDesignOverlay;
	friend class HtmlUIDesignPane;
	friend class HtmlUICdp; // Chrome DevTools on the preview (cdp/html_ui_cdp.cpp)
	HtmlUIEditorTools *tools = nullptr;
	HtmlUICdp *cdp = nullptr;
	HtmlUIDesigner *designer = nullptr;

	enum PanelTab {
		TAB_STYLES,
		TAB_ATTRIBUTES,
		TAB_EVENTS,
	};

	String path;
	String source;
	HtmlUI::HtmlSourceTree tree;
	Ref<Resource> document;
	int selected_node = -1; // The primary selection: what the panels show.
	Vector<int> selection; // Every selected element, the primary one included (the designer's multi-select); the nodes of `tree`.
	bool updating_ui = false;
	int pending_select_offset = -1; // After the next rescan, select the element whose start tag begins here.
	Vector<int> pending_select_offsets; // The same for several: the elements of a move or a paste.

	// Preview.
	Control *view = nullptr;
	Control *stage = nullptr;
	Control *holder = nullptr;
	HtmlUIOverlay *overlay = nullptr;
	ScrollContainer *preview_scroll = nullptr;
	Label *preview_message = nullptr;
	OptionButton *device_option = nullptr;
	SpinBox *width_spin = nullptr;
	SpinBox *height_spin = nullptr;
	OptionButton *zoom_option = nullptr;
	float zoom = 1.0;
	bool zoom_fit = true;
	// The size Chrome DevTools' device toolbar asked for (cdp/html_ui_cdp_emulation.cpp): the boxes show it and cannot change it until it is
	// let go, and then they have what the user had set.
	bool size_emulated = false;
	int saved_width = 1280;
	int saved_height = 720;
	int saved_device = 1;
	void _set_emulated_size(bool p_on, int p_width = 0, int p_height = 0);

	// The element tree's dock (html_ui_elements_dock.h): the filter, the tree, its buttons and the Elements list. The screen builds what is
	// inside it and keeps it in step with the page; Godot's dock system places it. Owned by the plugin's dock manager once added.
	HtmlUIElementsDock *elements_dock = nullptr;
	// The docks can be freed before this screen is (the bottom panel goes first when the editor closes): the ids say if they are still there.
	ObjectID elements_dock_id;
	ObjectID source_dock_id;
	ObjectID styles_dock_id;
	// The selected element in Godot's Inspector (html_ui_element_inspector.h, task 731): what the Inspector edits, kept for the screen's life.
	HtmlUIElementProperties *element_properties = nullptr;
	void _refresh_element_inspector();
	String inspector_label; // The name the Inspector was last given.
	void _show_element_in_inspector(bool p_focus_dock);
	bool _selected_text(String &r_text) const;
	Tree *dom_tree = nullptr;
	HashMap<int, TreeItem *> dom_items;
	ItemList *palette = nullptr;
	LineEdit *dom_filter = nullptr;
	Label *dom_empty = nullptr;
	Button *dom_add_button = nullptr;
	void _dom_filter_changed(const String &p_text);
	void _apply_dom_filter();
	void _update_dom_empty();

	// The cascade: Godot's bottom panel holds it as a dock (html_ui_bottom_docks.h), one tab beside Output and Debugger. `tabs` is what is inside.
	HtmlUIStylesDock *styles_dock = nullptr;
	TabContainer *tabs = nullptr;
	HtmlUIStylesPane *styles_pane = nullptr;
	HtmlUIBoxModel *box_model = nullptr;
	HtmlUIComputedPane *computed_pane = nullptr;
	HtmlUILayoutPane *layout_pane = nullptr;
	HtmlUIChangesPane *changes_pane = nullptr;
	HashMap<String, String> change_originals; // What each file said when this session first opened or edited it.
	// A built-in HtmlDocument (the `document` of an HtmlView in a scene, with no file of its own): its text is the resource's `source`,
	// and it is shown under a made-up path beside the scene so relative links resolve. Writes go to the resource, not to a file.
	String inline_path;
	// A built-in CssStyleSheet (a sub-resource of a scene) is shown the same way as a style sheet named `inline.css` beside the scene. It
	// is linked from no page, so the preview applies it to the page chosen in the page menu itself: the pages of the scene's HtmlViews that
	// use it first (an HtmlView with an inline document is offered as `inline-<node>.html`), then the project's.
	String inline_css_path;
	// The built-in resources whose `source` is the text of a made-up path: the document or sheet being edited, and the inline documents
	// offered as pages of an inline sheet.
	HashMap<String, Ref<Resource>> inline_files;
	void _inline_document_changed();
	void _write_inline(const Ref<Resource> &p_resource, const String &p_text);
	String _read_text(const String &p_file) const; // An inline file's resource text, else the file.
	::Node *test_scene_root = nullptr; // The tests' scene instead of the edited one.
	Vector<String> _inline_sheet_users(); // The pages of the scene's HtmlViews that use the sheet being edited (fills inline_files).
	void _set_preview_sheets();
	Array node_sheets; // The stylesheets array of the HtmlView whose document this is, when it was opened by selecting that node.
	HtmlUILayoutOverlay *layout_overlay = nullptr;
	Array style_sections; // What the Styles pane was last given (StyleModel::build_sections()): the Computed pane's declarations come from it.
	Button *pick_button = nullptr;
	bool pick_active = false;
	String last_style_file; // The file the last Styles edit went to, and the lines of the edit in it.
	int last_style_from = 0;
	int last_style_to = 0;
	Tree *attributes_tree = nullptr;
	LineEdit *new_attribute_name = nullptr;
	LineEdit *new_attribute_value = nullptr;
	LineEdit *element_text = nullptr;
	Tree *events_tree = nullptr;
	ItemList *audit_list = nullptr; // the Accessibility tab: what HtmlView.audit_accessibility() found
	Array audit_issues;

	// Source: a dock of the bottom panel too. It is "shown" when its tab is the one the bottom panel shows (or it floats, or sits in a side slot).
	HtmlUISourceDock *source_dock = nullptr;
	Label *source_position = nullptr; // "Ln 23, Col 4" in the Source dock's header.
	// The editor of the file shown (task 404): its CodeEdit and the HTML and CSS editor on it. In a screen with no script editor
	// around it (the unit tests) there is one plain CodeEdit and no HtmlSourceEditor.
	CodeEdit *code_edit = nullptr;
	HtmlCodeEditor *html_code_editor = nullptr;
	HtmlSourceEditor *source_editor = nullptr;
	HashMap<String, HtmlSourceEditor *> source_editors; // One per file shown, so each has its own undo history and caret.
	String source_key; // Which of them is shown: the file, and for text of a resource which resource.
	VBoxContainer *source_pages = nullptr;
	HBoxContainer *source_header = nullptr;
	HBoxContainer *source_menus = nullptr; // Edit, Search and Go To (TextEditorBase::EditMenusBase).
	FindReplaceBar *find_bar = nullptr;
	float source_zoom = 1.0;
	Timer *source_timer = nullptr; // Saves the text after a pause in typing.
	Label *file_label = nullptr;
	Label *unsaved_label = nullptr; // Shown while the Source view holds typing that is not saved yet.
	// The text each file had when the editor last read or wrote it: a file that has other text now was changed outside the editor
	// (another program, the script editor's unsaved buffer).
	HashMap<String, String> synced_text;
	// A change made outside the editor and a change made in the Source view, in the same place: the user decides.
	ConfirmationDialog *external_dialog = nullptr;
	String external_file;
	String external_text;
	Label *external_message = nullptr;
	Button *external_diff_button = nullptr;
	VBoxContainer *external_diff_box = nullptr; // The two texts side by side, shown by "Show differences".
	TextEdit *external_mine_edit = nullptr;
	TextEdit *external_disk_edit = nullptr;
	Button *clash_button = nullptr; // In the bar while the question is open (after Esc), to ask it again.
	Label *status_label = nullptr;

	Array matched_entries; // HtmlView.get_matched_declarations() of the selected element, for choosing where a new rule goes.

	// Live preview and picking (task 279). The Source view holds one file, `code_path`: the page itself, or the style sheet that
	// is being edited while `path` names the page the preview shows. The code editor's document is the only analysis of the text.
	enum CodeRole {
		CODE_PAGE,
		CODE_STYLESHEET,
	};
	CodeRole code_role = CODE_PAGE;
	String code_path;
	String code_text; // What the code editor last analysed.
	Vector<String> page_paths; // Style sheet mode: the pages the preview can show.
	Vector<String> page_candidates_override; // The tests' pages instead of the project index's.
	bool page_candidates_overridden = false;
	OptionButton *page_option = nullptr;
	OptionButton *file_option = nullptr; // A page: which of its files the Source view holds (the page, the style sheets it links).
	Vector<String> file_paths;
	Timer *preview_timer = nullptr;
	Timer *caret_timer = nullptr;
	bool preview_pending = false;
	bool code_dirty = false; // The Source view has text the file does not.
	double reload_ms = 0; // Smoothed cost of a reload: how long the preview waits after typing.
	uint32_t dom_signature = 0;
	String loaded_path; // The page the view holds.
	String marked_source; // The HTML the view was given: the page with data-hu-n on every element (the preview matrix loads the same).
	HtmlUIMatrix *matrix = nullptr; // The page at several sizes and states, in place of the single preview.
	Button *matrix_button = nullptr;
	int tinted_line = -1;
	PreviewStats stats;

	void _code_document_changed();
	void _code_text_changed();
	void _caret_moved();
	void _sync_from_caret();
	void _schedule_preview();
	void _preview_timeout();
	void _save_timeout();
	void _write_keeping_focus(const String &p_file, const String &p_text);
	void _adopt_page_text(const String &p_text, const HtmlUI::HtmlSourceTree &p_tree);
	void _set_code_text(const String &p_text);
	// Puts p_text, the file p_path, in the Source view's editor of that file (made the first time).
	void _show_code_buffer(const String &p_key, const String &p_path, const String &p_text);
	String _code_key(const String &p_path) const;
	void _connect_code_edit();
	void _source_gui_input(const Ref<InputEvent> &p_event);
	void _source_focused();
	void _refresh_from_outside();
	void _source_zoomed(float p_zoom);
	void _source_settings_changed();
	void _source_menu_popup(MenuButton *p_button);
	void _reveal_rule();
	void _show_in_code();
	void _clear_rule_tint();
	void _show_matches(const HtmlUI::PreviewRule &p_rule);
	void _wrap_tab_pages();
	void _update_caret_label();
	void _fill_pages();
	void _page_selected(int p_index);
	void _fill_files();
	void _file_selected(int p_index);
	void _open_code_file(const String &p_file);
	void _load_page(const String &p_page_path);
	Vector<Ref<HtmlUI::LangDocument>> _project_documents() const;

	void _build_ui();
	void _reload_from_disk();
	void _rescan();
	void _reload_preview();
	void _refresh_all();
	void _refresh_dom_tree();
	void _refresh_selection_panels();
	void _refresh_styles();
	void _refresh_attributes();
	void _refresh_events();
	void _audit_run();
	void _audit_selected(int p_index);
	void _refresh_overlay();
	void _refresh_selection_overlay();
	// The Layout pane (html_ui_layout_edit.cpp): the page's grid and flex containers, the overlays of the ones switched on, and
	// the box model's edits.
	void _refresh_layout(bool p_force = false);
	void _layout_overlays_changed();
	void _refresh_changes();
	void _revert_changes();
	void _layout_reveal(int p_node);
	void _box_edit(const String &p_property, const String &p_text);
	void _update_stage_size();
	void _apply_zoom();
	void _show_status(const String &p_message, bool p_error = false);
	void _devtools_settings_changed();

	void _file_changed_on_disk(const PackedStringArray &p_resources);
	void _device_selected(int p_index);
	void _size_changed(double p_value);
	void _zoom_selected(int p_index);
	void _preview_resized();

	void _dom_item_selected();
	Variant _dom_get_drag_data(const Point2 &p_point, Control *p_from);
	bool _dom_can_drop_data(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	Variant _palette_get_drag_data(const Point2 &p_point, Control *p_from);
	void _dom_drop_data(const Point2 &p_point, const Variant &p_data, Control *p_from);
	void _delete_selected();
	void _duplicate_selected();
	// Copy, Cut and Paste of elements (task 648): the markup as written, kept here and on the system clipboard.
	Vector<String> element_clipboard;
	void _copy_selected(bool p_cut);
	void _paste_elements();
	static String _why_nothing_to_paste(const HtmlUIEditor *p_editor);
	// The Create button of the "No HTML document open" state (task 648): a new page, and its style sheet, for the selected HtmlView.
	Button *create_button = nullptr;
	EditorFileDialog *create_dialog = nullptr;
	ObjectID create_view_id;
	void _update_create_button();
	void _create_pressed();
	void _create_path_chosen(const String &p_path);
	void _create_dialog_visibility();
	::Node *_selected_html_view() const;
	String _default_page_path(const ::Node *p_view) const;
	void _move_selected(int p_direction);

	// The command list (html_ui_commands.h): what each action does, why it cannot, the right-click menus and the keys.
	static HtmlUIEditor *active_editor;
	PopupMenu *context_menu = nullptr;
	static String _why_no_page(const HtmlUIEditor *p_editor);
	static String _why_no_element(const HtmlUIEditor *p_editor);
	static String _why_no_source(const HtmlUIEditor *p_editor);
	static String _why_no_design(const HtmlUIEditor *p_editor);
	void _cmd_wrap_in_box();
	void _cmd_add_class();
	void _cmd_show_in_source();
	void _cmd_select_parent();
	void _cmd_step_file(int p_direction);
	void _cmd_step_zoom(int p_direction);
	void _cmd_choose_device(int p_index);
	void _cmd_choose_zoom(int p_index);
	void _cmd_show_tab(int p_index);
	void _cmd_insert_element(int p_index, bool p_inside);
	void _cmd_ask_element();
	void _cmd_press_source_shortcut(const String &p_path);
	void _cmd_audit();
	void _cmd_escape();
	void _command_menu_pressed(int p_index);
	void _page_gui_input(const Ref<InputEvent> &p_event);
	void _update_command_tooltips();
	void _palette_insert(bool p_inside);
	void _palette_activated(int p_index);

	void _on_html_event(const Variant &p_event);
	int _node_for_element(const Variant &p_element) const;
	Variant _element_for_node(int p_node) const;
	void _select_node(int p_node, bool p_update_tree = true, bool p_reveal = true);
	// Several elements at once: p_primary is the one the panels show. Nodes that are not elements are left out.
	void _set_selection(const Vector<int> &p_nodes, int p_primary, bool p_reveal = true);

	void _style_op(const Dictionary &p_edit);
	void _forced_state_changed(bool p_hover, bool p_active, bool p_focus);
	Dictionary _style_context() const;
	void _refresh_computed();
	void _computed_rule_requested(const String &p_rule_key, const String &p_file, int p_line);
	void _pick_toggled(bool p_on);
	void _show_hover(int p_node);
	void _dom_tree_gui_input(const Ref<InputEvent> &p_event);
	void _select_source_location(int p_node);
	void _source_requested(const String &p_file, int p_line);
	void _attributes_item_edited();
	void _attributes_button(Object *p_item, int p_column, int p_id, int p_mouse_button);
	void _attribute_add();
	void _element_text_submitted(const String &p_text);
	void _events_button(Object *p_item, int p_column, int p_id, int p_mouse_button);
	void _events_item_edited();
	void _connect_event(const String &p_type);
	void _disconnect_event(const String &p_type);
	void _request_script_stub(const String &p_method);

	// Commits `p_new_source` as one undoable step on the document.
	void _commit_source(const String &p_action, const String &p_new_source);
	void _apply_html_edits(const String &p_action, const Vector<HtmlUI::SourceEdit> &p_edits, const String &p_error);
	void _commit_file_text(const String &p_action, const String &p_file, const String &p_old_text, const String &p_new_text);
	// Several files at once as one undo step (the designer's gestures touch the page and its sheets together).
	void _commit_files_text(const String &p_action, const Vector<HtmlUI::DesignerWrite> &p_writes);
	void _write_other_file(const String &p_path, const String &p_text);
	void _write_file(const String &p_file, const String &p_text);
	// The step the undo history makes of p_now (file -> text it leaves), p_old (file -> text it started from).
	// p_new_files (path -> text) are files the step makes: written before the step's texts, and taken away again by undo.
	void _commit_step(const String &p_action, const Dictionary &p_now, const Dictionary &p_old, const Dictionary &p_new_files = Dictionary());
	HtmlUITokensPane *tokens_pane = nullptr;
	// The tokens tab (task 649): the custom properties of the sheets the page links, and an edit of one as a patch of its value.
	void _refresh_tokens();
	void _token_edited(const String &p_file, const String &p_selector, const String &p_name, const String &p_value);
	ConfirmationDialog *extract_dialog = nullptr;
	LineEdit *extract_name = nullptr;
	Label *extract_info = nullptr;
	void _cmd_extract_component();
	void _extract_name_changed(const String &p_text);
	void _extract_confirmed();
	// "" when p_tag can be the component's name here, else why not (the syntax, or a file in the component folder that is there).
	String _extract_problem(const String &p_tag) const;
	// What a file holds now, as far as the editor can tell: the Source view's text when it shows the file, merged with a change made
	// outside the editor since the file was last read or written. False when the two changed the same lines.
	bool _current_text(const String &p_file, String &r_text) const;
	// p_target (a step's result, made from p_base) with whatever changed in the file since p_base kept. False on a clash.
	bool _merge_into_current(const String &p_file, const String &p_base, const String &p_target, String &r_text) const;
	bool _merge_step(const Dictionary &p_targets, const Dictionary &p_bases, Dictionary &r_merged, String &r_clash) const;
	// A file changed outside the editor: the text the editor should hold of it (the Source view's typing kept). False on a clash,
	// which asks the user.
	bool _adopt_external(const String &p_file, const String &p_external, String &r_text);
	void _ask_external_clash(const String &p_file, const String &p_external);
	void _external_clash_keep();
	void _external_clash_later();
	void _external_clash_action(const String &p_action);
	void _fill_external_differences();
	void _external_diff_scrolled(double p_value, bool p_from_disk);
	void _update_clash_button();
	void _reopen_external_clash();
	bool _clash_blocks_leaving();
	void _update_unsaved_marker();

	String _computed(const Variant &p_element, const String &p_property) const;
	bool _read_box(const Variant &p_element, HtmlUIOverlay::Box &r_box) const;
	String _node_label(int p_node) const;
	int _find_style_element(int p_nth) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	virtual void input(const Ref<InputEvent> &p_event) override;
	virtual void shortcut_input(const Ref<InputEvent> &p_key_event) override;

	// The screen's actions as one list (task 729): the table of commands, the one screen the palette's entries act on, a message in the
	// status line, and a right-click menu at a screen position (p_menu is an HtmlUI::EditorCommand::Menu).
	static void build_commands(Vector<HtmlUI::EditorCommand> &r_list);
	static HtmlUIEditor *get_active() { return active_editor; }
	// A style sheet the way the screen has it (the Source view's unsaved typing included), and a new text for it as one undo step: what
	// Import Design Tokens reads and writes (task 659).
	String get_sheet_text(const String &p_file) const;
	void write_sheet_text(const String &p_action, const String &p_file, const String &p_text);
	void show_message(const String &p_message, bool p_error = false) { _show_status(p_message, p_error); }
	void open_context_menu(int p_menu, const Point2 &p_screen_position);
	// A right click on the page at p_point (in the page's coordinates, as seen by p_from): the element under it is selected, then the menu opens.
	void open_page_context_menu(const Point2 &p_point, Control *p_from);
	PopupMenu *get_context_menu() const { return context_menu; }
	// For the windowed test (tests/editor_commands): the list as the editor has it, running one by id, and the reason one cannot run.
	Dictionary get_command_report() const;
	bool run_command(const String &p_id);
	String get_command_unavailable(const String &p_id) const;

	// Bound for undo/redo: set the text of a file (this document, or a linked stylesheet).
	void set_file_text(const String &p_path, const String &p_text);
	// The same for several files (path -> text), written together and the page reloaded once.
	void set_files_text(const Dictionary &p_texts);
	// One undo or redo step: p_targets (file -> the text the step leaves) written over p_bases (file -> the text the step was made
	// from), so what was typed in the Source view or written by another program since stays. False, and nothing written, when a file
	// changed in the same place. This is what the undo history calls, never the snapshot.
	bool apply_step(const Dictionary &p_targets, const Dictionary &p_bases);
	// The Source view holds typing that is not saved yet, and the plugin's hooks (Save, Run, quit) for it.
	bool has_unsaved_source() const { return code_dirty; }
	String get_unsaved_source_file() const { return code_path; }
	String get_document_path() const { return document.is_valid() ? document->get_path() : String(); }
	bool has_external_clash() const { return !external_file.is_empty(); }
	void resolve_external_clash(bool p_keep_mine);
	void show_external_differences(bool p_show);
	// {asked, visible, dialog_visible, mine, disk}: the differences view's two columns, for the tests.
	Dictionary get_external_differences() const;
	void ask_external_clash_again() { _reopen_external_clash(); }
	void test_file_changed(const PackedStringArray &p_files) { _file_changed_on_disk(p_files); }
	// Makes p_path (an .html file) and a style sheet beside it, with a starter page that links the sheet, and opens the page. When p_view is
	// an HtmlView it shows the page from then on (one undo step). An existing page is never overwritten. The Create button calls this.
	Error create_page(::Node *p_view, const String &p_path);
	// Makes a component of the selected element (task 649): <tag>.html with its markup, <tag>.css with the rules only it uses, a script
	// stub, all in the project's component folder, and the element in the page becomes <tag></tag>; the page, the sheets the rules left and
	// the three files are one undo step. OK, or why not (also shown in the status line).
	Error extract_component(const String &p_tag);
	// What undo and redo of a step that made files do (bound for the undo history): write the files (path -> text), or take them away.
	void create_files(const Dictionary &p_files);
	void delete_files(const PackedStringArray &p_paths);
	String get_extract_suggestion() const;
	bool is_create_button_visible() const;
	// The page the Create button suggests for a view: beside the scene, named after the node, one that is not there yet.
	String get_default_page_path(const ::Node *p_view) const { return _default_page_path(p_view); }
	const Vector<String> &get_element_clipboard() const { return element_clipboard; }
	// The elements the element palette offers: their names and markup, for the designer's palette.
	static int get_palette_size();
	static String get_palette_label(int p_index);
	static String get_palette_html(int p_index);
	// The UI kit's pieces (the designer offers them when the project has res://ui_kit/kit.css).
	static int get_kit_palette_size();
	static String get_kit_palette_label(int p_index);
	static String get_kit_palette_html(int p_index);

	HtmlUIEditorTools *get_tools() const { return tools; }
	HtmlUIDesigner *get_designer() const { return designer; }
	HtmlUICdp *get_cdp() const { return cdp; }
	const Vector<int> &get_selection() const { return selection; }
	HtmlUIStylesPane *get_styles_pane() const { return styles_pane; }
	HtmlUIComputedPane *get_computed_pane() const { return computed_pane; }
	HtmlUILayoutPane *get_layout_pane() const { return layout_pane; }
	HtmlUIChangesPane *get_changes_pane() const { return changes_pane; }
	HtmlUITokensPane *get_tokens_pane() const { return tokens_pane; }
	HtmlUILayoutOverlay *get_layout_overlay() const { return layout_overlay; }
	HtmlUIBoxModel *get_box_model() const { return box_model; }
	Control *get_view() const { return view; }
	// The Layout pane lists the page's containers while it is shown; the tests ask for it.
	void test_refresh_layout() { _refresh_layout(true); }
	// A screen made without an editor has no bottom panel: a test that needs the code editor active (it analyses the text only while in a
	// tree) puts the Source and Styles docks in the scene root, and takes them out again before it frees the screen, which then frees them.
	void test_attach_docks();
	void test_detach_docks();
	// The user ticks (or clears) the box of a container in the Layout pane.
	bool test_layout_toggle(int p_node, bool p_on);
	bool is_picking() const { return pick_active; }
	// What the pointer does over the preview, for the tests: it is over the element of the source tree (-1: over nothing).
	void test_hover_node(int p_node) { _show_hover(p_node); }
	int get_selected_node() const { return selected_node; }
	const String &get_source() const { return source; }
	CodeEdit *get_code_edit() const { return code_edit; }
	HtmlUIOverlay *get_overlay() const { return overlay; }
	const HtmlUI::HtmlSourceTree &get_source_tree() const { return tree; }
	void test_select_node(int p_node) { _select_node(p_node); }
	// The preview matrix (task 657), in place of the single preview.
	void set_matrix_active(bool p_active);
	bool is_matrix_active() const;
	HtmlUIMatrix *get_matrix() const { return matrix; }
	// For the windowed test (tests/editor_commands): what each cell holds; reload_matrix() does the pending reloads now.
	Array get_matrix_report() const;
	void reload_matrix();
	bool apply_matrix_preset(const String &p_name);
	// An edit made in the Styles pane as a user makes it (op: set_value, set_name, toggle, remove, add; value is the new value, the new
	// name for set_name, and the value of an added declaration named by `property`), and the pane's rows as `selector | name: value | flags`.
	bool test_style_edit(const String &p_op, const String &p_selector, const String &p_property, const String &p_value);
	PackedStringArray test_describe_styles() const;
	void test_click_node(int p_node);
	// The tests: pages a style sheet can be shown on (instead of the project index's), what the live preview did, and the screen's
	// state as one Dictionary (bound, so the windowed test of tests/html_ui_live_preview reads it from a script).
	void test_set_page_candidates(const Vector<String> &p_paths);
	const PreviewStats &get_preview_stats() const { return stats; }
	Dictionary get_preview_state() const;
	// The visual page designer's state as one Dictionary (bound, for the windowed test of tests/html_ui_designer).
	Dictionary get_designer_state() const;
	// The Layout pane and its overlays as one Dictionary (bound, for the windowed test of tests/layout_harness).
	Dictionary get_layout_state() const;
	bool is_code_page() const { return code_role == CODE_PAGE; }
	const String &get_code_path() const { return code_path; }
	const String &get_page_path() const { return path; }
	HtmlCodeEditor *get_html_code_editor() const { return html_code_editor; }
	ScrollContainer *get_preview_scroll() const { return preview_scroll; }
	// Shows the tab that holds a pane (the tabs keep each pane in a scroll container), and the Styles dock that holds the tabs.
	void show_tab_of(Control *p_pane);
	// The Source dock and the Styles dock of the bottom panel (html_ui_bottom_docks.h). Shown: the tab the bottom panel shows, a floating window
	// or a side slot. Hiding closes the bottom panel when the dock is its tab, and closes a dock somewhere else (it comes back to where it was).
	HtmlUISourceDock *get_source_dock() const { return source_dock; }
	HtmlUIStylesDock *get_styles_dock() const { return styles_dock; }
	TabContainer *get_tabs() const { return tabs; }
	bool is_source_shown() const;
	bool is_styles_shown() const;
	void show_source(bool p_show = true);
	void show_styles(bool p_show = true);
	// "Put Source Beside or Under the Preview": a floating Source window sits beside the page; put back, it is the bottom panel's tab again.
	void toggle_source_floating();
	bool is_source_floating() const;
	String get_source_position() const; // The caret label over the Source, for the tests.
	// The element tree's dock is on screen (open, in a visible tab or a window).
	bool is_dom_shown() const;
	HtmlUIElementsDock *get_elements_dock() const { return elements_dock; }
	HtmlUIElementProperties *get_element_properties() const { return element_properties; }
	// HtmlUIElementHost: what the Inspector asks and does for the selected element.
	virtual int element_node() const override { return selected_node; }
	virtual String element_label() const override;
	virtual PackedStringArray element_attribute_names() const override;
	virtual Vector<HtmlUI::ComponentExport> element_component_exports() const override;
	virtual String element_attribute(const String &p_name) const override;
	virtual bool element_own_text(String &r_text) const override { return _selected_text(r_text); }
	virtual String element_style_inline(const String &p_property, bool &r_set) const override;
	virtual Dictionary element_computed_styles() const override;
	virtual void element_set_attribute(const String &p_name, const String &p_value, const String &p_action) override;
	virtual void element_remove_attribute(const String &p_name, const String &p_action) override;
	virtual void element_set_text(const String &p_text, const String &p_action) override;
	virtual void element_set_style(const String &p_property, const String &p_value, const String &p_action) override;
	Tree *get_dom_tree() const { return dom_tree; }
	LineEdit *get_dom_filter() const { return dom_filter; }
	// The item of an element (a node of the source tree) in the dock's tree, null when it has none or the filter hides it.
	TreeItem *get_dom_item(int p_node) const;
	void flush_preview() { _preview_timeout(); }
	void flush_caret() { _sync_from_caret(); }
	bool is_inline_document() const { return !inline_path.is_empty(); }
	bool is_inline_sheet() const { return !inline_css_path.is_empty(); }
	void test_set_scene_root(::Node *p_root) { test_scene_root = p_root; }
	void flush_save() { _save_timeout(); }
	// The element of the source tree under a point of the preview (in the page's coordinates), -1 over nothing.
	int test_node_at(const Point2 &p_point);
	void test_set_picking(bool p_on);
	Control *get_preview() const { return view; }
	void edit_document(const Ref<Resource> &p_document);
	// The preview applies these as the selected HtmlView does (its `stylesheets`), before the page's own sheets.
	void set_node_sheets(const Array &p_sheets);
	void clear_document();
	bool is_editing(const Object *p_object) const;

	HtmlUIEditor();
	~HtmlUIEditor();
};

class HtmlUIEditorPlugin : public EditorPlugin {
	GDCLASS(HtmlUIEditorPlugin, EditorPlugin);

	HtmlUIEditor *editor = nullptr;
	Ref<HtmlUIElementInspectorPlugin> element_inspector_plugin; // The Inspector's rows for the selected element.
	Ref<EditorNode3DGizmoPlugin> panel_gizmo; // the gizmo of HtmlView3D panels (html_view_3d_gizmo_plugin.h)
	void _add_panel_gizmo();
	void _connect_selection();
	void _selection_changed();

public:
	virtual String get_plugin_name() const override { return "UI"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;
	virtual void set_current() override;
	virtual void clear() override;
	// The Source view saves itself a moment after typing stops; these make Save, Run and quit save it at once and ask first.
	virtual String get_unsaved_status(const String &p_for_scene = "") const override;
	virtual void save_external_data() override;
	virtual void apply_changes() override;

	HtmlUIEditorPlugin();
	~HtmlUIEditorPlugin();
};

// register_types.cpp adds the plugin with EditorPlugins::add_by_type<HtmlUIEditorPlugin>() at
// MODULE_INITIALIZATION_LEVEL_EDITOR.
