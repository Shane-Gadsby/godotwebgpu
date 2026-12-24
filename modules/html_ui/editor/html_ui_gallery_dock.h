/**************************************************************************/
/*  html_ui_gallery_dock.h                                                */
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

#include "core/input/input_event.h"
#include "core/io/image.h"
#include "editor/docks/editor_dock.h"

class AcceptDialog;
class Button;
class CheckBox;
class HFlowContainer;
class HtmlUIGallery;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;
class ScrollContainer;
class TextureRect;

// The gallery of the UI screen (task 656): a dock of the bottom panel that draws every page of a folder (the kit's screens, components with
// their sample page) as a grid of small pictures, one per cell: a page in a state (rest, hover, focus, pressed, disabled, pad focus), a
// look, a colour scheme and a text scale. It is a front for HtmlUIGallery (editor/html_ui_gallery.h): the pictures here are the ones the
// gallery test holds, so a cell that differs from its golden says so, and one that is right can be written as the new golden. Opened from
// the command palette ("Open HTML Gallery Dock"); nothing is read or drawn until it is.
class HtmlUIGalleryDock : public EditorDock {
	GDCLASS(HtmlUIGalleryDock, EditorDock);

	struct Tile {
		Dictionary cell;
		Ref<Image> image;
		TextureRect *picture = nullptr;
		Label *caption = nullptr;
		String verdict; // "", "same", "differs", "new"
	};

	HtmlUIGallery *gallery = nullptr;
	LineEdit *root_edit = nullptr;
	LineEdit *golden_edit = nullptr;
	OptionButton *page_pick = nullptr;
	MenuButton *states_menu = nullptr;
	OptionButton *style_pick = nullptr;
	OptionButton *variant_pick = nullptr;
	OptionButton *scheme_pick = nullptr;
	OptionButton *scale_pick = nullptr;
	CheckBox *compare_check = nullptr;
	Button *draw_button = nullptr;
	Button *write_button = nullptr;
	Label *status = nullptr;
	ScrollContainer *scroll = nullptr;
	HFlowContainer *grid = nullptr;
	AcceptDialog *zoom_dialog = nullptr;
	TextureRect *zoom_picture = nullptr;

	Vector<Tile> tiles;
	HashMap<String, int> tile_of; // cell id -> index in tiles
	bool scanned = false;

	static HtmlUIGalleryDock *singleton;

	void _scan();
	void _fill_pick_lists();
	void _draw();
	void _stop();
	void _clear_tiles();
	void _on_cell_rendered(const Dictionary &p_cell, const Ref<Image> &p_image);
	void _on_cell_failed(const Dictionary &p_cell, const String &p_message);
	void _on_queue_finished(int p_rendered);
	void _write_goldens();
	void _tile_input(const Ref<InputEvent> &p_event, int p_index);
	void _update_status(const String &p_text);
	Dictionary _options() const;
	void _remember();

protected:
	void _notification(int p_what);

public:
	// What the pick lists hold, for a test with no pointer: the options of the cells the grid would draw.
	Dictionary get_options() const { return _options(); }
	int get_tile_count() const { return tiles.size(); }
	HtmlUIGallery *get_gallery() const { return gallery; }
	void scan_now() { _scan(); }
	void draw_now() { _draw(); }
	void set_root(const String &p_root);

	static void install();

	HtmlUIGalleryDock();
	~HtmlUIGalleryDock();
};

#endif // TOOLS_ENABLED
