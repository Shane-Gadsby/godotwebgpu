/**************************************************************************/
/*  test_utils.cpp                                                        */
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

#include "tests/test_utils.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"

#ifdef UNIX_ENABLED
#include <signal.h>

#include <cerrno>
#endif

String TestUtils::get_data_path(const String &p_file) {
	String data_path = "../tests/data";
	return get_executable_dir().path_join(data_path.path_join(p_file));
}

String TestUtils::get_executable_dir() {
	return OS::get_singleton()->get_executable_path().get_base_dir();
}

// Fork: one folder per test process (godot_test/<pid>), see prepare_process_folders().
String TestUtils::get_temp_path(const String &p_suffix) {
	const String temp_base = OS::get_singleton()->get_cache_path().path_join("godot_test").path_join(itos(OS::get_singleton()->get_process_id()));
	DirAccess::make_dir_recursive_absolute(temp_base); // Ensure the directory exists.
	return temp_base.path_join(p_suffix);
}

// Fork: the project name decides user://, so this gives each test process its own.
String TestUtils::get_process_app_name() {
	return "godot_test_" + itos(OS::get_singleton()->get_process_id());
}

static bool _process_is_gone(int64_t p_pid) {
#ifdef UNIX_ENABLED
	return p_pid > 0 && kill((pid_t)p_pid, 0) == -1 && errno == ESRCH;
#else
	return false; // Not known here: leave the folder alone.
#endif
}

// Removes the folders `<parent>/<prefix><pid>` of processes that no longer exist (a crashed run leaves its own behind).
static void _prune_dead_process_folders(const String &p_parent, const String &p_prefix) {
	Ref<DirAccess> da = DirAccess::open(p_parent);
	if (da.is_null()) {
		return;
	}
	Vector<String> stale;
	da->list_dir_begin();
	for (String name = da->get_next(); !name.is_empty(); name = da->get_next()) {
		if (!da->current_is_dir() || !name.begins_with(p_prefix)) {
			continue;
		}
		const String pid = name.trim_prefix(p_prefix);
		if (pid.is_valid_int() && _process_is_gone(pid.to_int())) {
			stale.push_back(name);
		}
	}
	da->list_dir_end();
	for (const String &name : stale) {
		Ref<DirAccess> sub = DirAccess::open(p_parent.path_join(name));
		if (sub.is_valid()) {
			sub->erase_contents_recursive();
		}
		DirAccess::remove_absolute(p_parent.path_join(name));
	}
}

void TestUtils::prepare_process_folders() {
	ProjectSettings::get_singleton()->set_setting("application/config/name", get_process_app_name());
	_prune_dead_process_folders(OS::get_singleton()->get_cache_path().path_join("godot_test"), "");
	_prune_dead_process_folders(OS::get_singleton()->get_user_data_dir().get_base_dir(), "godot_test_");
}

void TestUtils::remove_process_folders() {
	const String temp = get_temp_path("");
	Ref<DirAccess> da = DirAccess::open(temp);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(temp);
	da = DirAccess::open(OS::get_singleton()->get_user_data_dir());
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(OS::get_singleton()->get_user_data_dir());
}

String &TestProjectSettingsInternalsAccessor::resource_path() {
	return ProjectSettings::get_singleton()->resource_path;
}
