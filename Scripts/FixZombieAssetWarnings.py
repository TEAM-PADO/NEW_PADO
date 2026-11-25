"""Zombie asset warnings found in the 11-20 review (approval: carcass §30 ⑳). Run in the PADO editor:
  py ".../Scripts/FixZombieAssetWarnings.py"            -> all steps
  py ".../Scripts/FixZombieAssetWarnings.py" physmat     -> one step (physmat | physique | mirror)
- physmat: PHYS_Zombie (Zombie pack) references /Game/Zombie/Materials/PhysMat_Flesh, which was not migrated with the pack
  ("dependent package not available" on every load). Creates that physical material (engine defaults) at the same path.
- physique: ABP_Zombie_Elite_Physique (copy of the hunch post process) keeps limb Modify Bone nodes whose scale was turned
  off, so they modify nothing and warn on every compile. Removes nodes with every mode set to Ignore, reconnecting the chain.
- mirror: MDT_Zombie is 'out of date with its skeleton'. Re-syncs it with the skeleton (console command
  PD.Zombie.RefreshMirrorTable, editor-only C++) and saves it.
"""
import sys
import traceback
import unreal

TAG = "[ZombieAssetFix]"
assets = unreal.EditorAssetLibrary
STEPS = set(arg for raw in sys.argv[1:] for arg in raw.split("+")) or {"physmat", "physique", "mirror"}
PHYSMAT = "/Game/Zombie/Materials/PhysMat_Flesh"
PHYSIQUE = "/Game/PADO/AI/BluePrints/Zombie/Elite/ABP_Zombie_Elite_Physique"
MIRROR = "/Game/PADO/AI/BluePrints/Animations/MDT_Zombie"


def fix_physmat():
    if assets.does_asset_exist(PHYSMAT):
        unreal.log(f"{TAG} {PHYSMAT} already exists")
        return
    factory = unreal.PhysicalMaterialFactoryNew()
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset("PhysMat_Flesh", "/Game/Zombie/Materials", unreal.PhysicalMaterial, factory)
    if not material or not assets.save_loaded_asset(material, False):
        raise RuntimeError("could not create " + PHYSMAT)
    unreal.log(f"{TAG} created {PHYSMAT} (PHYS_Zombie resolves it on its next load)")


def prune_noop_modify_bones(blueprint):
    """Removes Modify Bone nodes with rotation, translation and scale all set to Ignore; links their input to their output."""
    graph = unreal.BlueprintGraphEditor.get_graph_editor_by_name(blueprint, "AnimGraph")
    ignore = unreal.BoneModificationMode.BMM_IGNORE
    removed = []
    for node in graph.list_all_nodes():
        if "ModifyBone" not in node.get_class().get_name():
            continue
        settings = node.get_editor_property("node")
        if any(settings.get_editor_property(mode) != ignore for mode in ("rotation_mode", "translation_mode", "scale_mode")):
            continue
        source = next((p for p in node.list_all_pins() if str(p.get_pin_name()) == "ComponentPose"), None)
        result = list(node.list_output_pins())
        upstream = source.list_connected_pins() if source else []
        downstream = [t for o in result for t in o.list_connected_pins()]
        bone = str(settings.get_editor_property("bone_to_modify").get_editor_property("bone_name"))
        graph.remove_nodes([node])
        for target in downstream:
            for up in upstream:
                if not up.try_create_connection(target):
                    raise RuntimeError(f"could not reconnect around {bone}")
        removed.append(bone)
    return removed


def fix_physique():
    blueprint = assets.load_asset(PHYSIQUE)
    if not blueprint:
        raise RuntimeError(PHYSIQUE + " missing")
    removed = prune_noop_modify_bones(blueprint)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    graph = unreal.BlueprintGraphEditor.get_graph_editor_by_name(blueprint, "AnimGraph")
    if graph.list_nodes_with_errors():
        raise RuntimeError("physique compile errors")
    if not assets.save_loaded_asset(blueprint, False):
        raise RuntimeError("physique save failed")
    unreal.log(f"{TAG} physique: removed no-op Modify Bone nodes {removed}")


def fix_mirror():
    unreal.SystemLibrary.execute_console_command(None, "PD.Zombie.RefreshMirrorTable")
    table = assets.load_asset(MIRROR)
    if not table or not assets.save_loaded_asset(table, False):
        raise RuntimeError("mirror table save failed")
    unreal.log(f"{TAG} mirror: {MIRROR} re-synced and saved")


if __name__ == "__main__":  # CreateZombieEliteAssets.py loads this file only for prune_noop_modify_bones
    try:
        if "physmat" in STEPS:
            fix_physmat()
        if "physique" in STEPS:
            fix_physique()
        if "mirror" in STEPS:
            fix_mirror()
    except Exception:
        unreal.log_error(TAG + " " + traceback.format_exc())
        raise
