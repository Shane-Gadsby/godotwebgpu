/**************************************************************************/
/*  html_ui_element_inspector.h                                           */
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

#ifdef TOOLS_ENABLED

#include "../view/html_component_props.h"

#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "editor/inspector/editor_inspector.h"

// The element selected on the UI screen, shown in Godot's own Inspector the way a selected node is (task 731, part A3 of the editor
// redesign): its id and classes, its text, the styles a beginner reaches for (Text, Box, Layout, Look) in plain words with the editor
// that suits each (a colour picker, a number with its unit, a dropdown), and every other attribute as the raw list. Nothing here writes a
// file: an edit is handed to HtmlUIElementHost, which is the UI screen, and the screen writes the page source through the same undo
// step as every other edit it makes (one step per change, outside changes merged as before).

// What the screen offers the Inspector. HtmlUIEditor implements it; a test can too.
class HtmlUIElementHost {
public:
	virtual ~HtmlUIElementHost() {}
	// The selected element's index in the source tree, -1 when none.
	virtual int element_node() const = 0;
	// "div#hero.big", the title of the Inspector.
	virtual String element_label() const = 0;
	virtual PackedStringArray element_attribute_names() const = 0;
	// When the element is a component with a script: the script's exported variables, which the Inspector shows as it shows a node's
	// exports and writes back as the element's attributes (task 636). Empty otherwise.
	virtual Vector<HtmlUI::ComponentExport> element_component_exports() const { return Vector<HtmlUI::ComponentExport>(); }
	virtual String element_attribute(const String &p_name) const = 0;
	// Whether the element holds only text (and so has a text to edit), and that text.
	virtual bool element_own_text(String &r_text) const = 0;
	// What the element's own style attribute says for a property; r_set tells whether it says anything.
	virtual String element_style_inline(const String &p_property, bool &r_set) const = 0;
	// The computed value of every property the page's engine reports, as HtmlView.get_computed_styles().
	virtual Dictionary element_computed_styles() const = 0;
	// One undo step each, named p_action.
	virtual void element_set_attribute(const String &p_name, const String &p_value, const String &p_action) = 0;
	virtual void element_remove_attribute(const String &p_name, const String &p_action) = 0;
	virtual void element_set_text(const String &p_text, const String &p_action) = 0;
	// Writes the declaration into the element's style attribute (an empty value takes the declaration out).
	virtual void element_set_style(const String &p_property, const String &p_value, const String &p_action) = 0;
};

// The object the Inspector edits. Its properties are made from what the host says about the selected element, and a set goes back to the
// host, so the page source stays the only truth.
class HtmlUIElementProperties : public Object {
	GDCLASS(HtmlUIElementProperties, Object);

public:
	enum Kind {
		KIND_TEXT, // One line, written when Enter is pressed or the field is left.
		KIND_LENGTH, // A number and its unit, or auto, or any other text.
		KIND_COLOR, // A colour picker and the CSS text of the colour.
		KIND_ENUM, // A dropdown of the words the property takes.
		KIND_NUMBER, // A plain number with a range.
		KIND_ATTRIBUTE, // A raw attribute: its text and a button that takes it away.
		KIND_ADD_ATTRIBUTE, // The row that adds a raw attribute.
	};

	// A property of the Text, Box, Layout and Look groups.
	struct StyleSpec {
		const char *path; // "text/font_size": the group, then the property.
		const char *label; // The words the Inspector shows.
		const char *read; // The computed property it shows when the element's style attribute says nothing.
		const char *write; // The property of the style attribute it writes.
		Kind kind;
		const char *options; // KIND_ENUM: the words, comma separated. KIND_NUMBER: "min,max,step".
	};

private:
	HtmlUIElementHost *host = nullptr;
	String signature;
	mutable Dictionary computed;
	mutable bool computed_valid = false;
	HashMap<String, ObjectID> editors; // Property path -> the Inspector's editor of it, to focus one.
	mutable Vector<HtmlUI::ComponentExport> exports; // The component's exported variables, read when the selection or page changes.
	mutable bool exports_valid = false;
	const Vector<HtmlUI::ComponentExport> &_get_exports() const;
	const HtmlUI::ComponentExport *_find_export(const String &p_path) const;
	String _export_attribute(const HtmlUI::ComponentExport &p_export) const;
	String pending_focus;

	static const StyleSpec *_find_style(const String &p_path);
	static bool _is_group_path(const String &p_path, const char *p_group);
	String _style_value(const StyleSpec &p_spec) const;

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	// The Inspector sets properties itself when this is true and would add its own undo step: the screen's step is the only one.
	bool _dont_undo_redo() { return true; }
	// Nothing here has a script or metadata: the rows are the element's.
	bool _hide_script_from_inspector() { return true; }
	bool _hide_metadata_from_inspector() { return true; }
	String _get_editor_name() const;

public:
	static const StyleSpec *style_specs(int &r_count);

	void set_host(HtmlUIElementHost *p_host) { host = p_host; }
	// The selection or the page changed: the values are read again, and the Inspector rebuilds its rows when the rows themselves changed.
	void refresh();
	bool has_element() const;
	// The words the Inspector shows for a property path, and the kind of editor it gets ("" for a path this object does not have).
	String get_label_of(const String &p_path) const;
	bool get_kind_of(const String &p_path, Kind &r_kind, String &r_options) const;
	// The paths of the properties now, in order.
	PackedStringArray get_property_paths() const;

	void add_attribute(const String &p_name, const String &p_value);
	void remove_attribute(const String &p_name);

	// Opens or shuts a group of rows ("raw_attributes"), as clicking its heading does.
	void open_section(const String &p_section, bool p_open);

	// The Inspector's editor of a path (made when the Inspector builds its rows).
	void register_editor(const String &p_path, Object *p_editor);
	// Puts the caret in the field of a property: now when the Inspector has it, else as soon as the Inspector makes it.
	void focus_property(const String &p_path);
	bool take_pending_focus(const String &p_path);

	HtmlUIElementProperties();
};

class HtmlUIElementInspectorPlugin : public EditorInspectorPlugin {
	GDCLASS(HtmlUIElementInspectorPlugin, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

#endif // TOOLS_ENABLED
