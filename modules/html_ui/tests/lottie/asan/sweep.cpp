/**************************************************************************/
/*  sweep.cpp                                                             */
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

#include <sanitizer/lsan_interface.h>
#include <thorvg.h>
#include <thorvg_lottie.h>

#include <cstdio>
#include <cstdlib>
#include <string>
static std::string rd(const char *p) {
	FILE *f = fopen(p, "rb");
	std::string s;
	char b[65536];
	size_t n;
	while ((n = fread(b, 1, sizeof b, f)) > 0) {
		s.append(b, n);
	}
	fclose(f);
	return s;
}
int main(int argc, char **argv) {
	setvbuf(stdout, nullptr, _IONBF, 0);
	tvg::Initializer::init(0);
	std::string good = rd(argv[1]);
	const char *reps = argc > 2 ? argv[2] : "#";
	// Every stride-th position, and of those only shard k of n (`sweep file reps stride k n`): a big sample is sampled, a long run is split.
	const size_t stride = argc > 3 ? strtoul(argv[3], nullptr, 10) : 1;
	const size_t shard = argc > 5 ? strtoul(argv[4], nullptr, 10) : 0;
	const size_t shards = argc > 5 ? strtoul(argv[5], nullptr, 10) : 1;
	size_t tried = 0;
	char try_name[64];
	snprintf(try_name, sizeof try_name, "try_%zu.txt", shard);
	for (int kind = 0; kind < 2; kind++) {
		for (const char *rp = reps; *rp; rp++) {
			if (kind == 0 && rp != reps) {
				break;
			}
			for (size_t pos = 1; pos < good.size(); pos += stride) {
				if (((pos - 1) / stride) % shards != shard) {
					continue;
				}
				tried++;
				std::string d = good;
				{
					FILE *t = fopen(try_name, "w");
					fprintf(t, "%s %zu %c\n", kind ? "break" : "cut", pos, *rp);
					fclose(t);
				}
				if (kind == 0) {
					d.resize(pos);
				} else {
					d[pos] = *rp;
				}
				auto *a = tvg::LottieAnimation::gen();
				if (a->picture()->load(d.data(), (uint32_t)d.size(), "lottie+json", nullptr, true) == tvg::Result::Success) {
					a->frame(1);
				}
				delete a;
				if (__lsan_do_recoverable_leak_check()) {
					printf("HIT kind=%s pos=%zu rep=%c context=[%s]\n", kind ? "break" : "cut", pos, *rp, good.substr(pos > 40 ? pos - 40 : 0, 80).c_str());
					tvg::Initializer::term();
					return 3;
				}
			}
		}
	}
	printf("no leak over %zu cases (stride %zu, shard %zu of %zu)\n", tried, stride, shard, shards);
	tvg::Initializer::term();
	return 0;
}
