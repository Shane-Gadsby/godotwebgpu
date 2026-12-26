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

#include "core/io/compression.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/variant/variant_utility.h"
#include "drivers/gles3/storage/config.h"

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
		for (int i = 0; i + 1 < programs.size(); i += 2) {
			v.programs.push_back(programs[i]);
			v.programs.push_back(programs[i + 1]);
		}
		r_versions.push_back(v);
	}
	return true;
}

void _add_program(ListVersion &r_version, int64_t p_variant, int64_t p_specialization) {
	for (int i = 0; i + 1 < r_version.programs.size(); i += 2) {
		if (r_version.programs[i] == p_variant && r_version.programs[i + 1] == p_specialization) {
			return;
		}
	}
	r_version.programs.push_back(p_variant);
	r_version.programs.push_back(p_specialization);
}

// The run's own recording.
LocalVector<ListVersion> recorded;
HashMap<String, uint32_t> recorded_index;

ListVersion &_recorded_version(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version) {
	const String key = p_shader->_version_get_key(p_version);
	const String id = p_shader->get_name() + "/" + key;
	HashMap<String, uint32_t>::Iterator it = recorded_index.find(id);
	if (it != recorded_index.end()) {
		return recorded[it->value];
	}
	ListVersion v;
	v.shader = p_shader->get_name();
	v.key = key;
	v.payload = _payload_of(p_version);
	recorded_index[id] = recorded.size();
	recorded.push_back(v);
	return recorded[recorded.size() - 1];
}

// Replaying.
struct Job {
	uint32_t version = 0; // Index into `list`.
	ShaderGLES3 *shader = nullptr;
	uint32_t variant = 0;
	uint64_t specialization = 0;
};

struct InFlight {
	uint32_t job = 0;
	ShaderGLES3::Version::Specialization spec;
};

LocalVector<ListVersion> list;
LocalVector<ShaderGLES3 *> list_shaders; // Per list version: the shader it belongs to, or null.
LocalVector<Job> jobs;
LocalVector<InFlight> in_flight;
uint32_t next_job = 0;
uint32_t jobs_done = 0;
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

bool _has_program(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	const ShaderGLES3::Version::Programs *programs = p_version->programs;
	return !programs->variants.is_empty() && programs->variants[p_variant].has(p_specialization);
}

void _finish_job(InFlight &p_flight) {
	const Job &job = jobs[p_flight.job];
	ShaderGLES3 *shader = job.shader;
	ShaderGLES3::Version *version = _resolve(job, false);
	if (!version) {
		// The shader went while its program compiled.
		shader->_delete_specialization(p_flight.spec);
		return;
	}
	shader->_compile_finish(p_flight.spec, job.variant, version, job.specialization);
	if (!p_flight.spec.ok) {
		programs_failed++;
		return;
	}
	ShaderGLES3::Version::Programs *programs = version->programs;
	if (programs->variants.is_empty()) {
		programs->variants.resize(shader->variant_count);
	}
	if (programs->variants[job.variant].has(job.specialization)) {
		// The game compiled it first.
		shader->_delete_specialization(p_flight.spec);
		return;
	}
	programs->variants[job.variant].insert(job.specialization, p_flight.spec);
	programs_compiled++;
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
}

bool _jobs_done() {
	return next_job >= jobs.size() && in_flight.is_empty();
}

} //namespace

void ShaderWarmupGLES3::record_bind(ShaderGLES3 *p_shader, ShaderGLES3::Version *p_version, uint32_t p_variant, uint64_t p_specialization) {
	_add_program(_recorded_version(p_shader, p_version), p_variant, int64_t(p_specialization));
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

PackedByteArray ShaderWarmupGLES3::merge_lists(const Vector<PackedByteArray> &p_lists) {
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
					_add_program(merged[it->value], v.programs[i], v.programs[i + 1]);
				}
			}
		}
	}
	if (merged.is_empty()) {
		return PackedByteArray();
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
		for (int i = 0; i + 1 < programs.size(); i += 2) {
			_add_program(v, programs[i], programs[i + 1]);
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
		if (jobs[in_flight[i].job].shader == p_shader) {
			jobs[in_flight[i].job].shader = nullptr;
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

bool ShaderWarmupGLES3::start(const PackedByteArray &p_list) {
	_reset_replay();
	if (!_decode(p_list, list)) {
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
			const uint64_t spec = uint64_t(list[i].programs[p + 1]);
			if (variant < 0 || variant >= sh->variant_count || (spec & ~max_bits) != 0) {
				continue;
			}
			Job j;
			j.version = i;
			j.shader = sh;
			j.variant = variant;
			j.specialization = spec;
			jobs.push_back(j);
		}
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
	tracking = !jobs.is_empty();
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
	if (!tracking && jobs.is_empty()) {
		return true;
	}
	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	const uint64_t budget_usec = uint64_t(p_budget_ms * 1000.0);

	// Collect what the browser has finished, oldest first. Reading a finished program still waits on the browser's GPU
	// process (its link tables, its uniforms), and many finish together: one step reads for `FINISH_BUDGET_MS` at most.
	const uint64_t finish_budget_usec = MAX(budget_usec, uint64_t(FINISH_BUDGET_MS * 1000.0));
	uint32_t finished = 0;
	for (uint32_t i = 0; i < in_flight.size();) {
		InFlight &f = in_flight[i];
		ShaderGLES3 *sh = jobs[f.job].shader;
		if (sh && !sh->_compile_is_complete(f.spec)) {
			i++;
			continue;
		}
		if (sh) {
			if (finished > 0 && OS::get_singleton()->get_ticks_usec() - begin >= finish_budget_usec) {
				break;
			}
			_finish_job(f);
			finished++;
		}
		jobs_done++;
		in_flight.remove_at(i);
	}

	// Start more until the budget is spent, and as many as were read in any case, so reading does not let the compiler
	// run dry. Without a way to ask whether a program is done, each is read at once.
	// The budget does not see what a start costs: the browser's GPU process translates and links it later, on the thread
	// that answers the next step's first question, which waits for all of it. So few are queued in one step.
	uint32_t queued = 0;
	while (next_job < jobs.size() && in_flight.size() < max_in_flight && queued < MAX_QUEUED_PER_STEP && (queued < finished || OS::get_singleton()->get_ticks_usec() - begin < budget_usec)) {
		const Job &job = jobs[next_job];
		const uint32_t index = next_job++;
		ShaderGLES3 *sh = job.shader;
		if (!sh) {
			jobs_done++;
			continue;
		}
		ShaderGLES3::Version *version = _resolve(job, true);
		if (_has_program(sh, version, job.variant, job.specialization)) {
			programs_present++;
			jobs_done++;
			continue;
		}
		InFlight f;
		f.job = index;
		sh->_compile_begin(f.spec, job.variant, version, job.specialization);
		in_flight.push_back(f);
		peak_in_flight = MAX(peak_in_flight, in_flight.size());
		if (sh->_compile_is_complete(f.spec)) {
			// Nothing to overlap with (or it was quick): read it now.
			InFlight &back = in_flight[in_flight.size() - 1];
			_finish_job(back);
			jobs_done++;
			in_flight.remove_at(in_flight.size() - 1);
		} else {
			queued++;
		}
	}
	if (queued > 0) {
		// A question the browser has to answer, so that it works through what was just queued before this step ends.
		// Sending it (`glFlush()`) is not enough: while the page is redrawing, the GPU process leaves the calls waiting,
		// and the step that reads the first finished program then waits for several steps' worth of them.
		glGetError();
	}

	longest_step_usec = MAX(longest_step_usec, OS::get_singleton()->get_ticks_usec() - begin);

	const bool done = _jobs_done();
	if (done && finished_usec == 0) {
		finished_usec = OS::get_singleton()->get_ticks_usec();
		_release_after_replay();
		if (hidden.is_empty()) {
			tracking = false;
		}
	}
	return done;
}

int ShaderWarmupGLES3::get_total() {
	return jobs.size();
}

int ShaderWarmupGLES3::get_done() {
	return jobs_done;
}

void ShaderWarmupGLES3::finalize() {
	_reset_replay();
	recorded.clear();
	recorded.reset();
	recorded_index.clear();
	shaders_by_name.clear();
	tracking = false;
	recording = false;
	ShaderGLES3::record_binds = false;
}

void ShaderWarmupGLES3::print_summary() {
	if (summary_printed) {
		return;
	}
	summary_printed = true;
	if (started_usec != 0 && finished_usec != 0) {
		print_line(vformat("[ShaderWarmup] Compiled %d shader programs in %.0f ms before the game started (%d already there, %d failed).", programs_compiled, (finished_usec - started_usec) / 1000.0, programs_present, programs_failed));
		print_line(vformat("[ShaderWarmup] At most %d programs compiling at once; longest hold of the main thread %.1f ms.", peak_in_flight, longest_step_usec / 1000.0));
	}
	if (started_usec != 0 || recording) {
		print_line(vformat("[ShaderWarmup] Programs compiled on the spot while the game ran: %d, %.0f ms in all. Versions that took ahead-of-time programs over: %d, still waiting for their game's shader: %d.", miss_count, miss_usec / 1000.0, versions_adopted, hidden.size()));
	}
}

#endif // GLES3_ENABLED
