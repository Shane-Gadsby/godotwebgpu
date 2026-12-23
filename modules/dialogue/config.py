def can_build(env, platform):
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "DialogueImporter",
        "DialogueLocalisation",
        "DialogueResource",
        "DialogueRunner",
        "DialogueVoiceBank",
    ]


def get_doc_path():
    return "doc_classes"
