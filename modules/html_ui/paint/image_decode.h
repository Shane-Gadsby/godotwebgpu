/**************************************************************************/
/*  image_decode.h                                                        */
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

#include "core/io/image.h"
#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/resources/texture.h"

// Decoding the pictures of <img>, url() and the like off the main thread (task 393).
//
// html_ui_load_image() (paint/display_list_builder.h) answers synchronously: it decodes the file where it is called and caches the
// texture. In an ImageDecodeScope that is asynchronous (the view opens one for each update that is not a forced, synchronous one)
// a picture that is not cached is handed to a decode job instead, and the call answers IMAGE_PENDING with a null texture: neither
// "broken" (no alt text, no broken image icon) nor sized (an <img> takes the size its attributes or CSS give it, else 0x0, as a
// browser's does until the picture arrives). The job is
//   - a ResourceLoader threaded request when the path is an imported resource,
//   - else a WorkerThreadPool task that reads and decodes the file (or the bytes of a data: URL) into an Image,
//   - else, where there are no threads (a web export without thread support), a job the main thread decodes in small slices: tick()
//     decodes at least one a frame and stops for the frame when its time budget is spent.
// The texture is made on the main thread, by tick() (the views call it each frame), within the same budget, and goes into the
// image cache; each arrival is logged by its cache key, and a view that was waiting for the key lays out and paints again just what
// uses it (HtmlView::_images_arrived()). A synchronous request for a key whose job is still running waits for that job.
namespace HtmlUI {

enum ImageState : uint8_t {
	IMAGE_READY, // the texture is returned
	IMAGE_PENDING, // a decode job is running: null texture, not broken
	IMAGE_FAILED, // null texture: it does not load, or the gate refuses it
};

// While one is open on the main thread, html_ui_load_image() starts decode jobs instead of decoding in place. Not open: synchronous.
// p_waits (optional) collects the cache keys the update found pending, so the view knows what it is waiting for.
class ImageDecodeScope {
	bool previous_async;
	HashSet<String> *previous_waits;

public:
	ImageDecodeScope(bool p_async, HashSet<String> *p_waits = nullptr);
	~ImageDecodeScope();
	static bool is_async();
	static void note_pending(const String &p_key);
};

namespace ImageDecode {

// The cache key html_ui_load_image() uses for a url: the data: URL stripped, or the resolved path. Empty for a url that names no file.
String key_for(const String &p_url, const String &p_base_path);

// A plain image file read and decoded by the image loaders (by extension, no ResourceLoader, nothing in the file runs). Null when
// it is not one of those. A sandboxed page's files are loaded only this way.
Ref<Image> load_plain(const String &p_path);

// Whether the browser's decoder (the web export's, task 740) would give the pixels the engine's decoders give for these bytes of
// p_mime (image/png, image/jpeg or image/webp): not for a file that is not what its type says (the engine's loader is picked by the
// extension and refuses it), a CMYK jpeg (the engine refuses it), a picture with an EXIF orientation (the browser turns it, the
// engine does not), or a 16-bit png (the two round to 8 bits differently). The web build asks before it hands a file to the browser; it is plain C++ so a native test can ask too.
bool browser_matches_engine(const Vector<uint8_t> &p_bytes, const String &p_mime);
bool browser_matches_engine(const uint8_t *p_bytes, int64_t p_size, const String &p_mime);

// An imported 2D texture (a .ctex holding a PNG or WebP stream for the picture and one for each mipmap, lossless or lossy compression
// mode) whose streams the browser can decode (task 741). Plain C++, so a native test can ask which .ctex go to the browser.
struct CtexPlan {
	String mime; // image/png or image/webp: what each stream is
	int width = 0; // the header's size, which every stream's first has to match
	int height = 0;
	Image::Format format = Image::FORMAT_RGBA8; // the format the engine converts each stream to after decoding it
	Vector<int64_t> offsets; // each stream in the file: where it starts and how long it is
	Vector<int64_t> sizes;
};
// Fills r_plan and returns true when p_file is a .ctex of the kind above whose every stream browser_matches_engine() accepts. Not for a
// VRAM compressed, uncompressed or Basis Universal one, a format other than L8, LA8, RGB8 or RGBA8, a header that disagrees with
// itself, or a file that is too new or truncated: the engine loads those.
bool ctex_browser_plan(const Vector<uint8_t> &p_file, CtexPlan &r_plan);
// What CompressedTexture2D::load_image_from_file() makes of the streams, from the browser's RGBA8 pixels of them (p_rgba: the levels one
// after the other as an Image with mipmaps holds them, or one picture where there are none): converted in place to the format of the
// header, which is all the engine does to each stream after decoding it. Null when the pixels are not the picture the header describes
// (the caller lets the engine load the file).
Ref<Image> ctex_finish(const CtexPlan &p_plan, const Ref<Image> &p_rgba);

// Whether a job for p_key is running (or finished and waiting for tick() to take it).
bool is_pending(const String &p_key);
int pending_count();
// Starts a job (async mode only; the caller has done the gate's checks). A data: URL's bytes are decoded as p_mime. p_plain: the file
// is only ever read and decoded as an image file, never handed to ResourceLoader (a sandboxed page's). p_fresh: the file changed since
// it was last loaded, so a resource the loader still holds for the path is not reused.
void start_file(const String &p_key, const String &p_path, bool p_plain = false, bool p_fresh = false);
void start_data(const String &p_key, const String &p_mime, const Vector<uint8_t> &p_bytes);
// Takes the jobs that have finished and makes their textures, for at most p_budget_usec (one at least, if one has finished). A job
// younger than the debug delay (`html_ui/debug/image_load_delay`) or any job while hold is set stays. Returns how many arrived.
int tick(uint64_t p_budget_usec = 2000);
// Waits for the job of p_key and takes it now (the hold and the delay do not apply). False when there is none.
bool wait_for(const String &p_key);
void wait_all();
// Drops every job (waiting for the running ones) and forgets the arrivals: html_ui_clear_image_cache().
void clear();

// Holds finished jobs back from tick(): the picture stays pending until released (tests, and a way to look at the pending state).
void set_hold(bool p_hold);
bool is_hold();
// Decodes every job on the main thread, in slices (what a build with no threads does): tests.
void set_force_inline(bool p_inline);

// The arrival log: serial() grows with each arrival. Fills r_keys with the keys that arrived after p_since and returns false when the
// log no longer reaches back that far (the caller treats every key it waits for as arrived).
uint64_t serial();
bool arrivals_since(uint64_t p_since, Vector<String> &r_keys);

// The log of dropped pictures: html_ui_load_image() forgets a cached picture when its file changed on disk or the script asked
// (HtmlView.reload_image()), and says so here, so every view that uses the key lays out and paints it again (and loads it afresh).
// invalidations_since() is false when the log no longer reaches back that far (the caller treats every picture as dropped).
void note_invalidated(const String &p_key);
uint64_t invalidation_serial();
bool invalidations_since(uint64_t p_since, Vector<String> &r_keys);

// Where finished pictures go: html_ui_load_image()'s cache (set by display_list_builder.cpp). A picture the resource loader made comes
// as p_resource, one the decoder made as p_image (the store makes its texture, or places it in the atlas, paint/image_atlas.h); a
// picture that did not load comes as neither.
void set_store(void (*p_store)(const String &p_key, const Ref<Texture2D> &p_resource, const Ref<Image> &p_image));

} // namespace ImageDecode
} // namespace HtmlUI
