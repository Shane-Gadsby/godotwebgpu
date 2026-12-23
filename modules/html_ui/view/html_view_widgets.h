/**************************************************************************/
/*  html_view_widgets.h                                                   */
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

#include "../dom/html_dom.h"

#include "core/input/input_event.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

class HtmlView;

// HtmlView, the compound widgets as built-in behaviour (task 634): the keyboard, pad and pointer rules of role=tablist / tab / tabpanel (WAI-ARIA
// Authoring Practices "tabs"), a focusable role=separator as a splitter ("window splitter") and role=menubar / menu / menuitem* as menus and
// submenus on the popover path. Plain HTML works: the page writes the roles, the engine keeps aria-selected, tabindex, `hidden`, aria-checked and
// the open submenus in step and fires `change`. The work is in view/html_view_widgets.cpp; HtmlView calls the hooks below from its input handlers
// and keeps the little state they need in `rare->widgets`. A hook looks at the role of the node it is given first and does nothing for a page
// that has none of these roles.

namespace HtmlUI {

struct SplitInfo;

class Widgets {
public:
	// ---- Hooks (no state kept) ----
	// A key down on the focused node (or, for Ctrl+PageUp and Ctrl+PageDown, anywhere inside a tab list or its panels). True when it was the widget's.
	static bool key_down(HtmlView &p_view, NodeId p_focus, const Ref<InputEventKey> &p_event);
	// A D-pad direction (as the key it stands for) on a focused tab, menu item or grabbed splitter. True when the widget took it.
	static bool pad_step(HtmlView &p_view, NodeId p_focus, Key p_key);
	// The shoulder buttons: the neighbouring tab of the tab list the focus is in. True when there was one.
	static bool pad_shoulder(HtmlView &p_view, bool p_next);
	// The pad's accept on a focused splitter: grab it (the D-pad then resizes) or let it go. True when it was one.
	static bool pad_accept(HtmlView &p_view, NodeId p_focus);
	// The pad's cancel: lets a grabbed splitter go. True when one was.
	static bool pad_cancel(HtmlView &p_view);
	// The pad's B with the focus in a menu: closes that menu, the focus back on the item that opened it (what ui_cancel does where the project maps B to it).
	static bool pad_back(HtmlView &p_view);
	// The default action of a click on p_node (or an ancestor of the target): select a tab, choose a menu item. True when it was the widget's.
	static bool click(HtmlView &p_view, NodeId p_node);
	// A popover is about to be laid out as showing (popover_opening: a submenu is marked, so the style sheet can place it) and has opened (popover_shown: a menu puts the focus on its first item).
	static void popover_opening(HtmlView &p_view, NodeId p_popover);
	static void popover_shown(HtmlView &p_view, NodeId p_popover);
	// A Tab key press: a menu the focus is in closes (the focus goes back to what opened it) before the focus moves on.
	static void tab_pressed(HtmlView &p_view);
	// The pointer is over p_node while a popover is open: a menu item takes the focus, a submenu opens, a menu bar item opens its menu.
	static void hover(HtmlView &p_view, NodeId p_node);
	// The focus left p_old: a grabbed splitter is let go.
	static void focus_left(HtmlView &p_view, NodeId p_old);
	// Once per document load (before autofocus): tab lists and splitters are put in step with their markup, and saved splitter sizes read.
	static void sync_document(HtmlView &p_view);
	// Where `data-persist` keeps the sizes (default user://html_ui_splits.cfg); a test points it at a folder it can write to.
	static void set_persist_path_for_test(const String &p_path);
	// Pointer input: a press on a splitter starts its drag (made on the first press). False when it was not one.
	static bool mouse_press(HtmlView &p_view, NodeId p_node, const Ref<InputEventMouseButton> &p_event);
	static bool touch_input(HtmlView &p_view, const Ref<InputEvent> &p_event);

	// ---- State (HtmlView::Rare) ----
	bool mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event);
	bool mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	bool is_dragging() const { return drag.active; }
	void clear();

private:
	struct Drag {
		bool active = false;
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		Vector2 press;
		float start_size = 0.0f; // the primary pane's border box along the axis when the press came, px
		int touch = -1; // the finger, or -1 for the mouse
	} drag;
	NodeId grabbed = INVALID_NODE; // the splitter the pad has hold of (the D-pad resizes it)
	uint32_t grabbed_generation = 0;
	String typeahead; // what was typed in a menu lately, and when
	uint64_t typeahead_usec = 0;
	HashMap<NodeId, float> collapsed_from; // a splitter collapsed with Enter: the size it goes back to (percent)

	// ---- Roles ----
	static String role_of(HtmlView &p_view, NodeId p_node);
	static bool is_menuitem_role(const String &p_role);
	static NodeId ancestor_role(HtmlView &p_view, NodeId p_node, const char *p_role, bool p_inclusive = false);
	static bool is_displayed(HtmlView &p_view, NodeId p_node);
	static bool is_disabled(HtmlView &p_view, NodeId p_node);
	static NodeId prev_element(HtmlView &p_view, NodeId p_node);
	static void set_attr(HtmlView &p_view, NodeId p_node, const char *p_name, const String &p_value);
	static bool rtl(HtmlView &p_view, NodeId p_node);
	static NodeId first_token_id(HtmlView &p_view, NodeId p_node, const char *p_attribute);
	static NodeId containing_popover(HtmlView &p_view, NodeId p_node);
	static void panels_for(HtmlView &p_view, NodeId p_tablist, const LocalVector<NodeId> &p_tabs, LocalVector<NodeId> &r_panels);

	// ---- Tabs ----
	static void tabs_of(HtmlView &p_view, NodeId p_tablist, LocalVector<NodeId> &r_tabs);
	static NodeId panel_of(HtmlView &p_view, NodeId p_tablist, NodeId p_tab, int p_index, int p_count);
	static void apply_tabs(HtmlView &p_view, NodeId p_tablist, int p_selected);
	static int selected_index(HtmlView &p_view, const LocalVector<NodeId> &p_tabs);
	static void sync_tablist(HtmlView &p_view, NodeId p_tablist);
	static bool select_tab(HtmlView &p_view, NodeId p_tablist, int p_index, bool p_focus_tab, bool p_visible);
	static NodeId tablist_for(HtmlView &p_view, NodeId p_focus);
	static bool step_tabs(HtmlView &p_view, NodeId p_tablist, int p_step, bool p_focus_tab, bool p_visible);
	static bool tab_key(HtmlView &p_view, NodeId p_tab, Key p_key);

	// ---- Menus ----
	static NodeId menu_of(HtmlView &p_view, NodeId p_item);
	static void menu_items(HtmlView &p_view, NodeId p_menu, LocalVector<NodeId> &r_items);
	static NodeId submenu_of(HtmlView &p_view, NodeId p_item);
	static bool open_submenu(HtmlView &p_view, NodeId p_item, bool p_last);
	static void focus_menu_item(HtmlView &p_view, NodeId p_menu, bool p_last);
	static NodeId menu_popover(HtmlView &p_view, NodeId p_menu);
	static void close_menus(HtmlView &p_view, NodeId p_from);
	static bool menu_key(HtmlView &p_view, NodeId p_item, const Ref<InputEventKey> &p_event, Key p_key);
	static bool move_in_menu(HtmlView &p_view, NodeId p_item, NodeId p_menu, int p_step, bool p_to_edge, bool p_last);
	static bool menubar_neighbour(HtmlView &p_view, NodeId p_bar_item, int p_step, bool p_open_menu);
	static bool activate_menuitem(HtmlView &p_view, NodeId p_item, const String &p_role);
	bool type_ahead(HtmlView &p_view, NodeId p_item, NodeId p_menu, char32_t p_char);
	static bool typed_in_menu(HtmlView &p_view, NodeId p_item, const Ref<InputEventKey> &p_event);

	// ---- Splitters ----
	static bool is_splitter(HtmlView &p_view, NodeId p_node);
	static bool split_info(HtmlView &p_view, NodeId p_sep, SplitInfo &r_info);
	static bool split_set(HtmlView &p_view, NodeId p_sep, float p_percent, bool p_notify, bool p_ignore_range = false);
	static float split_value(HtmlView &p_view, NodeId p_sep, const SplitInfo &p_info);
	static bool split_key(HtmlView &p_view, NodeId p_sep, Key p_key, bool p_pad);
	static void split_load(HtmlView &p_view, NodeId p_sep);
	static void split_save(HtmlView &p_view, NodeId p_sep, float p_percent);
	void drag_to(HtmlView &p_view, const Vector2 &p_position);
	void drag_end(HtmlView &p_view);
};

} // namespace HtmlUI
