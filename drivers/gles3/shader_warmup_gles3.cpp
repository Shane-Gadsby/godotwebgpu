/**************************************************************************/
/*  shader_warmup_gles3.cpp                                               */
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

#include "shader_warmup_gles3.h"

#ifdef GLES3_ENABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/compression.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/variant/variant_utility.h"
#include "core/version.h"
#include "drivers/gles3/shaders/canvas.glsl.gen.h"
#include "drivers/gles3/shaders/scene.glsl.gen.h"
#include "drivers/gles3/storage/config.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_enums.h"

namespace {

constexpr uint32_t LIST_FORMAT_VERSION = 1;
const char *LIST_MAGIC = "GLWL";

String _shader_id(ShaderGLES3 *p_shader, const String &p_key) {
	return String::num_uint64((uint64_t)(uintptr_t)p_shader) + "/" + p_key;
}

Dictionary _payload_of(ShaderGLES3::Version *p_version) {
	Dictionary d;
	d["uniforms"] = String::utf8(p_version->uniforms.get_data());
	d["vertex_globals"] = String::utf8(p_version->vertex_globals.get_data());
	d["fragment_globals"] = String::utf8(p_version->fragment_globals.get_data());
	Dictionary code;
	for (const KeyValue<StringName, CharString> &E : p_version->code_sections) {
		code[String(E.key)] = String::utf8(E.value.get_data());
	}
	d["code"] = code;
	Array defines;
	for (const CharString &c : p_version->custom_defines) {
		defines.push_back(String::utf8(c.get_data()));
	}
	d["defines"] = defines;
	Array textures;
	for (uint32_t i = 0; i < p_version->texture_uniforms.size(); i++) {
		Array t;
		t.push_back(String(p_version->texture_uniforms[i].name));
		t.push_back(p_version->texture_uniforms[i].array_size);
		textures.push_back(t);
	}
	d["textures"] = textures;
	return d;
}

void _fill_from_payload(ShaderGLES3::Version *r_version, const Dictionary &p_payload) {
	r_version->uniforms = String(p_payload.get("uniforms", String())).utf8();
	r_version->vertex_globals = String(p_payload.get("vertex_globals", String())).utf8();
	r_version->fragment_globals = String(p_payload.get("fragment_globals", String())).utf8();
	Dictionary code = p_payload.get("code", Dictionary());
	for (const Variant &k : code.keys()) {
		r_version->code_sections[StringName(String(k))] = String(code[k]).utf8();
	}
	Array defines = p_payload.get("defines", Array());
	for (const Variant &v : defines) {
		r_version->custom_defines.push_back(String(v).utf8());
	}
	Array textures = p_payload.get("textures", Array());
	for (const Variant &v : textures) {
		Array t = v;
		ShaderGLES3::TextureUniformData data;
		data.name = StringName(String(t[0]));
		data.array_size = int(t[1]);
		r_version->texture_uniforms.push_back(data);
	}
}

// One shader version of a list: where it came from and the programs it was seen to need.
struct ListVersion {
	String shader;
	String key;
	Dictionary payload;
	Vector<int64_t> programs; // Pairs: variant, specialization bits.
	Vector<uint8_t> start; // One for each pair: the game's first frames bind it.
};

PackedByteArray _encode(const LocalVector<ListVersion> &p_versions) {
	Array versions;
	for (const ListVersion &v : p_versions) {
		Dictionary d;
		d["shader"] = v.shader;
		d["key"] = v.key;
		d["payload"] = v.payload;
		PackedInt64Array programs;
		for (int64_t p : v.programs) {
			programs.push_back(p);
		}
		d["programs"] = programs;
		d["start"] = PackedByteArray(v.start);
		versions.push_back(d);
	}
	Dictionary root;
	root["versions"] = versions;
	PackedByteArray raw = VariantUtilityFunctions::var_to_bytes(root);

	PackedByteArray out;
	const int64_t max_size = Compression::get_max_compressed_buffer_size(raw.size(), Compression::MODE_ZSTD);
	out.resize(12 + max_size);
	uint8_t *w = out.ptrw();
	for (int i = 0; i < 4; i++) {
		w[i] = LIST_MAGIC[i];
	}
	encode_uint32(LIST_FORMAT_VERSION, w + 4);
	encode_uint32(uint32_t(raw.size()), w + 8);
	const int64_t compressed = Compression::compress(w + 12, raw.ptr(), raw.size(), Compression::MODE_ZSTD);
	ERR_FAIL_COND_V(compressed < 0, PackedByteArray());
	out.resize(12 + compressed);
	return out;
}

bool _decode(const PackedByteArray &p_list, LocalVector<ListVersion> &r_versions) {
	if (p_list.size() < 12) {
		return false;
	}
	const uint8_t *r = p_list.ptr();
	for (int i = 0; i < 4; i++) {
		if (r[i] != (uint8_t)LIST_MAGIC[i]) {
			return false;
		}
	}
	if (decode_uint32(r + 4) != LIST_FORMAT_VERSION) {
		return false;
	}
	const uint32_t raw_size = decode_uint32(r + 8);
	if (raw_size == 0 || raw_size > (512u << 20)) {
		return false;
	}
	PackedByteArray raw;
	raw.resize(raw_size);
	const int64_t got = Compression::decompress(raw.ptrw(), raw_size, r + 12, p_list.size() - 12, Compression::MODE_ZSTD);
	if (got != raw_size) {
		return false;
	}
	Variant root = VariantUtilityFunctions::bytes_to_var(raw);
	if (root.get_type() != Variant::DICTIONARY) {
		return false;
	}
	Array versions = Dictionary(root).get("versions", Array());
	for (const Variant &e : versions) {
		if (e.get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary d = e;
		ListVersion v;
		v.shader = d.get("shader", String());
		v.key = d.get("key", String());
		v.payload = d.get("payload", Dictionary());
		PackedInt64Array programs = d.get("programs", PackedInt64Array());
		PackedByteArray start = d.get("start", PackedByteArray()); // Lists made before have none.
		for (int i = 0; i + 1 < programs.size(); i += 2) {
			v.programs.push_back(programs[i]);
			v.programs.push_back(programs[i + 1]);
			v.start.push_back(i / 2 < start.size() ? start[i / 2] : 0);
		}
		r_versions.push_back(v);
	}
	return true;
}

void _add_program(ListVersion &r_version, int64_t p_variant, int64_t p_specialization, bool p_start) {
	for (int i = 0; i + 1 < r_version.programs.size(); i += 2) {
		if (r_version.programs[i] == p_variant && r_version.programs[i + 1] == p_specialization) {
			if (p_start) {
				r_version.start.write[i / 2] = 1;
			}
			return;
		}
	}
	r_version.programs.push_back(p_variant);
	r_version.programs.push_back(p_specialization);
	r_version.start.push_back(p_start);
}

// The run's own recording.
LocalVector<ListVersion> recorded;
HashMap<String, uint32_t> recorded_index;

ListVersion &_version_in(LocalVector<ListVersion> &r_versions, HashMap<String, uint32_t> &r_index, ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version) {
	const String key = p_shader->_version_get_key(p_version);
	const String id = p_shader->get_name() + "/" + key;
	HashMap<String, uint32_t>::Iterator it = r_index.find(id);
	if (it != r_index.end()) {
		return r_versions[it->value];
	}
	ListVersion v;
	v.shader = p_shader->get_name();
	v.key = key;
	v.payload = _payload_of(p_version);
	r_index[id] = r_versions.size();
	r_versions.push_back(v);
	return r_versions[r_versions.size() - 1];
}

// What is remembered for the next start: what earlier runs added, then what this one does.
constexpr uint32_t MEMORY_FORMAT_VERSION = 1;
const char *MEMORY_MAGIC = "GLWM";
// Saved once nothing has been added for this long, or this long after the first unsaved program.
constexpr uint64_t MEMORY_QUIET_USEC = 1000000;
constexpr uint64_t MEMORY_LATEST_USEC = 5000000;
LocalVector<ListVersion> memory;
HashMap<String, uint32_t> memory_index;
String memory_path;
String memory_key;
uint64_t memory_first_usec = 0;
uint64_t memory_last_usec = 0;

int _count_in(const LocalVector<ListVersion> &p_versions) {
	int count = 0;
	for (const ListVersion &v : p_versions) {
		count += v.programs.size() / 2;
	}
	return count;
}

// Drops the oldest until within the limits. Returns the list's bytes (empty for an empty list).
PackedByteArray _cap(LocalVector<ListVersion> &r_versions, int p_max_programs, int p_max_bytes) {
	int count = _count_in(r_versions);
	uint32_t drop = 0;
	while (drop < r_versions.size() && count > p_max_programs) {
		count -= r_versions[drop++].programs.size() / 2;
	}
	while (true) {
		LocalVector<ListVersion> kept;
		for (uint32_t i = drop; i < r_versions.size(); i++) {
			kept.push_back(r_versions[i]);
		}
		const PackedByteArray bytes = kept.is_empty() ? PackedByteArray() : _encode(kept);
		if (kept.is_empty() || bytes.size() <= p_max_bytes) {
			if (drop > 0) {
				r_versions = kept;
			}
			return bytes;
		}
		drop++;
	}
}

// Replaying.
struct Job {
	uint32_t version = 0; // Index into `list`.
	ShaderGLES3 *shader = nullptr;
	uint32_t variant = 0;
	uint64_t specialization = 0;
	bool start = false;
};

LocalVector<ListVersion> list;
LocalVector<ShaderGLES3 *> list_shaders; // Per list version: the shader it belongs to, or null.
LocalVector<Job> jobs;
LocalVector<uint32_t> in_flight; // Jobs whose program the browser is building (`pending` in its version).
uint32_t next_job = 0;
uint32_t jobs_done = 0;
uint32_t start_count = 0; // Jobs the game waits for: the first ones.
uint64_t start_finished_usec = 0;
uint32_t compiled_at_start = 0;
// A version made from the list. It holds the programs of its key, which the game's versions of the same code share
// (`ShaderGLES3::Version::Programs`), until one of them has taken hold of them too.
struct Holder {
	ShaderGLES3 *shader = nullptr;
	ShaderGLES3::Version *version = nullptr;
	bool adopted = false; // The game has a version of this code.
};
HashMap<String, Holder> hidden; // By shader and key.
HashMap<String, LocalVector<ShaderGLES3 *>> shaders_by_name;
uint64_t started_usec = 0;
uint64_t finished_usec = 0;
uint32_t programs_compiled = 0;
uint32_t programs_failed = 0;
uint32_t programs_present = 0;
uint32_t versions_adopted = 0;
uint32_t peak_in_flight = 0; // Most programs handed to the driver at once: 1 without a way to compile in parallel.
uint64_t longest_step_usec = 0; // The longest the main thread was held by one step().
uint64_t miss_count = 0;
uint64_t miss_usec = 0;
bool summary_printed = false;

bool _jobs_done();

void _release_hidden_version(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version) {
	p_shader->_clear_version(p_version);
	memdelete(p_version);
}

ShaderGLES3::Version *_resolve(const Job &p_job, bool p_create) {
	const ListVersion &lv = list[p_job.version];
	const String id = _shader_id(p_job.shader, lv.key);
	HashMap<String, Holder>::Iterator it = hidden.find(id);
	if (it != hidden.end()) {
		return it->value.version;
	}
	if (!p_create) {
		return nullptr;
	}
	ShaderGLES3::Version *v = memnew(ShaderGLES3::Version);
	_fill_from_payload(v, lv.payload);
	v->key = lv.key;
	v->key_valid = true;
	p_job.shader->_acquire_programs(v);
	Holder holder;
	holder.shader = p_job.shader;
	holder.version = v;
	hidden[id] = holder;
	return v;
}

// Once nothing is left to compile: the holders the game shares with go, the others keep only their programs, and the
// list's text goes.
void _release_after_replay() {
	LocalVector<String> gone;
	for (KeyValue<String, Holder> &E : hidden) {
		ShaderGLES3::Version *v = E.value.version;
		if (v->programs->users > 1) {
			_release_hidden_version(E.value.shader, v);
			gone.push_back(E.key);
		} else {
			v->uniforms = CharString();
			v->vertex_globals = CharString();
			v->fragment_globals = CharString();
			v->code_sections.clear();
			v->custom_defines.clear();
			v->texture_uniforms.reset();
		}
	}
	for (const String &g : gone) {
		hidden.erase(g);
	}
	list.reset();
	list_shaders.reset();
}

void _reset_replay() {
	for (KeyValue<String, Holder> &E : hidden) {
		_release_hidden_version(E.value.shader, E.value.version);
	}
	hidden.clear();
	list.clear();
	list_shaders.clear();
	jobs.clear();
	in_flight.clear();
	next_job = 0;
	jobs_done = 0;
	start_count = 0;
}

bool _jobs_done() {
	return next_job >= jobs.size() && in_flight.is_empty();
}

} //namespace

// The table a job's program goes in. It is shared with the game's versions of the same code, which find the program
// there while it is still being built, and finish it themselves if they need it first.
AHashMap<uint64_t, ShaderGLES3::Version::Specialization> &ShaderWarmupGLES3::_programs_of(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant) {
	if (!p_version->programs || p_version->programs->variants.is_empty()) {
		p_shader->_initialize_version(p_version);
	}
	return p_version->programs->variants[p_variant];
}

void ShaderWarmupGLES3::_start_job(uint32_t p_job) {
	const Job &job = jobs[p_job];
	ShaderGLES3 *shader = job.shader;
	ShaderGLES3::Version *version = _resolve(job, true);
	if (_programs_of(shader, version, job.variant).has(job.specialization)) {
		programs_present++;
		jobs_done++;
		return;
	}
	ShaderGLES3::Version::Specialization spec;
	shader->_compile_begin(spec, job.variant, version, job.specialization);
	spec.listed = true; // Not one to remember: a list has it.
	_programs_of(shader, version, job.variant).insert(job.specialization, spec);
	in_flight.push_back(p_job);
	peak_in_flight = MAX(peak_in_flight, in_flight.size());
}

// False while the program is being built.
bool ShaderWarmupGLES3::_finish_job(uint32_t p_job) {
	const Job &job = jobs[p_job];
	ShaderGLES3 *shader = job.shader;
	ShaderGLES3::Version *version = shader ? _resolve(job, false) : nullptr;
	if (!version) {
		return true; // The shader went, and its programs with it.
	}
	ShaderGLES3::Version::Specialization *spec = _programs_of(shader, version, job.variant).getptr(job.specialization);
	if (spec && spec->pending) {
		if (!shader->_compile_is_complete(*spec)) {
			return false;
		}
		shader->_compile_finish(*spec, job.variant, version, job.specialization);
	}
	// Not pending: the game needed it first and has read the result.
	if (spec && spec->ok) {
		programs_compiled++;
	} else {
		programs_failed++;
	}
	return true;
}

// Swaps the filter of a program that has one for the one `p_quality` asks for, as RasterizerSceneGLES3 picks it.
static void _set_shadow_filter(uint64_t &r_specialization, int p_quality, uint64_t p_pcf_4, uint64_t p_pcf_9) {
	if (!(r_specialization & (p_pcf_4 | p_pcf_9))) {
		return;
	}
	r_specialization &= ~(p_pcf_4 | p_pcf_9);
	if (p_quality >= RSE::SHADOW_QUALITY_SOFT_MEDIUM) {
		r_specialization |= p_pcf_9;
	} else if (p_quality >= RSE::SHADOW_QUALITY_SOFT_VERY_LOW) {
		r_specialization |= p_pcf_4;
	}
}

bool ShaderWarmupGLES3::filter_program(const String &p_shader, uint32_t p_variant, uint64_t &r_specialization, const DeviceTraits &p_device) {
	if (p_shader == "CanvasShaderGLES3") {
		// Without float colour buffers, 2D shadows are packed into RGBA.
		r_specialization &= ~uint64_t(CanvasShaderGLES3::USE_RGBA_SHADOWS);
		if (!p_device.float_textures) {
			r_specialization |= CanvasShaderGLES3::USE_RGBA_SHADOWS;
		}
		return true;
	}
	if (p_shader != "SceneShaderGLES3") {
		return true;
	}
	const bool depth = p_variant == SceneShaderGLES3::MODE_DEPTH || p_variant == SceneShaderGLES3::MODE_DEPTH_INSTANCING;
	if (depth && !p_device.depth_prepass && !(r_specialization & (SceneShaderGLES3::RENDER_SHADOWS | SceneShaderGLES3::RENDER_MATERIAL))) {
		return false; // A depth pre-pass program, on a GPU that draws none.
	}
	// The shadow filters follow project settings, which may differ on this device: omni and spot lights take the
	// positional one, the sun the directional one. One program can have both.
	_set_shadow_filter(r_specialization, p_device.positional_shadow_quality, SceneShaderGLES3::SHADOW_MODE_PCF_4, SceneShaderGLES3::SHADOW_MODE_PCF_9);
	_set_shadow_filter(r_specialization, p_device.directional_shadow_quality, SceneShaderGLES3::SUN_SHADOW_PCF_4, SceneShaderGLES3::SUN_SHADOW_PCF_9);
	return true;
}

void ShaderWarmupGLES3::record_bind(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	_add_program(_version_in(recorded, recorded_index, p_shader, p_version), p_variant, int64_t(p_specialization), Engine::get_singleton()->get_frames_drawn() < START_FRAMES);
}

String ShaderWarmupGLES3::get_memory_key(uint64_t p_project) {
	// The templates of the shaders and the GPU are part of `base_sha256`.
	Vector<String> shaders;
	for (const KeyValue<String, LocalVector<ShaderGLES3 *>> &E : shaders_by_name) {
		for (const ShaderGLES3 *sh : E.value) {
			shaders.push_back(E.key + ":" + sh->base_sha256);
		}
	}
	shaders.sort();
	return (String(GODOT_VERSION_FULL_BUILD) + "|" + GODOT_VERSION_HASH + "|" + String::num_uint64(p_project) + "|" + String("|").join(shaders)).sha256_text();
}

PackedByteArray ShaderWarmupGLES3::encode_memory(const String &p_key, const PackedByteArray &p_list) {
	const CharString key = p_key.utf8();
	PackedByteArray out;
	out.resize(12 + key.length() + p_list.size());
	uint8_t *w = out.ptrw();
	for (int i = 0; i < 4; i++) {
		w[i] = MEMORY_MAGIC[i];
	}
	encode_uint32(MEMORY_FORMAT_VERSION, w + 4);
	encode_uint32(uint32_t(key.length()), w + 8);
	memcpy(w + 12, key.get_data(), key.length());
	if (!p_list.is_empty()) {
		memcpy(w + 12 + key.length(), p_list.ptr(), p_list.size());
	}
	return out;
}

PackedByteArray ShaderWarmupGLES3::decode_memory(const String &p_key, const PackedByteArray &p_bytes) {
	const CharString key = p_key.utf8();
	const int64_t header = 12 + key.length();
	if (p_bytes.size() <= header || p_bytes.size() > header + MEMORY_MAX_BYTES) {
		return PackedByteArray();
	}
	const uint8_t *r = p_bytes.ptr();
	if (memcmp(r, MEMORY_MAGIC, 4) != 0 || decode_uint32(r + 4) != MEMORY_FORMAT_VERSION || decode_uint32(r + 8) != uint32_t(key.length()) || memcmp(r + 12, key.get_data(), key.length()) != 0) {
		return PackedByteArray();
	}
	return p_bytes.slice(header);
}

PackedByteArray ShaderWarmupGLES3::cap_list(const PackedByteArray &p_list, int p_max_programs, int p_max_bytes) {
	LocalVector<ListVersion> versions;
	if (!_decode(p_list, versions)) {
		return PackedByteArray();
	}
	return _cap(versions, p_max_programs, p_max_bytes);
}

PackedByteArray ShaderWarmupGLES3::remember_start(const String &p_path, const String &p_key) {
	memory.clear();
	memory_index.clear();
	memory_path = p_path;
	memory_key = p_key;
	memory_dirty = false;
	ShaderGLES3::remember_binds = true;

	PackedByteArray previous;
	if (FileAccess::exists(p_path)) {
		previous = decode_memory(p_key, FileAccess::get_file_as_bytes(p_path));
	}
	if (previous.is_empty() || !_decode(previous, memory)) {
		memory.clear();
		return PackedByteArray();
	}
	for (uint32_t i = 0; i < memory.size(); i++) {
		memory_index[memory[i].shader + "/" + memory[i].key] = i;
	}
	return previous;
}

void ShaderWarmupGLES3::remember_bind(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	ListVersion &v = _version_in(memory, memory_index, p_shader, p_version);
	const int before = v.programs.size();
	_add_program(v, p_variant, int64_t(p_specialization), false);
	if (v.programs.size() == before) {
		return; // Remembered already, and needed before the replay reached it.
	}
	memory_last_usec = OS::get_singleton()->get_ticks_usec();
	if (!memory_dirty) {
		memory_dirty = true;
		memory_first_usec = memory_last_usec;
	}
}

void ShaderWarmupGLES3::save_memory(bool p_now) {
	if (!memory_dirty) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (!p_now && now - memory_last_usec < MEMORY_QUIET_USEC && now - memory_first_usec < MEMORY_LATEST_USEC) {
		return;
	}
	memory_dirty = false;
	const uint32_t versions = memory.size();
	const PackedByteArray list_bytes = _cap(memory, MEMORY_MAX_PROGRAMS, MEMORY_MAX_BYTES);
	if (memory.size() != versions) {
		memory_index.clear();
		for (uint32_t i = 0; i < memory.size(); i++) {
			memory_index[memory[i].shader + "/" + memory[i].key] = i;
		}
	}
	Ref<FileAccess> f = FileAccess::open(memory_path, FileAccess::WRITE);
	if (f.is_null()) {
		print_verbose("[ShaderWarmup] Cannot write \"" + memory_path + "\": the next start will not know what this run compiled.");
		return;
	}
	f->store_buffer(encode_memory(memory_key, list_bytes));
	print_line(vformat("[ShaderWarmup] Remembered %d shader programs for the next start (%d KiB).", _count_in(memory), (list_bytes.size() + 1023) / 1024));
}

PackedByteArray ShaderWarmupGLES3::get_record() {
	if (recorded.is_empty()) {
		return PackedByteArray();
	}
	return _encode(recorded);
}

Error ShaderWarmupGLES3::save_record(const String &p_path) {
	PackedByteArray bytes = get_record();
	ERR_FAIL_COND_V_MSG(bytes.is_empty(), ERR_UNAVAILABLE, "No shader programs were recorded.");
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK, err, "Cannot write the shader program list \"" + p_path + "\".");
	f->store_buffer(bytes);
	return OK;
}

PackedByteArray ShaderWarmupGLES3::merge_lists(const Vector<PackedByteArray> &p_lists, bool p_all_at_start) {
	LocalVector<ListVersion> merged;
	HashMap<String, uint32_t> index;
	for (const PackedByteArray &bytes : p_lists) {
		LocalVector<ListVersion> versions;
		if (!_decode(bytes, versions)) {
			continue;
		}
		for (const ListVersion &v : versions) {
			const String id = v.shader + "/" + v.key;
			HashMap<String, uint32_t>::Iterator it = index.find(id);
			if (it == index.end()) {
				index[id] = merged.size();
				merged.push_back(v);
			} else {
				for (int i = 0; i + 1 < v.programs.size(); i += 2) {
					_add_program(merged[it->value], v.programs[i], v.programs[i + 1], v.start[i / 2]);
				}
			}
		}
	}
	if (merged.is_empty()) {
		return PackedByteArray();
	}
	if (p_all_at_start) {
		for (ListVersion &v : merged) {
			v.start.fill(1);
		}
	}
	return _encode(merged);
}

PackedByteArray ShaderWarmupGLES3::make_list(const Array &p_versions) {
	LocalVector<ListVersion> versions;
	for (const Variant &e : p_versions) {
		Dictionary d = e;
		ListVersion v;
		v.shader = d.get("shader", String());
		v.key = d.get("key", String());
		v.payload = d.get("payload", Dictionary());
		PackedInt64Array programs = d.get("programs", PackedInt64Array());
		PackedByteArray start = d.get("start", PackedByteArray());
		for (int i = 0; i + 1 < programs.size(); i += 2) {
			_add_program(v, programs[i], programs[i + 1], i / 2 < start.size() && start[i / 2]);
		}
		versions.push_back(v);
	}
	return _encode(versions);
}

Array ShaderWarmupGLES3::read_list(const PackedByteArray &p_list) {
	Array out;
	LocalVector<ListVersion> versions;
	if (!_decode(p_list, versions)) {
		return out;
	}
	for (const ListVersion &v : versions) {
		Dictionary d;
		d["shader"] = v.shader;
		d["key"] = v.key;
		d["payload"] = v.payload;
		PackedInt64Array programs;
		for (int64_t p : v.programs) {
			programs.push_back(p);
		}
		d["programs"] = programs;
		d["start"] = PackedByteArray(v.start);
		out.push_back(d);
	}
	return out;
}

int ShaderWarmupGLES3::count_programs(const PackedByteArray &p_list) {
	LocalVector<ListVersion> versions;
	if (!_decode(p_list, versions)) {
		return 0;
	}
	int count = 0;
	for (const ListVersion &v : versions) {
		count += v.programs.size() / 2;
	}
	return count;
}

int ShaderWarmupGLES3::count_start_programs(const PackedByteArray &p_list) {
	LocalVector<ListVersion> versions;
	if (!_decode(p_list, versions)) {
		return 0;
	}
	int count = 0;
	for (const ListVersion &v : versions) {
		for (uint8_t s : v.start) {
			count += s ? 1 : 0;
		}
	}
	return count;
}

void ShaderWarmupGLES3::shader_registered(ShaderGLES3 *p_shader) {
	LocalVector<ShaderGLES3 *> &v = shaders_by_name[p_shader->get_name()];
	if (!v.has(p_shader)) {
		v.push_back(p_shader);
	}
}

void ShaderWarmupGLES3::shader_unregistered(ShaderGLES3 *p_shader) {
	HashMap<String, LocalVector<ShaderGLES3 *>>::Iterator it = shaders_by_name.find(p_shader->get_name());
	if (it == shaders_by_name.end()) {
		return;
	}
	it->value.erase(p_shader);
	// Its hidden versions go with it.
	LocalVector<String> gone;
	for (KeyValue<String, Holder> &E : hidden) {
		if (E.value.shader == p_shader) {
			_release_hidden_version(p_shader, E.value.version);
			gone.push_back(E.key);
		}
	}
	for (const String &g : gone) {
		hidden.erase(g);
	}
	for (uint32_t i = 0; i < list_shaders.size(); i++) {
		if (list_shaders[i] == p_shader) {
			list_shaders[i] = nullptr;
		}
	}
	for (uint32_t i = next_job; i < jobs.size(); i++) {
		if (jobs[i].shader == p_shader) {
			jobs[i].shader = nullptr;
		}
	}
	for (uint32_t i = 0; i < in_flight.size(); i++) {
		if (jobs[in_flight[i]].shader == p_shader) {
			jobs[in_flight[i]].shader = nullptr;
		}
	}
}

void ShaderWarmupGLES3::version_set(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version) {
	HashMap<String, Holder>::Iterator it = hidden.find(_shader_id(p_shader, p_shader->_version_get_key(p_version)));
	if (it == hidden.end()) {
		return;
	}
	// The game has made the version a list entry compiled ahead: it takes hold of the same programs.
	p_shader->_acquire_programs(p_version);
	if (!it->value.adopted) {
		it->value.adopted = true;
		versions_adopted++;
	}
	if (_jobs_done()) {
		_release_hidden_version(p_shader, it->value.version);
		hidden.remove(it);
		if (hidden.is_empty()) {
			tracking = false;
		}
	}
}

uint64_t ShaderWarmupGLES3::miss_begin() {
	return OS::get_singleton()->get_ticks_usec();
}

void ShaderWarmupGLES3::miss_end(ShaderGLES3 *p_shader, uint32_t p_variant, uint64_t p_specialization, uint64_t p_begin) {
	const uint64_t took = OS::get_singleton()->get_ticks_usec() - p_begin;
	miss_count++;
	miss_usec += took;
	print_verbose(vformat("[ShaderWarmup] compiled on the spot: %s variant %d specialization %d, %.1f ms", p_shader->get_name(), p_variant, int64_t(p_specialization), took / 1000.0));
}

bool ShaderWarmupGLES3::start(const PackedByteArray &p_list, const PackedByteArray &p_remembered) {
	_reset_replay();
	if (!_decode(p_list, list)) {
		list.clear();
	}
	// What is remembered and the list does not hold joins it, marked (2) to be compiled behind the game after the list's
	// own, which so compile no later than without a memory.
	LocalVector<ListVersion> remembered;
	if (!p_remembered.is_empty() && _decode(p_remembered, remembered)) {
		HashMap<String, uint32_t> index;
		for (uint32_t i = 0; i < list.size(); i++) {
			index[list[i].shader + "/" + list[i].key] = i;
		}
		for (const ListVersion &v : remembered) {
			const String id = v.shader + "/" + v.key;
			HashMap<String, uint32_t>::Iterator it = index.find(id);
			if (it == index.end()) {
				index[id] = list.size();
				list.push_back(v);
				list[list.size() - 1].start.fill(2);
				continue;
			}
			ListVersion &into = list[it->value];
			for (int i = 0; i + 1 < v.programs.size(); i += 2) {
				const int before = into.programs.size();
				_add_program(into, v.programs[i], v.programs[i + 1], false);
				if (into.programs.size() != before) {
					into.start.write[into.start.size() - 1] = 2;
				}
			}
		}
	}
	if (list.is_empty()) {
		_reset_replay();
		return false;
	}
	// The versions the game has made by now take hold of their programs: what the list compiles for them is theirs.
	for (KeyValue<String, LocalVector<ShaderGLES3 *>> &S : shaders_by_name) {
		for (ShaderGLES3 *sh : S.value) {
			for (const RID &rid : sh->version_owner.get_owned_list()) {
				ShaderGLES3::Version *v = sh->version_owner.get_or_null(rid);
				if (v) {
					sh->_acquire_programs(v);
				}
			}
		}
	}
	DeviceTraits device;
	const GLES3::Config *config = GLES3::Config::get_singleton();
	device.depth_prepass = config->use_depth_prepass;
	device.float_textures = config->float_texture_supported;
	device.positional_shadow_quality = RenderingServer::get_shadow_setting("rendering/lights_and_shadows/positional_shadow/soft_shadow_filter_quality", RSE::SHADOW_QUALITY_HARD);
	device.directional_shadow_quality = RenderingServer::get_shadow_setting("rendering/lights_and_shadows/directional_shadow/soft_shadow_filter_quality", RSE::SHADOW_QUALITY_HARD);
	LocalVector<Job> later;
	LocalVector<Job> remembered_jobs;

	list_shaders.resize(list.size());
	for (uint32_t i = 0; i < list.size(); i++) {
		list_shaders[i] = nullptr;
		HashMap<String, LocalVector<ShaderGLES3 *>>::Iterator it = shaders_by_name.find(list[i].shader);
		if (it == shaders_by_name.end() || it->value.is_empty()) {
			continue;
		}
		ShaderGLES3 *sh = it->value[0];
		list_shaders[i] = sh;
		const uint64_t max_bits = sh->specialization_count >= 64 ? ~uint64_t(0) : ((uint64_t(1) << sh->specialization_count) - 1);
		for (int p = 0; p + 1 < list[i].programs.size(); p += 2) {
			const int64_t variant = list[i].programs[p];
			uint64_t spec = uint64_t(list[i].programs[p + 1]);
			if (variant < 0 || variant >= sh->variant_count || (spec & ~max_bits) != 0 || !filter_program(list[i].shader, variant, spec, device)) {
				continue;
			}
			Job j;
			j.version = i;
			j.shader = sh;
			j.variant = variant;
			j.specialization = spec;
			j.start = list[i].start[p / 2] == 1;
			(j.start ? jobs : list[i].start[p / 2] == 2 ? remembered_jobs
														: later)
					.push_back(j);
		}
	}
	// The game waits for the first ones.
	start_count = jobs.size();
	for (const Job &j : later) {
		jobs.push_back(j);
	}
	for (const Job &j : remembered_jobs) {
		jobs.push_back(j);
	}
	if (!remembered_jobs.is_empty()) {
		print_line(vformat("[ShaderWarmup] %d shader programs remembered from earlier runs, compiled behind the game.", remembered_jobs.size()));
	}
	next_job = 0;
	jobs_done = 0;
	programs_compiled = 0;
	programs_failed = 0;
	programs_present = 0;
	versions_adopted = 0;
	peak_in_flight = 0;
	longest_step_usec = 0;
	summary_printed = false;
	started_usec = OS::get_singleton()->get_ticks_usec();
	finished_usec = 0;
	start_finished_usec = 0;
	compiled_at_start = 0;
	tracking = !jobs.is_empty();
	holding = !jobs.is_empty();
	behind = false;
	if (jobs.is_empty()) {
		_reset_replay();
		return false;
	}
	return true;
}

bool ShaderWarmupGLES3::start_from_file(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return false;
	}
	return start(FileAccess::get_file_as_bytes(p_path));
}

bool ShaderWarmupGLES3::step(double p_budget_ms) {
	if (!holding && !behind) {
		return true;
	}
	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	const uint64_t budget_usec = uint64_t(p_budget_ms * 1000.0);

	// Collect what the browser has finished, oldest first.
	for (uint32_t i = 0; i < in_flight.size();) {
		if (!_finish_job(in_flight[i])) {
			i++;
			continue;
		}
		jobs_done++;
		in_flight.remove_at(i);
	}

	// Start more until the budget is spent: all the game waits for, then the others. Behind the game, one a frame and
	// few at once, so the browser's compiler leaves it frames. Without a way to ask whether a program is done, each is
	// read at once.
	const uint32_t end = holding ? start_count : jobs.size();
	const uint32_t limit = holding ? max_in_flight : MIN(max_in_flight, MAX_BEHIND_IN_FLIGHT);
	while (next_job < end && in_flight.size() < limit && OS::get_singleton()->get_ticks_usec() - begin < budget_usec) {
		const uint32_t index = next_job++;
		if (!jobs[index].shader) {
			jobs_done++;
			continue;
		}
		const uint32_t pending = in_flight.size();
		_start_job(index);
		if (in_flight.size() > pending && _finish_job(index)) {
			// Nothing to overlap with (or it was quick).
			jobs_done++;
			in_flight.remove_at(in_flight.size() - 1);
		}
		if (!holding) {
			break;
		}
	}

	if (holding) {
		longest_step_usec = MAX(longest_step_usec, OS::get_singleton()->get_ticks_usec() - begin);
		if (next_job < start_count || !in_flight.is_empty()) {
			return false;
		}
		holding = false;
		behind = true;
		start_finished_usec = OS::get_singleton()->get_ticks_usec();
		compiled_at_start = programs_compiled;
	}

	if (_jobs_done()) {
		behind = false;
		finished_usec = OS::get_singleton()->get_ticks_usec();
		if (summary_printed && jobs.size() > start_count) {
			print_line(vformat("[ShaderWarmup] Compiled %d more behind the game in %.0f ms.", programs_compiled - compiled_at_start, (finished_usec - start_finished_usec) / 1000.0));
		}
		_release_after_replay();
		if (hidden.is_empty()) {
			tracking = false;
		}
	}
	return true;
}

void ShaderWarmupGLES3::drop_behind() {
	if (behind) {
		jobs.resize(MAX(next_job, start_count));
	}
}

int ShaderWarmupGLES3::get_total() {
	return start_count;
}

int ShaderWarmupGLES3::get_done() {
	return MIN(jobs_done, start_count);
}

void ShaderWarmupGLES3::finalize() {
	save_memory(true);
	ShaderGLES3::remember_binds = false;
	memory.reset();
	memory_index.clear();
	memory_path = String();
	memory_key = String();
	_reset_replay();
	recorded.clear();
	recorded.reset();
	recorded_index.clear();
	shaders_by_name.clear();
	tracking = false;
	holding = false;
	behind = false;
	recording = false;
	ShaderGLES3::record_binds = false;
}

void ShaderWarmupGLES3::print_summary() {
	if (summary_printed) {
		return;
	}
	summary_printed = true;
	if (started_usec != 0 && start_finished_usec != 0 && start_count > 0) {
		print_line(vformat("[ShaderWarmup] Compiled %d shader programs in %.0f ms before the game started (%d already there, %d failed), %d left to compile behind it.", compiled_at_start, (start_finished_usec - started_usec) / 1000.0, programs_present, programs_failed, jobs.size() > next_job ? jobs.size() - next_job + in_flight.size() : in_flight.size()));
		print_line(vformat("[ShaderWarmup] At most %d programs compiling at once; longest hold of the main thread %.1f ms.", peak_in_flight, longest_step_usec / 1000.0));
	}
	if (started_usec != 0 || recording) {
		print_line(vformat("[ShaderWarmup] Programs compiled on the spot while the game ran: %d, %.0f ms in all. Versions that took ahead-of-time programs over: %d, still waiting for their game's shader: %d.", miss_count, miss_usec / 1000.0, versions_adopted, hidden.size()));
	}
}

#endif // GLES3_ENABLED
