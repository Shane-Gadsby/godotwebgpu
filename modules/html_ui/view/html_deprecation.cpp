/**************************************************************************/
/*  html_deprecation.cpp                                                  */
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

#include "html_deprecation.h"

#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/variant/variant.h"

namespace {

Mutex deprecation_mutex;
HashSet<String> deprecation_warned;

struct RenamedSetting {
	const char *old_name;
	const char *new_name;
	bool seconds;
};
constexpr RenamedSetting renamed_settings[] = {
	{ "html_ui/input/pad_repeat_delay", "html_ui/input/gamepad_repeat_delay", true },
	{ "html_ui/input/pad_repeat_interval", "html_ui/input/gamepad_repeat_interval", true },
	{ "html_ui/drag/pad_repeat_delay", "html_ui/drag/gamepad_repeat_delay", true },
	{ "html_ui/drag/pad_repeat_interval", "html_ui/drag/gamepad_repeat_interval", true },
	{ "html_ui/text/glyph_cache_dir", "html_ui/text/glyph_cache_folder", false },
};

} // namespace

void HtmlUI::warn_deprecated(const char *p_old, const char *p_new) {
	{
		MutexLock lock(deprecation_mutex);
		if (deprecation_warned.has(p_old)) {
			return;
		}
		deprecation_warned.insert(p_old);
	}
	WARN_PRINT(vformat("%s is deprecated and will be removed in 2.0: use %s instead.", p_old, p_new));
}

void HtmlUI::reset_deprecation_warnings() {
	MutexLock lock(deprecation_mutex);
	deprecation_warned.clear();
}

uint32_t HtmlUI::find_renamed_settings() {
	const ProjectSettings *ps = ProjectSettings::get_singleton();
	uint32_t found = 0;
	uint32_t bit = 1;
	for (const RenamedSetting &renamed : renamed_settings) {
		if (ps->has_setting(renamed.old_name) && !ps->has_setting(renamed.new_name)) {
			found |= bit;
		}
		bit <<= 1;
	}
	return found;
}

void HtmlUI::apply_renamed_settings(uint32_t p_found) {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	uint32_t bit = 1;
	for (const RenamedSetting &renamed : renamed_settings) {
		if (p_found & bit) {
			const Variant value = ps->get_setting(renamed.old_name);
			ps->set_setting(renamed.new_name, renamed.seconds ? Variant(double(value) * 1000.0) : value);
			warn_deprecated(vformat("Project setting '%s'", renamed.old_name).utf8().get_data(), renamed.new_name);
		}
		bit <<= 1;
	}
}
