def can_build(env, platform):
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "DialogueActor",
        "DialogueBarks",
        "DialogueCodeHighlighter",
        "DialogueCodeProblems",
        "DialogueDiff",
        "DialogueFuzzer",
        "DialogueImporter",
        "DialogueLipSync",
        "DialogueLipSyncTrack",
        "DialogueLocalisation",
        "DialogueResource",
        "DialogueRunner",
        "DialogueStaging",
        "DialogueVoiceBank",
    ]


def get_doc_path():
    return "doc_classes"
