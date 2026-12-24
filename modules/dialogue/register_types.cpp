/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "dialogue_actor.h"
#include "dialogue_barks.h"
#include "dialogue_lipsync.h"
#include "dialogue_lipsync_track.h"
#include "dialogue_localisation.h"
#include "dialogue_resource.h"
#include "dialogue_runner.h"
#include "dialogue_staging.h"
#include "dialogue_voice_bank.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "dialogue_diff.h"
#include "dialogue_fuzz.h"
#include "dialogue_import.h"

#include "editor/dialogue_editor.h"
#endif

static DialogueBarks *dialogue_barks = nullptr;
static Ref<ResourceFormatLoaderDialogue> resource_loader_dialogue;
static Ref<ResourceFormatSaverDialogue> resource_saver_dialogue;

void initialize_dialogue_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
#ifdef TOOLS_ENABLED // The tools are not in an export template (SCsub).
		GDREGISTER_ABSTRACT_CLASS(DialogueDiff);
		GDREGISTER_CLASS(DialogueFuzzer);
		GDREGISTER_ABSTRACT_CLASS(DialogueImporter);
#endif
		GDREGISTER_CLASS(DialogueResource);
		GDREGISTER_CLASS(DialogueRunner);
		GDREGISTER_CLASS(DialogueVoiceBank);
		GDREGISTER_ABSTRACT_CLASS(DialogueLocalisation);
		GLOBAL_DEF(PropertyInfo(Variant::STRING, "dialogue/voice/folder", PROPERTY_HINT_DIR), "res://dialogue/voice");
		GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, "dialogue/analytics/variables"), PackedStringArray());
		GDREGISTER_INTERNAL_CLASS(DialogueScope);
		GDREGISTER_CLASS(DialogueActor);
		GDREGISTER_CLASS(DialogueStaging);
		GDREGISTER_CLASS(DialogueLipSyncTrack);
		GDREGISTER_CLASS(DialogueLipSync);
		GDREGISTER_ABSTRACT_CLASS(DialogueBarks); // One exists: the singleton, so a script cannot make another.
		GDREGISTER_INTERNAL_CLASS(DialogueBarksHost);
		dialogue_barks = memnew(DialogueBarks);
		Engine::get_singleton()->add_singleton(Engine::Singleton("DialogueBarks", DialogueBarks::get_singleton()));

		resource_loader_dialogue.instantiate();
		ResourceLoader::add_resource_format_loader(resource_loader_dialogue);
		resource_saver_dialogue.instantiate();
		ResourceSaver::add_resource_format_saver(resource_saver_dialogue);
	}
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		DialogueEditor::initialize();
	}
#endif
}

void uninitialize_dialogue_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (dialogue_barks) {
			Engine::get_singleton()->remove_singleton("DialogueBarks");
			memdelete(dialogue_barks);
			dialogue_barks = nullptr;
		}
		ResourceLoader::remove_resource_format_loader(resource_loader_dialogue);
		resource_loader_dialogue.unref();
		ResourceSaver::remove_resource_format_saver(resource_saver_dialogue);
		resource_saver_dialogue.unref();
	}
}
