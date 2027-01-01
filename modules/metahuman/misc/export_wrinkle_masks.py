"""Exports the MetaHuman wrinkle region masks and pore maps from your own Unreal Engine install, for the Godot importer.

The wrinkle masks say where on the face each of the rig's 41 wrinkle and blood flow weights acts. The pore mask says
which parts of the face have which kind of pores (and where the lips are), and the four pore maps are those kinds, as
Unreal's Scalable Normals skin material uses them. All are the same for every MetaHuman, they are Epic's content (so
Godot cannot ship them), and no MetaHuman export contains them.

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
PORE_FOLDER = "/MetaHumanCharacter/Lookdev_UHM/Skin/Textures/Scalable_Normals/"
# The importer's `PORE_MAPS`.
PORE_MAPS = [
    "T_Pores_PoreMask",
    "T_Pores_Neutral_Normal3C",
    "T_Pores_Vertical_Normal3C",
    "T_Pores_Nose_Normal3C",
    "T_Pores_Horizontal_Normal3C",
]


def export(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    for path in [FOLDER + name for name in MASKS] + [PORE_FOLDER + name for name in PORE_MAPS]:
        name = path.rsplit("/", 1)[1]
        texture = unreal.load_asset(path)
        if texture is None:
            raise RuntimeError(f"No asset {path}: is the MetaHuman Creator plugin enabled?")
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
