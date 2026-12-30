/**************************************************************************/
/*  html_view_players.cpp                                                 */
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

// Per-player focus for local co-op and split screen (task 658). Godot has one focus owner for a viewport, so a menu two people share
// has had a SubViewport each and hand-written routing. Here a view can give a pad to a player: that player has a focused element of its
// own, moved by that pad only, with its own :focus, :focus-visible and `action` events, while the keyboard, the mouse and every pad
// nobody holds stay with player 0, as in a view with one player.
//
// How it works: player 0's focus, held directions and hold are the view's own members. Another player's are kept in a PlayerFocus, and
// PlayerScope swaps them in for as long as that player's input (or a script call for that player) is handled, so the one body of focus,
// navigation and action code runs for every player. What a scope changes: the members the pad rules and keyboard rules read, nothing else.

#include "../dom/html_dom.h"
#include "html_element.h"
#include "html_view.h"

#include "core/input/input.h"

using namespace HtmlUI;

namespace {
// The attribute that says which players have an element focused: "0 2" is player 0 and player 2. Written only while the view has
// more than one player, so a page for one player sees no change.
const StringName &players_focus_attr() {
	static const StringName n("data-focus-player");
	return n;
}
// The attribute an author puts on a panel to give it to some players: `data-player="1"` or `data-player="1 2"`. The pad of a player
// that is not listed cannot move the focus into it. Elements outside every such panel are everyone's.
const StringName &players_scope_attr() {
	static const StringName n("data-player");
	return n;
}
} //namespace

// ---------------------------------------------------------------------------------------------------------------------
// Swapping a player in

void HtmlView::_player_swap(int p_player) {
	_rouse();
	PlayerFocus &pf = player_focus[p_player];
	SWAP(focused, pf.focused);
	SWAP(remembered_focus, pf.remembered_focus);
	SWAP(focus_value, pf.focus_value);
	SWAP(actions_down, pf.actions_down);
	SWAP(hold, pf.hold);
	SWAP(nav_held, pf.nav_held);
	SWAP(nav_repeat_dir, pf.nav_repeat_dir);
	SWAP(nav_repeat_wait, pf.nav_repeat_wait);
	SWAP(nav_repeat_event, pf.nav_repeat_event);
	SWAP(keyboard_modality, pf.keyboard_modality);
	SWAP(virtual_cursor_enabled, pf.virtual_cursor_enabled);
}

HtmlView::PlayerScope::PlayerScope(HtmlView &p_view, int p_player) :
		view(p_view), player(p_player), previous(p_view.active_player) {
	if (previous == player) {
		return;
	}
	if (previous != 0) {
		view._player_swap(previous); // back to the first player's members, which the swap left in the previous player's place
	}
	if (player != 0) {
		view._player_swap(player);
	}
	view.active_player = player;
}

HtmlView::PlayerScope::~PlayerScope() {
	if (previous == player) {
		return;
	}
	if (player != 0) {
		view._player_swap(player);
	}
	if (previous != 0) {
		view._player_swap(previous);
	}
	view.active_player = previous;
}

// The element player p_player has focused, whichever player is swapped in just now.
const HtmlView::NodeRef &HtmlView::_player_focus_ref(int p_player) const {
	static const NodeRef none;
	if (p_player == active_player) {
		return focused;
	}
	// A swapped-in player's own members hold its focus; the first player's is in that player's place.
	const PlayerFocus *pf = player_focus.getptr(p_player == 0 ? active_player : p_player);
	return pf ? pf->focused : none;
}

bool HtmlView::_other_players_focus_inside(NodeId p_node, bool p_exact) const {
	if (player_focus.is_empty() || p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return false;
	}
	for (int q = 0; q < MAX_PLAYERS; q++) {
		if (q == active_player || (q != 0 && !player_focus.has(q))) {
			continue;
		}
		const NodeRef &r = _player_focus_ref(q);
		if (_alive(r) && (p_exact ? r.id == p_node : dom.is_inclusive_ancestor(p_node, r.id))) {
			return true;
		}
	}
	return false;
}

// Writes data-focus-player on p_node: the players that have it focused, so a style sheet can give each its own ring.
void HtmlView::_mark_player_focus(NodeId p_node) {
	if (player_focus.is_empty() || p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return;
	}
	String who;
	for (int q = 0; q < MAX_PLAYERS; q++) {
		if (q != 0 && !player_focus.has(q)) {
			continue;
		}
		const NodeRef &r = _player_focus_ref(q);
		if (_alive(r) && r.id == p_node) {
			who += (who.is_empty() ? "" : " ") + itos(q);
		}
	}
	const String *now = dom.get_attribute(p_node, players_focus_attr());
	if (who.is_empty()) {
		if (now) {
			dom.remove_attribute(p_node, players_focus_attr());
		}
	} else if (!now || *now != who) {
		dom.set_attribute(p_node, players_focus_attr(), who);
	}
}

// Whether player p_player may move its focus onto p_node: the nearest `data-player` panel around it, if any, must list the player.
bool HtmlView::_player_allows(NodeId p_node, int p_player) const {
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const String *list = dom.get_attribute(n, players_scope_attr());
		if (!list) {
			continue;
		}
		const Vector<String> parts = list->split_spaces();
		for (const String &part : parts) {
			if (part.is_valid_int() && part.to_int() == p_player) {
				return true;
			}
		}
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The players

void HtmlView::set_player_device(int p_player, int p_device) {
	ERR_FAIL_COND_MSG(p_player < 1 || p_player >= MAX_PLAYERS, vformat("A player is 1 to %d (player 0 is the keyboard, the mouse and every pad nobody holds).", MAX_PLAYERS - 1));
	pool_dirty |= POOL_INPUT;
	const bool first = player_focus.is_empty();
	if (!player_focus.has(p_player)) {
		player_focus.insert(p_player, PlayerFocus());
		if (first) {
			_mark_player_focus(_alive(focused) ? focused.id : INVALID_NODE); // the page now has more than one player
		}
	}
	PlayerFocus &pf = player_focus[p_player];
	if (pf.device >= 0) {
		device_players.erase(pf.device);
	}
	pf.device = p_device < 0 ? -1 : p_device;
	if (p_device >= 0) {
		// A pad is one player's: whoever held it before loses it.
		if (const int *owner = device_players.getptr(p_device)) {
			if (*owner != p_player) {
				if (PlayerFocus *other = player_focus.getptr(*owner)) {
					other->device = -1;
				}
			}
		}
		device_players[p_device] = p_player;
	}
	_nav_reset();
	prompts_seen_version = UINT64_MAX; // a prompt for this player shows this pad's buttons
	queue_update();
}

int HtmlView::get_player_device(int p_player) const {
	const PlayerFocus *pf = player_focus.getptr(p_player);
	return pf ? pf->device : -1;
}

int HtmlView::get_device_player(int p_device) const {
	const int *p = device_players.getptr(p_device);
	return p ? *p : 0;
}

PackedInt32Array HtmlView::get_players() const {
	PackedInt32Array out;
	for (int q = 1; q < MAX_PLAYERS; q++) {
		if (player_focus.has(q)) {
			out.push_back(q);
		}
	}
	return out;
}

void HtmlView::clear_players() {
	ERR_FAIL_COND_MSG(active_player != 0, "clear_players() cannot run from a handler of another player's input.");
	if (player_focus.is_empty()) {
		return;
	}
	LocalVector<int> ids;
	for (const KeyValue<int, PlayerFocus> &kv : player_focus) {
		ids.push_back(kv.key);
	}
	for (int q : ids) {
		PlayerScope scope(*this, q);
		_set_focus(INVALID_NODE, false);
		_hold_cancel(false);
	}
	const NodeId mine = _alive(focused) ? focused.id : INVALID_NODE;
	player_focus.clear();
	device_players.clear();
	if (mine != INVALID_NODE && dom.is_alive(mine) && dom.has_attribute(mine, players_focus_attr())) {
		dom.remove_attribute(mine, players_focus_attr());
	}
	prompts_seen_version = UINT64_MAX;
	queue_update();
}

Ref<HtmlElement> HtmlView::get_player_focused_element(int p_player) {
	ERR_FAIL_INDEX_V(p_player, MAX_PLAYERS, Ref<HtmlElement>());
	const NodeRef &r = _player_focus_ref(p_player);
	return _alive(r) ? get_element_handle(r.id) : Ref<HtmlElement>();
}

void HtmlView::set_player_focus(int p_player, const Ref<HtmlElement> &p_element) {
	ERR_FAIL_INDEX(p_player, MAX_PLAYERS);
	PlayerScope scope(*this, p_player);
	if (p_element.is_null()) {
		_set_focus(INVALID_NODE, false);
		return;
	}
	ERR_FAIL_COND_MSG(!p_element->is_valid(), "set_player_focus(): the element is not valid.");
	_focus_node(p_element->get_node(), true, true);
}

bool HtmlView::move_focus_for_player(Direction p_direction, int p_player) {
	ERR_FAIL_INDEX_V(p_player, MAX_PLAYERS, false);
	PlayerScope scope(*this, p_player);
	return navigate_spatial(p_direction);
}

bool HtmlView::focus_next_for_player(bool p_backward, int p_player) {
	ERR_FAIL_INDEX_V(p_player, MAX_PLAYERS, false);
	PlayerScope scope(*this, p_player);
	return navigate_tab(p_backward);
}

// ---------------------------------------------------------------------------------------------------------------------
// Input

// The player an input event belongs to: a pad button or stick of a pad that was given to a player, else the first player.
int HtmlView::_player_of_event(const Ref<InputEvent> &p_event) const {
	if (device_players.is_empty() || p_event.is_null()) {
		return 0;
	}
	const InputEvent *raw = p_event.ptr();
	if (!Object::cast_to<InputEventJoypadButton>(raw) && !Object::cast_to<InputEventJoypadMotion>(raw)) {
		return 0;
	}
	const int *p = device_players.getptr(p_event->get_device());
	return p ? *p : 0;
}

// One input event of a player's pad: its actions (data-shortcut, hold-action, the page's own `action` handlers), then the navigation.
bool HtmlView::_player_input(int p_player, const Ref<InputEvent> &p_event) {
	if (view_inert || p_event.is_null()) {
		return false;
	}
	pool_dirty |= POOL_INPUT;
	PlayerScope scope(*this, p_player);
	if (_route_input_actions(p_event)) {
		return true;
	}
	return _handle_nav_action(p_event);
}

bool HtmlView::press_action_for_player(const StringName &p_action, bool p_pressed, int p_player) {
	ERR_FAIL_INDEX_V(p_player, MAX_PLAYERS, false);
	Ref<InputEventAction> ev;
	ev.instantiate();
	ev->set_action(p_action);
	ev->set_pressed(p_pressed);
	ev->set_strength(p_pressed ? 1.0f : 0.0f);
	if (p_player == 0) {
		gui_input(ev);
		return true;
	}
	return _player_input(p_player, ev);
}

// A held direction repeats and a hold-to-confirm runs for the players that have one.
void HtmlView::_players_tick(double p_delta) {
	if (player_focus.is_empty()) {
		return;
	}
	LocalVector<int> ids;
	for (const KeyValue<int, PlayerFocus> &kv : player_focus) {
		if (kv.value.nav_held || kv.value.hold.active) {
			ids.push_back(kv.key);
		}
	}
	for (int q : ids) {
		if (!player_focus.has(q)) {
			continue;
		}
		PlayerScope scope(*this, q);
		_nav_repeat_tick(p_delta);
		_hold_tick(p_delta);
	}
}

// A player whose focused element went inert (a dialog opened) loses the focus, as the first player does.
void HtmlView::_players_sync_scopes() {
	if (player_focus.is_empty()) {
		return;
	}
	for (int q = 0; q < MAX_PLAYERS; q++) {
		if (q == active_player || (q != 0 && !player_focus.has(q))) {
			continue;
		}
		const NodeRef &r = _player_focus_ref(q);
		if (_alive(r) && _is_inert(r.id)) {
			PlayerScope scope(*this, q);
			_set_focus(INVALID_NODE, false);
		}
	}
}

// An element left the document: no player keeps it.
void HtmlView::_players_node_removed(NodeId p_node) {
	for (KeyValue<int, PlayerFocus> &kv : player_focus) {
		PlayerFocus &pf = kv.value;
		if (_alive(pf.focused) && pf.focused.id == p_node) {
			pf.focused = NodeRef();
		}
		if (_alive(pf.remembered_focus) && pf.remembered_focus.id == p_node) {
			pf.remembered_focus = NodeRef();
		}
		if (pf.hold.active && _alive(pf.hold.node) && pf.hold.node.id == p_node) {
			pf.hold = Hold();
		}
	}
}
