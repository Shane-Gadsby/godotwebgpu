def can_build(env, platform):
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "DialogueActor",
        "DialogueBarks",
        "DialogueResource",
        "DialogueRunner",
    ]


def get_doc_path():
    return "doc_classes"
