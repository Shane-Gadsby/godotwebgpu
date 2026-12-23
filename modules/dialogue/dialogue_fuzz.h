/**************************************************************************/
/*  dialogue_fuzz.h                                                       */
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

#include "dialogue_resource.h"

#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"

// A playthrough fuzzer for conversations (task 762). It plays a `.talk` file headless, many times, from every entry point (`start`
// and every pool, or the nodes it is given), with made-up state: each variable the file reads gets a value from what the file
// compares it with (the number it is tested against, one more and one less, a string it is compared to, true, false, nothing), and the
// choices are picked at random, leaning to the ones taken least so far. It runs the real DialogueRunner, so what it finds is what a
// player could meet. `do` is not run and an expression that calls into the game is answered at random, since a tool has no game.
//
// It says which lines and choices were never reached, which conditions were never true (or never false), where the conversation came
// to a dead end or kept going without a way out, and every runtime error, each with file:line:column. A run is seeded, so the same seed
// on the same file gives the same report (except for expressions that call `randi()`).
class DialogueFuzzer : public RefCounted {
	GDCLASS(DialogueFuzzer, RefCounted);

public:
	struct Finding {
		String file;
		int line = 0;
		int column = 0;
		String severity; // "error", "warning" or "info"
		String code;
		String message;
		int count = 1; // how many times the fuzzer met it
	};

private:
	int runs = 200;
	int64_t seed = 1;
	int max_steps = 400;
	PackedStringArray entries;

	Vector<Finding> findings;
	Dictionary coverage;
	Dictionary report;
	String text;

protected:
	static void _bind_methods();

public:
	static const int MIN_CONDITION_SAMPLES = 8;

	void set_runs(int p_runs) { runs = CLAMP(p_runs, 1, 100000); }
	int get_runs() const { return runs; }
	void set_seed(int64_t p_seed) { seed = p_seed; }
	int64_t get_seed() const { return seed; }
	void set_max_steps(int p_steps) { max_steps = CLAMP(p_steps, 10, 100000); }
	int get_max_steps() const { return max_steps; }
	void set_entries(const PackedStringArray &p_entries) { entries = p_entries; }
	PackedStringArray get_entries() const { return entries; }

	// Fuzzes p_resources (each a DialogueResource, as it is now, saved or not). Other files a jump leads to are read from disk.
	Dictionary fuzz(const Array &p_resources);
	Dictionary fuzz_files(const PackedStringArray &p_paths);

	Array get_findings() const;
	const Vector<Finding> &get_finding_list() const { return findings; }
	Dictionary get_coverage() const { return coverage; }
	Dictionary get_report() const { return report; }
	String get_text(bool p_include_info = true) const;
	// The findings as the checker's Problems list shows them, severity "info" only when asked.
	String format_findings(bool p_include_info) const;
};
