/**************************************************************************/
/*  drv.cpp                                                               */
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

#include <thorvg.h>
#include <thorvg_lottie.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
static std::string rd(const char *p) {
	FILE *f = fopen(p, "rb");
	if (!f) {
		return "";
	}
	std::string s;
	char b[65536];
	size_t n;
	while ((n = fread(b, 1, sizeof b, f)) > 0) {
		s.append(b, n);
	}
	fclose(f);
	return s;
}
// mode: 0 load only; 1 load+render; 2 render, resize, render; 3 render + theme json; 4 load with no canvas, frames only; 5 tween
int main(int argc, char **argv) {
	tvg::Initializer::init(getenv("THREADS") ? atoi(getenv("THREADS")) : 0);
	int mode = atoi(argv[1]);
	std::string data = rd(argv[2]);
	if (getenv("CUT")) {
		data.resize(atoi(getenv("CUT")));
	}
	if (getenv("BREAK")) {
		data[atoi(getenv("BREAK"))] = '#';
	}
	std::string theme = argc > 3 ? rd(argv[3]) : "";
	auto *anim = tvg::LottieAnimation::gen();
	if (getenv("RESOLVER")) {
		anim->picture()->resolver([](tvg::Paint *p, const char *src, void *) -> bool { return p && src && p->type() == tvg::Type::Text && false; }, nullptr);
	}
	auto r = anim->picture()->load(data.data(), (uint32_t)data.size(), "lottie+json", nullptr, true);
	printf("load %d\n", (int)r);
	if (r == tvg::Result::Success && mode > 0) {
		float w, h;
		anim->picture()->size(&w, &h);
		std::vector<uint32_t> buf(512 * 512);
		tvg::SwCanvas *canvas = nullptr;
		int sizes = mode == 2 ? 2 : 1;
		for (int s = 0; s < sizes; s++) {
			int sz = 128 + 64 * s;
			if (mode != 4) {
				if (canvas) {
					canvas->remove();
					delete canvas;
				}
				canvas = tvg::SwCanvas::gen();
				canvas->target(buf.data(), sz, sz, sz, tvg::ColorSpace::ABGR8888S);
				anim->picture()->size(sz, sz);
				canvas->add(anim->picture());
			}
			for (int f = 0; f < 10; f++) {
				if (mode == 5) {
					anim->tween(f, f + 1, 0.5f);
				} else {
					anim->frame(anim->totalFrame() * f / 10);
				}
				if (mode == 3 && f == 3 && !theme.empty()) {
					auto id = anim->gen(theme.c_str());
					printf("slot %u apply %d\n", id, (int)anim->apply(id));
				}
				if (canvas) {
					canvas->update();
					canvas->draw(true);
					canvas->sync();
				}
			}
		}
		if (canvas) {
			canvas->remove();
			delete canvas;
		}
		delete anim;
	} else {
		delete anim;
	}
	tvg::Initializer::term();
	return 0;
}
