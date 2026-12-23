/**************************************************************************/
/*  test_editor_log.cpp                                                   */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_editor_log)

#ifdef TOOLS_ENABLED

#include "editor/editor_log.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_tools.h"

namespace TestEditorLog {

// A message printed before the editor theme is loaded has no icon: the log adds none, and prints no error of its own about it.
TEST_CASE("[SceneTree][Editor][EditorLog] an error or warning printed before the theme has icons adds no image and prints no second error") {
	EditorLog *log = memnew(EditorLog);
	SceneTree::get_singleton()->get_root()->add_child(log);

	ErrorDetector detector;
	log->add_message("a warning from before the theme", EditorLog::MSG_TYPE_WARNING);
	log->add_message("an error from before the theme", EditorLog::MSG_TYPE_ERROR);
	CHECK_FALSE(detector.has_error);

	SceneTree::get_singleton()->get_root()->remove_child(log);
	memdelete(log);
}

} // namespace TestEditorLog

#endif // TOOLS_ENABLED
