/**************************************************************************/
/*  uid_change_dialog.h                                                   */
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

#include "scene/gui/dialogs.h"

class ItemList;
class Label;

// Asks whether to update the scripts, scenes and resources that still name the old UID of a file whose UID changed.
class UIDChangeDialog : public ConfirmationDialog {
	GDCLASS(UIDChangeDialog, ConfirmationDialog);

	HashMap<String, String> changes; // Old UID to new, as text ("uid://...").
	Vector<String> users;
	Label *message = nullptr;
	ItemList *file_list = nullptr;

	virtual void ok_pressed() override;

public:
	// The project's text files, and project.godot, that name one of the old UIDs.
	static Vector<String> find_users(const HashMap<String, String> &p_changes);
	// p_text with every old UID replaced. A longer UID that starts with an old one is another UID.
	static String replace_uids(const String &p_text, const HashMap<String, String> &p_changes);

	void ask(const HashMap<String, String> &p_changes, const String &p_list, const Vector<String> &p_users);

	UIDChangeDialog();
};
