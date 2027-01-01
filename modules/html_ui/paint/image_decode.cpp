/**************************************************************************/
/*  image_decode.cpp                                                      */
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

#include "image_decode.h"

#include "../layout/image_source.h"
#include "image_atlas.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/image_loader.h"
#include "core/io/resource_loader.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/resources/compressed_texture.h"
#include "scene/resources/image_texture.h"

#ifdef WEB_ENABLED
extern "C" {
// library_godot_html_ui.js: the browser decodes a png, jpeg or webp file on a worker (task 740). start() answers a job id (0: the browser
// cannot, decode it here); it takes p_count streams that lie in p_bytes at p_offsets and are p_lens long: one picture, or (task 741) the
// levels of an imported texture's mipmap chain, each half the one before. poll() is 0 while it runs, 1 when the RGBA pixels are ready
// (the size of the first goes to r_size, two int32), -1 when the browser failed; take() copies them to p_dst (the levels one after the
// other) and ends the job; cancel() ends a job whose result nobody wants.
extern int godot_js_html_ui_image_decode_start(const uint8_t *p_bytes, const int *p_offsets, const int *p_lens, int p_count, const char *p_mime);
extern int godot_js_html_ui_image_decode_poll(int p_id, int *r_size);
extern void godot_js_html_ui_image_decode_take(int p_id, uint8_t *p_dst);
extern void godot_js_html_ui_image_decode_cancel(int p_id);
}
#endif

namespace HtmlUI {

static bool s_async = false;
static HashSet<String> *s_waits = nullptr;

ImageDecodeScope::ImageDecodeScope(bool p_async, HashSet<String> *p_waits) {
	previous_async = s_async;
	previous_waits = s_waits;
	s_async = p_async;
	s_waits = p_waits;
}

ImageDecodeScope::~ImageDecodeScope() {
	s_async = previous_async;
	s_waits = previous_waits;
}

bool ImageDecodeScope::is_async() {
	return s_async;
}

void ImageDecodeScope::note_pending(const String &p_key) {
	if (s_waits) {
		s_waits->insert(p_key);
	}
}

namespace ImageDecode {

Ref<Image> load_plain(const String &p_path) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return Ref<Image>();
	}
	Ref<Image> img;
	img.instantiate();
	if (ImageLoader::load_image(p_path, img) != OK || img->is_empty()) {
		return Ref<Image>();
	}
	return img;
}

// Whether the browser gives the pixels the engine's decoders would give for these bytes. Not when the file is not what its type says
// (the engine's loader is picked by the extension and refuses it), when it is a CMYK jpeg (the engine refuses it), when it carries an
// EXIF orientation (the browser turns the picture, the engine does not), or when it is a 16-bit png (the two round to 8 bits differently):
// those the engine decodes, as before.
bool browser_matches_engine(const uint8_t *b, int64_t n, const String &p_mime) {
	if (!b || n <= 0) {
		return false;
	}
	if (p_mime == "image/png") {
		static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
		if (n < 8 || memcmp(b, sig, 8) != 0) {
			return false;
		}
		// 16 bits a channel: the engine and the browser round it to 8 bits differently (by one level).
		if (n >= 25 && b[24] == 16) {
			return false;
		}
		// An eXIf chunk anywhere: the browser may turn the picture.
		int64_t at = 8;
		while (at + 8 <= n) {
			const uint32_t len = ((uint32_t)b[at] << 24) | ((uint32_t)b[at + 1] << 16) | ((uint32_t)b[at + 2] << 8) | b[at + 3];
			if (memcmp(b + at + 4, "eXIf", 4) == 0) {
				return false;
			}
			at += 12 + (int64_t)len;
		}
		return true;
	}
	if (p_mime == "image/webp") {
		if (n < 12 || memcmp(b, "RIFF", 4) != 0 || memcmp(b + 8, "WEBP", 4) != 0) {
			return false;
		}
		int64_t at = 12;
		while (at + 8 <= n) {
			const uint32_t len = b[at + 4] | ((uint32_t)b[at + 5] << 8) | ((uint32_t)b[at + 6] << 16) | ((uint32_t)b[at + 7] << 24);
			if (memcmp(b + at, "EXIF", 4) == 0) {
				return false;
			}
			at += 8 + (int64_t)len + (len & 1);
		}
		return true;
	}
	if (p_mime != "image/jpeg") {
		return false;
	}
	if (n < 4 || b[0] != 0xff || b[1] != 0xd8) {
		return false;
	}
	int64_t at = 2;
	while (at + 4 <= n) {
		if (b[at] != 0xff) {
			return false;
		}
		const uint8_t marker = b[at + 1];
		if (marker == 0xff) {
			at++; // fill byte
			continue;
		}
		if (marker == 0xd8 || marker == 0x01 || (marker >= 0xd0 && marker <= 0xd7)) {
			at += 2; // no length
			continue;
		}
		if (marker == 0xda || marker == 0xd9) {
			break; // the scan: no more headers
		}
		const int64_t len = ((int64_t)b[at + 2] << 8) | b[at + 3];
		const int64_t body = at + 4;
		if (len < 2 || at + 2 + len > n) {
			return false;
		}
		if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc) {
			if (len >= 8 && b[body + 5] == 4) {
				return false; // four components: CMYK
			}
		} else if (marker == 0xe1 && len >= 16 && memcmp(b + body, "Exif\0\0", 6) == 0) {
			// The TIFF header, then the first directory: is there an Orientation (0x0112) other than 1?
			const uint8_t *t = b + body + 6;
			const int64_t tn = len - 8;
			const bool le = t[0] == 'I';
			auto u16 = [&](int64_t o) { return le ? (uint32_t)(t[o] | (t[o + 1] << 8)) : (uint32_t)((t[o] << 8) | t[o + 1]); };
			auto u32 = [&](int64_t o) { return le ? ((uint32_t)t[o] | ((uint32_t)t[o + 1] << 8) | ((uint32_t)t[o + 2] << 16) | ((uint32_t)t[o + 3] << 24)) : (((uint32_t)t[o] << 24) | ((uint32_t)t[o + 1] << 16) | ((uint32_t)t[o + 2] << 8) | t[o + 3]); };
			if (tn < 8 || (t[0] != 'I' && t[0] != 'M')) {
				return false;
			}
			const int64_t ifd = u32(4);
			if (ifd + 2 > tn) {
				return false;
			}
			const int64_t entries = u16(ifd);
			for (int64_t e = 0; e < entries && ifd + 2 + (e + 1) * 12 <= tn; e++) {
				const int64_t at_entry = ifd + 2 + e * 12;
				if (u16(at_entry) == 0x0112 && u16(at_entry + 8) > 1) {
					return false;
				}
			}
		}
		at += 2 + len;
	}
	return true;
}

bool browser_matches_engine(const Vector<uint8_t> &p_bytes, const String &p_mime) {
	return browser_matches_engine(p_bytes.ptr(), p_bytes.size(), p_mime);
}

// The streams of an imported 2D texture (a .ctex) that the browser can decode (task 741). The file is the header the importer wrote
// (CompressedTexture2D::_load_data(): "GST2", the version, the original size, the flag bits, the mipmap limit and three reserved words,
// 36 bytes) and the stream header load_image_from_file() reads (the data format, 16-bit width and height, the mipmap count and the
// image format, 16 bytes), then one stream (a WebP file, or a PNG file with "PNG " in front, each with its own 32-bit length) for the picture and one for each
// mipmap. Everything the importer did to the pixels (sRGB packing, the normal map handling, the channel remap, the alpha border, the
// mipmaps) is in those streams already; what the engine does after decoding them is convert each to the image format of the header and
// put them together as one image with mipmaps. The flag bits (detect 3D, normal, roughness) are read in the editor only. That is all
// ctex_finish() has to do with the browser's pixels.
bool ctex_browser_plan(const Vector<uint8_t> &p_file, CtexPlan &r_plan) {
	r_plan = CtexPlan();
	const uint8_t *b = p_file.ptr();
	const int64_t n = p_file.size();
	if (n < 52 || memcmp(b, "GST2", 4) != 0) {
		return false;
	}
	auto u32 = [&](int64_t o) { return (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24); };
	auto u16 = [&](int64_t o) { return (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8); };
	if (u32(4) > (uint32_t)CompressedTexture2D::FORMAT_VERSION) {
		return false;
	}
	const uint32_t header_w = u32(8), header_h = u32(12);
	const uint32_t data_format = u32(36);
	const uint32_t w = u16(40), h = u16(42);
	const uint32_t mipmaps = u32(44);
	const uint32_t format = u32(48);
	if (data_format == CompressedTexture2D::DATA_FORMAT_PNG) {
		r_plan.mime = "image/png";
	} else if (data_format == CompressedTexture2D::DATA_FORMAT_WEBP) {
		r_plan.mime = "image/webp";
	} else {
		return false; // VRAM compressed or uncompressed, Basis Universal: not a picture file inside
	}
	// 8 bits a channel in a layout the browser's RGBA gives back by dropping channels (what Image::convert does).
	if (format != Image::FORMAT_L8 && format != Image::FORMAT_LA8 && format != Image::FORMAT_RGB8 && format != Image::FORMAT_RGBA8) {
		return false;
	}
	// The size the texture reports is the header's; the engine does not check it against the streams, the browser path does.
	if (w == 0 || h == 0 || header_w != w || header_h != h) {
		return false;
	}
	if (mipmaps != 0 && mipmaps != (uint32_t)Image::get_image_required_mipmaps(w, h, (Image::Format)format)) {
		return false;
	}
	r_plan.width = (int)w;
	r_plan.height = (int)h;
	r_plan.format = (Image::Format)format;
	int64_t at = 52;
	for (uint32_t i = 0; i < mipmaps + 1; i++) {
		if (at + 4 > n) {
			return false;
		}
		const int64_t size = u32(at);
		at += 4;
		if (size <= 0 || at + size > n) {
			return false;
		}
		int64_t skip = 0;
		if (data_format == CompressedTexture2D::DATA_FORMAT_PNG) {
			// Godot's own PNG packer puts "PNG " before the file (and the unpacker refuses one without it).
			if (size < 4 || memcmp(b + at, "PNG ", 4) != 0) {
				return false;
			}
			skip = 4;
		}
		if (!browser_matches_engine(b + at + skip, size - skip, r_plan.mime)) {
			return false;
		}
		r_plan.offsets.push_back(at + skip);
		r_plan.sizes.push_back(size - skip);
		at += size;
	}
	return true;
}

Ref<Image> ctex_finish(const CtexPlan &p_plan, const Ref<Image> &p_rgba) {
	const int count = p_plan.sizes.size();
	if (count == 0 || p_rgba.is_null() || p_rgba->is_empty() || p_rgba->get_format() != Image::FORMAT_RGBA8) {
		return Ref<Image>();
	}
	// The streams are the picture the header describes, and the mipmap levels it has (each half the one before: the browser's job
	// only gives them so).
	if (p_rgba->get_width() != p_plan.width || p_rgba->get_height() != p_plan.height || p_rgba->has_mipmaps() != (count > 1) || p_rgba->get_mipmap_count() != count - 1) {
		return Ref<Image>();
	}
	// (Image::convert() turns every level, by dropping channels: what the engine does to each stream.)
	p_rgba->convert(p_plan.format);
	return p_rgba;
}

namespace {

// One picture on its way. The worker task reads path/mime/bytes and writes image/error; the main thread reads those after the task
// has completed, and owns everything else.
struct Job {
	String key;
	String path; // a file (empty for a data: URL)
	String mime; // a data: URL's media type
	Vector<uint8_t> bytes; // a data: URL's content
	Ref<Image> image;
	Ref<Texture2D> resource; // a ResourceLoader result
	bool as_resource = false; // loaded by ResourceLoader's threaded request
	bool plain = false; // only ever read as an image file (a sandboxed page's), never by ResourceLoader
	int64_t task = -1; // -1: nothing runs, tick() decodes it in place (no threads)
	bool decoded = false; // the inline decode has run
	bool fresh = false; // the file changed since it was last loaded: the resource loader's own cache is not asked
	uint64_t started = 0; // usec, for the debug delay
#ifdef WEB_ENABLED
	int web_id = 0; // > 0: the browser is decoding the bytes (godot_js_html_ui_image_decode_*): the picture, or the streams of a .ctex
	CtexPlan ctex; // for a .ctex, how its streams go together (plan.sizes is empty for a plain picture)
#endif
};

struct State {
	HashMap<String, Job *> jobs;
	LocalVector<Job *> order; // in the order they were requested, so a flood of pictures arrives in the order it was asked for
	LocalVector<String> log;
	uint64_t log_base = 0;
	LocalVector<String> changed_log; // the keys whose cached picture was dropped (note_invalidated())
	uint64_t changed_base = 0;
	bool hold = false;
	bool force_inline = false;
	void (*store)(const String &, const Ref<Texture2D> &, const Ref<Image> &) = nullptr;
};

// Not a Ref in a static: the jobs hold Refs, so the state is cleared by html_ui_clear_image_cache() (the view's teardown and the
// test leak check call it) and its members are plain containers that are empty by then.
State &state() {
	static State s;
	return s;
}

constexpr uint32_t LOG_LIMIT = 4096;

bool can_thread() {
	if (state().force_inline) {
		return false;
	}
#ifdef THREADS_ENABLED
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	return pool && pool->get_thread_count() > 0 && OS::get_singleton()->get_processor_count() >= 2;
#else
	return false;
#endif
}

#ifdef WEB_ENABLED
// The media type the browser is given for a picture of this extension or data: URL type; empty for the ones it is not asked to decode.
String web_mime_for(const String &p_type) {
	const String t = p_type.to_lower();
	if (t == "png" || t == "image/png") {
		return "image/png";
	}
	if (t == "jpg" || t == "jpeg" || t == "image/jpg" || t == "image/jpeg") {
		return "image/jpeg";
	}
	if (t == "webp" || t == "image/webp") {
		return "image/webp";
	}
	return String();
}

bool web_decode_enabled() {
	return !state().force_inline && (bool)GLOBAL_GET("html_ui/images/web_decode");
}

// Where there are no threads the main thread would decode a picture in slices; the browser decodes it on its own threads instead.
void web_start(Job *p_job, const String &p_mime, const Vector<uint8_t> &p_bytes) {
	if (p_mime.is_empty() || p_bytes.is_empty() || !web_decode_enabled() || !browser_matches_engine(p_bytes, p_mime)) {
		return;
	}
	const int offset = 0;
	const int length = (int)p_bytes.size();
	p_job->web_id = godot_js_html_ui_image_decode_start(p_bytes.ptr(), &offset, &length, 1, p_mime.utf8().get_data());
}

// An imported picture (task 741): the streams of its .ctex go to the browser as one job, and web_finish() turns the pixels that come
// back into what the engine's loader makes. Not for one the game has loaded already (the engine reuses that one, with no decode at
// all), nor for a .ctex ctex_browser_plan() refuses (VRAM compressed, Basis Universal, ...).
void web_start_ctex(Job *p_job, const String &p_path) {
	// (The cache is keyed by the path as the loader makes it local: res:// in front of a relative one.)
	const String cache_path = p_path.is_relative_path() ? ("res://" + p_path).simplify_path() : ProjectSettings::get_singleton()->localize_path(p_path);
	if (!web_decode_enabled() || ResourceCache::has(cache_path)) {
		return;
	}
	const String file_path = ResourceLoader::import_remap(ResourceLoader::path_remap(p_path));
	if (file_path.get_extension() != "ctex" || !FileAccess::exists(file_path)) {
		return;
	}
	const Vector<uint8_t> file = FileAccess::get_file_as_bytes(file_path);
	CtexPlan plan;
	if (!ctex_browser_plan(file, plan) || file.size() > INT32_MAX) {
		return;
	}
	LocalVector<int> offsets, lengths;
	for (int i = 0; i < plan.sizes.size(); i++) {
		offsets.push_back((int)plan.offsets[i]);
		lengths.push_back((int)plan.sizes[i]);
	}
	p_job->web_id = godot_js_html_ui_image_decode_start(file.ptr(), offsets.ptr(), lengths.ptr(), (int)offsets.size(), plan.mime.utf8().get_data());
	if (p_job->web_id > 0) {
		p_job->ctex = plan;
	}
}

// The browser's pixels as an Image, or nothing: a job that is not ready, or one the browser failed, is decoded by the engine as usual.
void web_finish(Job *p_job) {
	const int id = p_job->web_id;
	p_job->web_id = 0;
	int size[2] = { 0, 0 };
	const bool sized = godot_js_html_ui_image_decode_poll(id, size) == 1 && size[0] > 0 && size[1] > 0 && (int64_t)size[0] * size[1] <= 67108864;
	if (sized && (p_job->ctex.sizes.is_empty() || (size[0] == p_job->ctex.width && size[1] == p_job->ctex.height))) {
		const int levels = MAX(1, (int)p_job->ctex.sizes.size());
		int64_t total = 0;
		for (int i = 0; i < levels; i++) {
			total += (int64_t)MAX(1, size[0] >> i) * MAX(1, size[1] >> i) * 4;
		}
		if (total <= 4 * 67108864LL + 4096) {
			Vector<uint8_t> data;
			data.resize(total);
			godot_js_html_ui_image_decode_take(id, data.ptrw());
			Ref<Image> image = Image::create_from_data(size[0], size[1], levels > 1, Image::FORMAT_RGBA8, data);
			if (!p_job->ctex.sizes.is_empty()) {
				image = ctex_finish(p_job->ctex, image); // (null when it is not the picture the header describes)
			}
			if (image.is_valid()) {
				p_job->image = image;
				p_job->decoded = true;
			}
			return; // (without an image the job is decoded by the engine)
		}
	}
	godot_js_html_ui_image_decode_cancel(id);
}
#endif

void decode_job(Job *p_job) {
	Ref<Image> img;
	img.instantiate();
	Error err = ERR_FILE_UNRECOGNIZED;
	if (!p_job->path.is_empty()) {
		img = p_job->plain ? load_plain(p_job->path) : Image::load_from_file(p_job->path);
		err = img.is_valid() ? OK : ERR_FILE_CANT_READ;
	} else if (p_job->mime == "image/png") {
		err = img->load_png_from_buffer(p_job->bytes);
	} else if (p_job->mime == "image/jpeg" || p_job->mime == "image/jpg") {
		err = img->load_jpg_from_buffer(p_job->bytes);
	} else if (p_job->mime == "image/webp") {
		err = img->load_webp_from_buffer(p_job->bytes);
	} else if (p_job->mime == "image/bmp") {
		err = img->load_bmp_from_buffer(p_job->bytes);
	}
	if (err == OK && img.is_valid() && !img->is_empty()) {
		p_job->image = img;
	}
	p_job->bytes.clear();
}

float debug_delay() {
	return ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/debug/image_load_delay") ? (float)((double)GLOBAL_GET("html_ui/debug/image_load_delay") / 1000.0) : 0.0f;
}

void release(State &s, Job *p_job) {
#ifdef WEB_ENABLED
	if (p_job->web_id > 0) {
		godot_js_html_ui_image_decode_cancel(p_job->web_id);
		p_job->web_id = 0;
	}
#endif
	if (p_job->task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_job->task); // (the task reads the job's memory)
		p_job->task = -1;
	}
	if (p_job->as_resource) {
		ResourceLoader::load_threaded_get(p_job->path); // finishes the request, so the loader keeps nothing for it
		p_job->as_resource = false;
	}
	s.jobs.erase(p_job->key);
	s.order.erase(p_job);
	memdelete(p_job);
}

// Whether the job has finished, or can be finished on this thread now.
bool ready(Job *p_job) {
	if (p_job->as_resource) {
		return ResourceLoader::load_threaded_get_status(p_job->path) != ResourceLoader::THREAD_LOAD_IN_PROGRESS;
	}
	if (p_job->task >= 0) {
		return WorkerThreadPool::get_singleton()->is_task_completed(p_job->task);
	}
#ifdef WEB_ENABLED
	if (p_job->web_id > 0) {
		int size[2] = { 0, 0 };
		return godot_js_html_ui_image_decode_poll(p_job->web_id, size) != 0;
	}
#endif
	return true;
}

// Makes the texture of a finished job (waiting for it if p_wait), stores it, logs the arrival and drops the job.
void complete(State &s, Job *p_job) {
#ifdef WEB_ENABLED
	if (p_job->web_id > 0) {
		web_finish(p_job); // (a request that cannot wait for the browser cancels it and decodes below)
	}
#endif
	if (p_job->as_resource) {
		Ref<Resource> r = ResourceLoader::load_threaded_get(p_job->path);
		p_job->as_resource = false;
		p_job->resource = r;
		if (p_job->resource.is_null()) {
			// Not a texture the importer made: read the file as it is, on this thread (a file with a wrong extension).
			decode_job(p_job);
		}
	} else if (p_job->task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_job->task);
		p_job->task = -1;
	} else if (!p_job->decoded) {
		p_job->decoded = true;
		if (!p_job->plain && !p_job->path.is_empty() && ResourceLoader::exists(p_job->path)) {
			Ref<Resource> r = ResourceLoader::load(p_job->path, "Texture2D", p_job->fresh ? ResourceLoader::CACHE_MODE_IGNORE : ResourceLoader::CACHE_MODE_REUSE);
			p_job->resource = r;
		}
		if (p_job->resource.is_null()) {
			decode_job(p_job);
		}
	}
	const Ref<Texture2D> resource = p_job->resource;
	const Ref<Image> image = p_job->image;
	const String key = p_job->key;
	release(s, p_job);
	if (s.store) {
		s.store(key, resource, image); // a failed load is cached as null, as the synchronous path does
	}
	s.log.push_back(key);
	if (s.log.size() > LOG_LIMIT) {
		const uint32_t drop = s.log.size() / 2;
		for (uint32_t i = drop; i < s.log.size(); i++) {
			s.log[i - drop] = s.log[i];
		}
		s.log.resize(s.log.size() - drop);
		s.log_base += drop;
	}
}

void enqueue(State &s, Job *p_job) {
	p_job->started = OS::get_singleton()->get_ticks_usec();
	s.jobs[p_job->key] = p_job;
	s.order.push_back(p_job);
}

void launch_task(Job *p_job) {
	p_job->task = WorkerThreadPool::get_singleton()->add_native_task([](void *p_data) {
		decode_job(static_cast<Job *>(p_data));
	},
			p_job, false, "HtmlView image");
}

} // namespace

String key_for(const String &p_url, const String &p_base_path) {
	const String url = p_url.strip_edges();
	if (url.is_empty() || is_web_address(url)) {
		return String();
	}
	if (url.to_lower().begins_with("data:image/")) {
		return url;
	}
	if (url.begins_with("data:")) {
		return String();
	}
	if (url.contains("://") || url.begins_with("/")) {
		return url;
	}
	if (p_base_path.is_empty()) {
		return url;
	}
	return p_base_path.get_base_dir().path_join(url).simplify_path();
}

bool is_pending(const String &p_key) {
	return state().jobs.has(p_key);
}

int pending_count() {
	return (int)state().jobs.size();
}

void start_file(const String &p_key, const String &p_path, bool p_plain, bool p_fresh) {
	State &s = state();
	if (s.jobs.has(p_key)) {
		return;
	}
	Job *job = memnew(Job);
	job->key = p_key;
	job->path = p_path;
	job->plain = p_plain;
	job->fresh = p_fresh;
	enqueue(s, job);
	if (!can_thread()) {
#ifdef WEB_ENABLED
		// A picture file the engine would read as it is (not an imported resource) goes to the browser's decoder.
		const String mime = web_mime_for(p_path.get_extension());
		if (!mime.is_empty() && (p_plain || !ResourceLoader::exists(p_path)) && FileAccess::exists(p_path)) {
			web_start(job, mime, FileAccess::get_file_as_bytes(p_path));
		} else if (!p_plain && ResourceLoader::exists(p_path)) {
			web_start_ctex(job, p_path); // an imported picture: the streams of its .ctex (task 741)
		}
#endif
		return;
	}
	if (!p_plain && ResourceLoader::exists(p_path) && ResourceLoader::load_threaded_request(p_path, "Texture2D", true, p_fresh ? ResourceLoader::CACHE_MODE_IGNORE : ResourceLoader::CACHE_MODE_REUSE) == OK) {
		job->as_resource = true;
		return;
	}
	launch_task(job);
}

void start_data(const String &p_key, const String &p_mime, const Vector<uint8_t> &p_bytes) {
	State &s = state();
	if (s.jobs.has(p_key)) {
		return;
	}
	Job *job = memnew(Job);
	job->key = p_key;
	job->mime = p_mime;
	job->bytes = p_bytes;
	enqueue(s, job);
	if (can_thread()) {
		launch_task(job);
		return;
	}
#ifdef WEB_ENABLED
	web_start(job, web_mime_for(p_mime), p_bytes);
#endif
}

int tick(uint64_t p_budget_usec) {
	State &s = state();
	if (s.order.is_empty() || s.hold) {
		return 0;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const uint64_t delay = (uint64_t)(debug_delay() * 1000000.0f);
	int arrived = 0;
	// (completing a job removes it from `order`: walk a copy of the ones to take)
	LocalVector<Job *> snapshot;
	snapshot.resize(s.order.size());
	for (uint32_t i = 0; i < s.order.size(); i++) {
		snapshot[i] = s.order[i];
	}
	for (Job *job : snapshot) {
		if (delay > 0 && t0 - job->started < delay) {
			continue;
		}
		if (!ready(job)) {
			continue;
		}
		complete(s, job);
		arrived++;
		if (OS::get_singleton()->get_ticks_usec() - t0 >= p_budget_usec) {
			break;
		}
	}
	ImageAtlas::flush(); // one upload for each page that took pictures
	return arrived;
}

bool wait_for(const String &p_key) {
	State &s = state();
	HashMap<String, Job *>::Iterator it = s.jobs.find(p_key);
	if (!it) {
		return false;
	}
	complete(s, it->value);
	ImageAtlas::flush();
	return true;
}

void wait_all() {
	State &s = state();
	while (!s.order.is_empty()) {
		complete(s, s.order[0]);
	}
	ImageAtlas::flush();
}

void clear() {
	State &s = state();
	while (!s.order.is_empty()) {
		release(s, s.order[0]);
	}
	s.log.clear();
	s.log_base = 0;
	s.changed_base += s.changed_log.size(); // (the serial only grows: a view that was told of fewer changes is not told of fewer again)
	s.changed_log.clear();
	s.hold = false;
	s.force_inline = false;
}

void set_hold(bool p_hold) {
	state().hold = p_hold;
}

void set_force_inline(bool p_inline) {
	state().force_inline = p_inline;
}

bool is_hold() {
	return state().hold;
}

uint64_t serial() {
	const State &s = state();
	return s.log_base + s.log.size();
}

bool arrivals_since(uint64_t p_since, Vector<String> &r_keys) {
	const State &s = state();
	if (p_since < s.log_base) {
		return false;
	}
	for (uint64_t i = p_since - s.log_base; i < s.log.size(); i++) {
		r_keys.push_back(s.log[i]);
	}
	return true;
}

void note_invalidated(const String &p_key) {
	State &s = state();
	s.changed_log.push_back(p_key);
	if (s.changed_log.size() > LOG_LIMIT) {
		const uint32_t drop = s.changed_log.size() / 2;
		for (uint32_t i = drop; i < s.changed_log.size(); i++) {
			s.changed_log[i - drop] = s.changed_log[i];
		}
		s.changed_log.resize(s.changed_log.size() - drop);
		s.changed_base += drop;
	}
}

uint64_t invalidation_serial() {
	const State &s = state();
	return s.changed_base + s.changed_log.size();
}

bool invalidations_since(uint64_t p_since, Vector<String> &r_keys) {
	const State &s = state();
	if (p_since < s.changed_base) {
		return false;
	}
	for (uint64_t i = p_since - s.changed_base; i < s.changed_log.size(); i++) {
		r_keys.push_back(s.changed_log[i]);
	}
	return true;
}

void set_store(void (*p_store)(const String &, const Ref<Texture2D> &, const Ref<Image> &)) {
	state().store = p_store;
}

} // namespace ImageDecode
} // namespace HtmlUI
