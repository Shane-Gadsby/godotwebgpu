/**************************************************************************/
/*  html_ui_bottom_docks.h                                                */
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

#include "editor/docks/editor_dock.h"

// The UI screen's Source view and its cascade (Styles, Computed, Layout, Changes, Events, Warnings, Animations, Design, Accessibility) are
// docks of Godot's bottom panel, beside Output and Debugger (task 733, part A5 of the editor redesign), so the main screen is the page and
// its tools. HtmlUIEditor builds what is inside each (the code editor, the tab container), so the text, its undo path and the panes are the
// screen's as before; the docks are what Godot's dock system places, floats, closes and remembers (Editor > Editor Layout): drag one to a side
// or to the bottom-left or right slot to see Source and Styles together, or float it onto a second monitor.
class HtmlUISourceDock : public EditorDock {
	GDCLASS(HtmlUISourceDock, EditorDock);

public:
	HtmlUISourceDock();
};

class HtmlUIStylesDock : public EditorDock {
	GDCLASS(HtmlUIStylesDock, EditorDock);

public:
	HtmlUIStylesDock();
};

#endif // TOOLS_ENABLED
