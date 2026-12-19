/**************************************************************************/
/*  cdp_page.h                                                            */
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

#include "../../dom/html_dom.h"
#include "../source_edit.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"

class HtmlView;

// The page a DevTools client is attached to, as the protocol's domains see it. The UI main screen implements it (html_ui_cdp.h); the
// domains know nothing else about the editor. Every method runs on the main thread, from the screen's own poll.

namespace HtmlUI {

// One style sheet of the page, as the editor has it: the text of the file (or of the <style> element) the screen would patch.
struct CdpSheet {
	enum Kind {
		SHEET_FILE, // A linked .css file.
		SHEET_STYLE, // The content of a <style> element of the page.
		SHEET_USER_AGENT, // The engine's own sheet: shown, never edited.
	};
	Kind kind = SHEET_FILE;
	String key; // Stable while the sheet is the same sheet: "file:<path>", "style:<page>:<n>", "ua".
	String file; // Where the text is: the .css file, or the page for a <style> element.
	int style_index = -1; // Which <style> element of the page.
	String text; // The sheet's own text.
	int base = 0; // Where `text` starts in `file` (a <style> element's content).
	int start_line = 0; // The same as a position in `file`, in the protocol's units.
	int start_column = 0;
	NodeId owner = INVALID_NODE; // The <style> element in the preview.
	bool editable = true;
};

// Edits of one file, all against the text the file has now.
struct CdpFileEdit {
	String file;
	Vector<SourceEdit> edits;
};

// A change of one attribute of an element, for CdpDomEdit.
struct CdpAttributeChange {
	String name; // Lower case.
	String value;
	bool remove = false;
};

// An edit of the page's DOM from the Elements panel, which the screen turns into a patch of the page's source text.
struct CdpDomEdit {
	enum Kind {
		SET_ATTRIBUTES, // Sets (and removes) the attributes listed; p_name, when given, is the attribute they replace (setAttributesAsText).
		SET_TEXT, // The value of a text or comment node.
		RENAME, // The tag name of an element.
		SET_OUTER_HTML, // Replaces an element with markup.
		REMOVE, // An element, text or comment.
		MOVE, // An element to another place, with the same content.
		COPY, // A copy of an element at another place.
	};
	Kind kind = SET_ATTRIBUTES;
	NodeId node = INVALID_NODE;
	NodeId target = INVALID_NODE; // MOVE, COPY: the element it goes into.
	NodeId before = INVALID_NODE; // MOVE, COPY: the child of the target it goes before; none puts it last.
	String name; // SET_ATTRIBUTES: the attribute replaced, or none. RENAME: the new tag name.
	String text; // SET_TEXT: the value. SET_OUTER_HTML: the markup.
	Vector<CdpAttributeChange> attributes; // SET_ATTRIBUTES.
};

class CdpPage {
public:
	virtual ~CdpPage() {}

	// The number the protocol knows a node of the page by, made when it is first asked for, and the node a number names (false for a number
	// that was never given, or whose node is gone).
	virtual int64_t node_to_id(NodeId p_node) = 0;
	virtual bool id_to_node(int64_t p_id, NodeId &r_node) = 0;

	// The preview's view, or nullptr when no page is open.
	virtual HtmlView *get_view() = 0;
	// How many times the document has been replaced; a node id from another document is no node.
	virtual uint32_t get_document_epoch() const = 0;
	virtual String get_page_url() const = 0;
	virtual String get_page_title() const = 0;

	// The text of the element as written in the page's source file (its whole span), or empty when it is not in the file (an element
	// the parser made, a text node).
	virtual String get_source_outer_html(NodeId p_node) = 0;

	// The text a file has for the screen's panes now: the page's, a style sheet's (an unsaved script editor buffer included).
	virtual String get_file_text(const String &p_file) = 0;

	// The element the main screen has selected, or INVALID_NODE.
	virtual NodeId get_selected_node() = 0;
	// Selects the element on the main screen as a click on it does: the Source view, the Styles pane and the overlay follow.
	virtual void select_node(NodeId p_node) = 0;
	// The overlay's highlight (the lighter hover one); INVALID_NODE or hide_highlight() takes it away.
	virtual void highlight_node(NodeId p_node) = 0;
	virtual void hide_highlight() = 0;
	// The preview's pick mode: the next click on the page selects the element under it.
	virtual void set_inspect_mode(bool p_on) = 0;

	// ---- Styles (the CSS domain) ----

	// The style sheets the page uses, in the order the cascade reads them, and the engine's own last.
	virtual void get_sheets(Vector<CdpSheet> &r_sheets) = 0;
	// What the Styles pane lists for the element (StyleModel::build_sections): its own rules first, then one section per ancestor.
	virtual Array get_style_sections(NodeId p_node) = 0;
	// The element's style attribute in the page's source: false when the element is not one the source has. r_has is false when it has no
	// such attribute.
	virtual bool get_inline_style(NodeId p_node, String &r_value, bool &r_has) = 0;
	// The edit of the page's source that gives the element the style attribute value (none: the attribute goes).
	virtual bool make_inline_style_edit(NodeId p_node, const String &p_value, CdpFileEdit &r_edit, String &r_error) = 0;
	// Writes the edits as the main screen's own edits are written: patched into the files' text, one step of the editor's undo, the
	// Source view, the panes and the preview following. p_origin is the connection that asked, which is not told its own change again.
	// Returns an error message, empty when it worked.
	virtual String apply_file_edits(const Vector<CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) = 0;

	// ---- DOM editing ----

	// Applies the edit as a patch of the page's source: one step of the editor's undo, the Source view, the panes and the preview following.
	// Returns an error message, empty when it worked. r_result is the element the edit made, moved or renamed (INVALID_NODE for the others),
	// as a node of the page after the edit.
	virtual String apply_dom_edit(const CdpDomEdit &p_edit, NodeId &r_result) = 0;
	// Undoes (redoes) the last change a client made, and only that: false with a message when the editor's history has moved on since.
	virtual String undo_dom_edit(bool p_redo) = 0;
	// The sheet the screen adds a new rule to for the selected element.
	virtual bool get_new_rule_sheet(String &r_key) = 0;
	// The pointer states the Styles pane's :hov toggles force on the element.
	virtual void force_pseudo_state(NodeId p_node, bool p_hover, bool p_active, bool p_focus) = 0;

	// A client left (or was dropped): the page may undo what that client asked for.
	virtual void session_closed(int p_sessions_left) = 0;
};

} // namespace HtmlUI
