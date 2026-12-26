/**************************************************************************/
/*  html_devtools_link.h                                                  */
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

// DevTools on a release export (board task 655, the release half): the game's end of the device link. A release template has no remote
// debugger (--remote-debug aborts, and its per-frame iteration is not compiled), so the game cannot reach the editor over the debugger's
// connection as a debug export does. This is a small connection of the module's own instead: the game connects OUT to the editor, over one
// WebSocket (a TCP stream underneath, on a native build and on the web alike), and carries the same messages as the debugger does
// (editor/cdp/game_devtools.h, encoded by view/html_devtools_codec.h) after the same pairing (view/html_devtools_pairing.h).
//
// Off unless the export was made with the export option html_ui/devtools/enable_in_release, which puts a token and the editor's address in
// the pack (res://.godot/html_ui_devtools.json). Without that file the game reads nothing more, opens no socket and polls nothing: the
// whole of it is one lookup of that file at start. The game never listens, serves one editor at a time, believes it only after it has proved
// it holds the token (a wrong proof closes the connection, and the fifth one stops the game from connecting again), and acts on nothing
// but the messages of the pairing and of DevTools. In the build it is the scons option html_ui_release_devtools (template_release, on a
// build that has modules/websocket), which defines HTML_UI_RELEASE_DEVTOOLS.

namespace HtmlUI {

void devtools_link_initialize();
void devtools_link_deinitialize();

} // namespace HtmlUI
