"""Build resizable MetaHuman Outfits from the equipment and bake them for the PADO body.

Source garments are the vendor gear tightened on the PADO Quantum body
(FitEquipmentToBody.py, *_Src). Each one goes through the engine templates the
MetaHuman outfit pipeline uses:

  skeletal mesh -> Cloth Asset            (DF_SkeletalMeshClothTemplate)
  Cloth Asset   -> resizable Outfit       (MakeResizableOutfitTemplate, size "Quantum")
  Outfit        -> Outfit for a body      (ResizeOutfitTemplate copy that keeps the gear's skin weights,
                                           TargetBody = merged head+body)
  Outfit        -> SkeletalMesh           (as Production MetaHuman builds bake outfits)

Template evaluation, baking and the merged body come from
UPDOutfitAuthoringLibrary (TPSPortEditor). Run stages with schedule() so MCP
returns before the long Dataflow evaluations.
"""
import json
import traceback
from pathlib import Path
import unreal

L = unreal.PDOutfitAuthoringLibrary
ROOT = '/Game/PADO/Item/Equipment/Outfit'
REPORT_DIR = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'QuantumMigration/Outfit'
SOURCE_BODY = ROOT + '/Bodies/SKM_Body_Quantum'
# Bodies the vendor garments were authored on, as MetaHuman merged meshes: Quantum for the
# female vendor body, QuantumMale for the male one (BuildMaleSourceBody.py).
SOURCE_BODIES = {'Quantum': SOURCE_BODY, 'QuantumMale': ROOT + '/Bodies/SKM_Body_QuantumMale'}
# Merged head+body meshes of the characters (UPDOutfitAuthoringLibrary.create_combined_face_and_body_mesh).
TARGET_BODIES = {'Echo': ROOT + '/Bodies/SKM_Body_Echo', 'Frigate': ROOT + '/Bodies/SKM_Body_Frigate'}
OUTPUT_SKELETON = '/Game/MetaHumans/Common/Female/Medium/NormalWeight/Body/metahuman_base_skel'
ITEMS = {
    'Vest': ROOT + '/Source/SKM_F_VestDrops_2_Drops_1_Bege_Src',
    'Helmet': ROOT + '/Source/SKM_F_Helmet_Basic_Plus_Bege_Src',
    'Backpack': ROOT + '/Source/SKM_F_Backpack_Bege_Src',
}
CLOTH_TEMPLATE = '/ChaosClothAsset/DF_SkeletalMeshClothTemplate'
OUTFIT_TEMPLATE = '/ChaosOutfitAsset/MakeResizableOutfitTemplate'
RESIZE_TEMPLATE = '/ChaosOutfitAsset/ResizeOutfitTemplate'
# ResizeOutfitTemplate either transfers skin weights from the target body or, with
# TransferSkinWeights off, binds everything to the root bone. Body weights fold rigid
# gear (pouch lids follow the chest, buckles away from the body stay on root), so this
# copy keeps the gear's own weights instead: same topology per size, same skeleton.
RESIZE_KEEP_WEIGHTS = ROOT + '/Dataflow/DF_ResizeOutfit_KeepGearWeights'


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def report(name, value):
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    (REPORT_DIR / (name + '.json')).write_text(json.dumps(value, indent=1), encoding='utf-8')
    unreal.log('OUTFIT_' + name.upper() + '=' + json.dumps(value))


def save(path):
    require(unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False), 'Could not save ' + path)


def fresh(path, outfit):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return require(L.create_cloth_or_outfit_asset(path, outfit), 'Could not create ' + path)


def regenerate(asset, dataflow, objects=None, bools=None, sized=None):
    sized_name, sized_sources = sized if sized else ('None', [])
    # A bool UFUNCTION with an out parameter returns None in Python when it fails
    # (the error text then only reaches the editor log), else the out value.
    result = L.regenerate_from_dataflow(asset, unreal.load_asset(dataflow) if isinstance(dataflow, str) else dataflow,
                                        'None', objects or {}, bools or {}, {}, sized_name, sized_sources)
    require(result is not None, '%s from %s failed; see LogTemp/Dataflow in the editor log' % (asset.get_name(), dataflow))


# Extra hand-fitted sizes: FitEquipmentToBody.py results for bodies the gear must
# fit exactly. Resizing picks the closest size, so these bodies use them as authored
# and other bodies are resized from the nearest one.
FITTED_SIZES = {
    'Echo': {
        'Vest': '/Game/PADO/Item/Equipment/Fitted/SKM_F_VestDrops_2_Drops_1_Bege_Echo',
        'Helmet': '/Game/PADO/Item/Equipment/Fitted/SKM_F_Helmet_Basic_Plus_Bege_Echo',
        'Backpack': '/Game/PADO/Item/Equipment/Fitted/SKM_F_Backpack_Bege_Echo',
    },
}


def cloth(item, size='Quantum', mesh_path=None, root=ROOT):
    """Cloth Asset from a garment mesh through a per-item copy of the skeletal mesh cloth template."""
    df_path = root + '/Dataflow/DF_%s_%s_Cloth' % (item, size)
    if not unreal.EditorAssetLibrary.does_asset_exist(df_path):
        require(unreal.EditorAssetLibrary.duplicate_asset(CLOTH_TEMPLATE, df_path), 'Could not copy cloth template')
    dataflow = unreal.load_asset(df_path)
    mesh = unreal.load_asset(mesh_path or ITEMS[item]).get_path_name()
    changed = L.set_dataflow_node_property(dataflow, 'FGetSkeletalMeshDataflowNode', 'SkeletalMesh', mesh)
    require(changed == 2, 'Expected the SIM and RENDER mesh nodes, changed %d' % changed)
    save(df_path)
    path = root + '/Cloth/CA_%s_%s' % (item, size)
    asset = fresh(path, False)
    regenerate(asset, dataflow)
    save(path)
    return path


def sized_source(cloth_path, size, body_path):
    source = unreal.ChaosSizedOutfitSource()
    source.set_editor_property('source_asset', unreal.load_asset(cloth_path))
    source.set_editor_property('size_name', size)
    source.set_editor_property('source_body_parts', [unreal.load_asset(body_path)])
    return source


def outfit(item, cloth_paths, root=ROOT):
    """Resizable Outfit with one size per (size name -> cloth path)."""
    bodies = {**SOURCE_BODIES, **TARGET_BODIES}
    # Resizing picks the size whose body measurements are closest to the target body.
    # Hand-fitted (character) sizes go first, vendor-body sizes last.
    order = [size for size in cloth_paths if size not in SOURCE_BODIES] + [size for size in cloth_paths if size in SOURCE_BODIES]
    sources = [sized_source(cloth_paths[size], size, bodies[size]) for size in order]
    path = root + '/OA_%s' % item
    asset = fresh(path, True)
    regenerate(asset, OUTFIT_TEMPLATE, sized=('SizedOutfitSource', sources))
    save(path)
    return path


def resize_graph():
    if not unreal.EditorAssetLibrary.does_asset_exist(RESIZE_KEEP_WEIGHTS):
        require(unreal.EditorAssetLibrary.duplicate_asset(RESIZE_TEMPLATE, RESIZE_KEEP_WEIGHTS), 'Could not copy resize template')
    dataflow = unreal.load_asset(RESIZE_KEEP_WEIGHTS)
    for prop in ('bBindSimMesh', 'bBindRenderMesh'):
        changed = L.set_dataflow_node_property(dataflow, 'FChaosClothAssetBindToRootBoneNode', prop, 'False')
        require(changed == 1, 'Expected one BindToRootBone node, changed %d' % changed)
    save(RESIZE_KEEP_WEIGHTS)
    return dataflow


def resize(item, outfit_path, body_name):
    path = ROOT + '/Resized/OA_%s_%s' % (item, body_name)
    asset = fresh(path, True)
    regenerate(asset, resize_graph(),
               objects={'ResizableOutfit': unreal.load_asset(outfit_path), 'TargetBody': unreal.load_asset(TARGET_BODIES[body_name])},
               bools={'TransferSkinWeights': False, 'StripSimMesh': True, 'GenerateLOD0Only': True})
    save(path)
    mesh_path = ROOT + '/Meshes/SKM_%s_%s' % (item, body_name)
    if unreal.EditorAssetLibrary.does_asset_exist(mesh_path):
        unreal.EditorAssetLibrary.delete_asset(mesh_path)
    mesh = require(L.export_to_skeletal_mesh_asset(asset, mesh_path, unreal.load_asset(OUTPUT_SKELETON)), 'Bake failed for ' + path)
    save(mesh_path)
    return mesh.get_path_name()


def build(item):
    result = {'item': item, 'cloth': {'Quantum': cloth(item)}}
    for size, meshes in FITTED_SIZES.items():
        result['cloth'][size] = cloth(item, size, meshes[item])
    result['outfit'] = outfit(item, result['cloth'])
    result['meshes'] = [resize(item, result['outfit'], body) for body in TARGET_BODIES]
    report(item, result)
    return result


def schedule(item):
    state = {'elapsed': 0.0}

    def run(delta_seconds):
        state['elapsed'] += delta_seconds
        if state['elapsed'] < .5:
            return
        unreal.unregister_slate_post_tick_callback(state['handle'])
        try:
            build(item)
        except Exception:
            report(item + '_error', {'error': traceback.format_exc()})

    state['handle'] = unreal.register_slate_post_tick_callback(run)
    print('Scheduled outfit build: ' + item)
