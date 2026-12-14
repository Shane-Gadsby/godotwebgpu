/**************************************************************************/
/*  named_color_source.h                                                  */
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

#include "core/object/ref_counted.h"
#include "core/object/script_language.h"
#include "core/variant/typed_array.h"

// A list of named colours a ColorPicker offers next to its swatches (a stylesheet's colour variables, a project's palette
// names, a game's team colours). The picker asks for the groups whenever it is shown and whenever `changed` is emitted.
//
// A group is `{ "title": String, "colors": Array }`, an entry of `colors` is
// `{ "name": String, "color": Color, "label": String (optional, shown instead of the name), "tooltip": String (optional), "actions": PackedStringArray (optional), "metadata": Variant (optional) }`.
class NamedColorSource : public RefCounted {
	GDCLASS(NamedColorSource, RefCounted);

protected:
	static void _bind_methods();

	GDVIRTUAL0RC(String, _get_title)
	GDVIRTUAL0RC(TypedArray<Dictionary>, _get_groups)
	GDVIRTUAL2(_perform_action, Dictionary, String)

public:
	// The heading of the picker's section for this source.
	virtual String get_title() const;
	// What the source offers now. Called on the main thread.
	virtual TypedArray<Dictionary> get_groups() const;
	// A context menu action of an entry (one of its `actions`) was chosen.
	virtual void perform_action(const Dictionary &p_entry, const String &p_action);
	// Tells every picker showing this source to ask again.
	void notify_changed();
};
