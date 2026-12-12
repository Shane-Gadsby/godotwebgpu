/**************************************************************************/
/*  named_color_source.cpp                                                */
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

#include "named_color_source.h"

#include "core/object/class_db.h"

String NamedColorSource::get_title() const {
	String title;
	if (GDVIRTUAL_CALL(_get_title, title) && !title.is_empty()) {
		return title;
	}
	return ETR("Named Colors");
}

TypedArray<Dictionary> NamedColorSource::get_groups() const {
	TypedArray<Dictionary> groups;
	GDVIRTUAL_CALL(_get_groups, groups);
	return groups;
}

void NamedColorSource::perform_action(const Dictionary &p_entry, const String &p_action) {
	GDVIRTUAL_CALL(_perform_action, p_entry, p_action);
}

void NamedColorSource::notify_changed() {
	emit_signal(SNAME("changed"));
}

void NamedColorSource::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_title"), &NamedColorSource::get_title);
	ClassDB::bind_method(D_METHOD("get_groups"), &NamedColorSource::get_groups);
	ClassDB::bind_method(D_METHOD("perform_action", "entry", "action"), &NamedColorSource::perform_action);
	ClassDB::bind_method(D_METHOD("notify_changed"), &NamedColorSource::notify_changed);

	GDVIRTUAL_BIND(_get_title);
	GDVIRTUAL_BIND(_get_groups);
	GDVIRTUAL_BIND(_perform_action, "entry", "action");

	ADD_SIGNAL(MethodInfo("changed"));
}
