"""Exports the MetaHuman wrinkle region masks from your own Unreal Engine install, for the Godot importer.

The masks say where on the face each of the rig's 41 wrinkle and blood flow weights acts. They are the same for every
MetaHuman, they are Epic's content (so Godot cannot ship them), and no MetaHuman export contains them.

Run it in Unreal Engine (5.6 or later) with the "MetaHuman Creator" and "Python Editor Script Plugin" plugins enabled,
from any project, with the folder to write to (by default the importer looks in `res://metahuman_wrinkle_masks`):

    UnrealEditor-Cmd <project.uproject> -run=pythonscript -script="<path>/export_wrinkle_masks.py <output folder>"

Then reimport `head.dna`.
"""

import os
import sys

import unreal

FOLDER = "/MetaHumanCharacter/Lookdev_UHM/Skin/Textures/Skin_Animated/"
# The slices of T_head_wm_msk_Array, in order: the importer's `WRINKLE_MASKS`.
MASKS = [
    "T_head_wm1_msk_01",
    "T_head_wm1_msk_02",
    "T_head_wm1_msk_03",
    "T_head_wm1_msk_04a",
    "T_head_wm2_msk_01",
    "T_head_wm2_msk_02",
    "T_head_wm2_msk_03a",
    "T_head_wm3_msk_01",
    "T_head_wm3_msk_02",
    "T_head_wm13_msk_01",
]


def export(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    for name in MASKS:
        texture = unreal.load_asset(FOLDER + name)
        if texture is None:
            raise RuntimeError("No asset %s: is the MetaHuman Creator plugin enabled?" % (FOLDER + name))
        task = unreal.AssetExportTask()
        task.object = texture
        task.filename = os.path.join(out_dir, name + ".png")
        task.automated = True
        task.replace_identical = True
        task.prompt = False
        if not unreal.Exporter.run_asset_export_task(task):
            raise RuntimeError("Could not export " + name)


if len(sys.argv) < 2:
    raise RuntimeError('Give the output folder: -script="export_wrinkle_masks.py <folder>"')
export(sys.argv[1])
