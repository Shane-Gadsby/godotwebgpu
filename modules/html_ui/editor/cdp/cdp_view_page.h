/**************************************************************************/
/*  cdp_view_page.h                                                       */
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

#include "cdp_page.h"
#include "cdp_screencast.h"
#include "cdp_server.h"
#include "cdp_tree_diff.h"

#include "core/templates/hash_map.h"

namespace HtmlUI {

// What every page DevTools attaches to has in common, whether it is the UI main screen's preview (html_ui_cdp.h) or a view of a running
// game (game_devtools.h): the sessions, the numbers the protocol names nodes by, what the clients were told of the tree, and emulation.
class CdpViewPage : public CdpPage {
protected:
	CdpServer server;
	uint32_t epoch = 1;
	CdpScreencaster screencaster;

	// The numbers the protocol names nodes by (CdpPage::node_to_id): one per node a client has been told of, kept through every reload that
	// can match the old tree to the new one.
	Vector<int64_t> id_by_node;
	Vector<uint32_t> id_generations; // The generation of the node each id was given to.
	HashMap<int64_t, NodeId> node_by_id;
	int64_t next_id = 1;
	void _forget_ids();

	// Whether a node id that was reused by another node is told apart by its generation. A page that lives on (a game's) needs it; the
	// preview's document is made again from the source on every change, and the match of the two trees says which node is which.
	virtual bool _ids_have_generations() const { return false; }
	// An id was asked for a node the clients were not told of, in a place another node had: the page tells them what changed first.
	virtual void _ids_stale() {}

	// What the clients know of the document, to tell a reload that changed attributes and text from one that changed the tree: ids stay
	// good across the first, so a client's selection and open nodes survive an edit.
	typedef CdpNodeSnapshot NodeSnapshot;
	Vector<NodeSnapshot> snapshot;
	bool snapshot_valid = false;
	void _take_snapshot(Vector<NodeSnapshot> &r_snapshot);
	void _send_changes(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const CdpTreeDiff *p_diff);
	void _send_structure(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const CdpTreeDiff &p_diff);

	// Emulation (the Emulation domain).
	struct ClientEmulation {
		uint32_t connection = 0;
		uint64_t serials[7] = {}; // When the client last changed each setting (EMULATED_*): the later one has a setting both ask for.
		CdpEmulation state;
	};
	Vector<ClientEmulation> emulations;
	uint64_t emulation_serial = 0;
	// What the preview had before a client touched a setting, to put back: the view's own preferences and its device pixel ratio.
	bool applied[7] = {};
	int baseline[7] = {};
	float baseline_ratio = 0;
	enum { EMULATED_SCHEME,
		EMULATED_MOTION,
		EMULATED_CONTRAST,
		EMULATED_FORCED,
		EMULATED_VISION,
		EMULATED_RATIO,
		EMULATED_SIZE,
		EMULATED_COUNT };
	static int64_t _emulated_value(const CdpEmulation &p_state, int p_setting);
	void _apply_emulation();
	void _drop_emulation(uint32_t p_connection); // The client left.
	virtual HtmlView *_emulated_view() { return get_view(); }
	virtual void _set_emulated_size(bool p_on, int p_width, int p_height) {}
	virtual void _emulation_asked() {} // A client asked for something.
	virtual void _emulation_applied() {}

public:
	virtual int64_t node_to_id(NodeId p_node) override;
	virtual bool id_to_node(int64_t p_id, NodeId &r_node) override;
	virtual uint32_t get_document_epoch() const override { return epoch; }
	virtual CdpScreencaster *get_screencaster() override { return &screencaster; }
	virtual CdpEmulation get_emulation(uint32_t p_connection) override;
	virtual void set_emulation(uint32_t p_connection, const CdpEmulation &p_emulation) override;
};

} // namespace HtmlUI
