"""Resizable MetaHuman Outfits for vendor clothing worn through the MetaHuman Character wardrobe.

The MF_Military_MegaBundle clothes are skeletal meshes authored on the vendor body.
In the SkeletalMesh wardrobe slot they only follow the bones, so on another body the
neck floats and skin pokes through. As Outfits (one size: the PADO Quantum body,
conformed to the vendor body) the MetaHuman build resizes them to the character's
body with Epic's template; its body skin-weight transfer suits soft clothing.

The wardrobe panel only lists sections: predefined ones (MetaHumanCharacter
Config/Editor.ini: grooms, Epic's /MetaHumanCharacter/Optional/Clothing for the
Outfits slot, a virtual SkeletalMesh section), the character's WardrobePaths and
the project's. So the outfits go in the Outfits slot and ROOT is added to the
character's WardrobePaths as an Outfits section, which lists them for toggling.

Hand finishing per character: prepare_fit(item) bakes the Outfit resized onto the
character (as the MetaHuman build would) into Fitted/SKM_<item>_<character>. Sculpt that
mesh in the editor, then build(item) adds it as that character's size, listed first, so
the character gets it unchanged and other bodies are resized from the nearest size.

  prepare_fit(item)  starting mesh for hand finishing (refuses to overwrite edits)
  build(item)        Cloth Assets -> Outfit (Quantum + hand-fitted sizes) -> wardrobe item
  schedule(item)     build after the current tick (long Dataflow evaluation)
  wear(character)   add ROOT as a wardrobe section, add the wardrobe items to the
                    palette and select them, deselecting the vendor meshes they replace
                    in the SkeletalMesh slot. The character is left unsaved for review.
"""
import json
import traceback
from pathlib import Path
import runpy
import unreal

PROJECT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
E = runpy.run_path(str(PROJECT / 'Scripts/BuildEquipmentOutfits.py'))
ROOT = '/Game/PADO/MHC/Outfit'
CHARACTER = '/Game/PADO/MHC/Echo/MHC_Echo'
# Character sizes: the size name is the key of E['TARGET_BODIES'] (merged head+body).
FITTED = ROOT + '/Fitted'
OUTFIT_PIPELINE = '/MetaHumanCharacter/BuildPipeline/DefaultWardobePipeline/DefaultOutfitPipeline'
OUTFITS_SLOT = 'Outfits'
SKELETAL_MESH_SLOT = 'SkeletalMesh'
OUTFIT_CLASS = "/Script/CoreUObject.Class'/Script/ChaosOutfitAssetEngine.ChaosOutfitAsset'"
VENDOR = '/Game/MF_Military_MegaBundle/Mesh/Female/'
CLOTHING = {
    'Tshirt_Tucked': VENDOR + 'Clothes_Modules/Tshirt_Tucked/SKM_F_Tshirt_Tucked_Bege',
    'Pants_Cargo': VENDOR + 'Pants_Modules/Pants_Cargo/SKM_F_Pants_Cargo_Bege',
}
# Labels under the thumbnails in the wardrobe panel.
THUMBNAIL_NAMES = {'Tshirt_Tucked': '티셔츠', 'Pants_Cargo': '카고 바지'}


def wardrobe_item_path(item):
    return ROOT + '/WI_OA_' + item


def wardrobe_item(item, outfit_path):
    """Self-contained wardrobe item for the Outfit, as the wardrobe tool makes for dropped assets."""
    path = wardrobe_item_path(item)
    # Characters keep the item in their palette by path, so an existing item is updated in place.
    wi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not wi:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        wi = E['require'](asset_tools.create_asset(path.rsplit('/', 1)[1], ROOT, unreal.MetaHumanWardrobeItem,
                                                   unreal.MetaHumanWardrobeItemFactory()), 'Could not create ' + path)
    wi.modify()
    outfit_object = unreal.load_asset(outfit_path).get_path_name()
    reference = unreal.EditorOnlyAssetReference()
    reference.import_text('(Asset="%s",AssetIdentifier="%s")' % (outfit_object, outfit_object))
    wi.set_editor_property('principal_asset', reference)
    pipeline = unreal.new_object(unreal.load_asset(OUTFIT_PIPELINE).generated_class(), outer=wi)
    wi.set_editor_property('pipeline', pipeline)
    wi.set_editor_property('thumbnail_name', THUMBNAIL_NAMES.get(item, item))
    E['save'](path)
    return path


def fitted_path(item, size):
    return FITTED + '/SKM_%s_%s' % (item, size)


def prepare_fit(item, size='Echo', overwrite=False):
    """Bake the current Outfit resized onto a character as the starting mesh for hand finishing.

    Uses Epic's resize template with body skin-weight transfer, as the MetaHuman build
    does for outfits. Refuses to replace an existing mesh, which may hold hand edits.
    """
    mesh_path = fitted_path(item, size)
    exists = unreal.EditorAssetLibrary.does_asset_exist(mesh_path)
    E['require'](overwrite or not exists, mesh_path + ' exists and may hold hand edits; pass overwrite=True to replace it')
    resized_path = ROOT + '/Resized/OA_%s_%s' % (item, size)
    resized = E['fresh'](resized_path, True)
    E['regenerate'](resized, E['RESIZE_TEMPLATE'],
                    objects={'ResizableOutfit': unreal.load_asset(ROOT + '/OA_' + item),
                             'TargetBody': unreal.load_asset(E['TARGET_BODIES'][size])},
                    bools={'TransferSkinWeights': True, 'StripSimMesh': True, 'GenerateLOD0Only': True})
    E['save'](resized_path)
    if exists:
        unreal.EditorAssetLibrary.delete_asset(mesh_path)
    E['require'](E['L'].export_to_skeletal_mesh_asset(resized, mesh_path, unreal.load_asset(E['OUTPUT_SKELETON'])),
                 'Bake failed for ' + resized_path)
    E['save'](mesh_path)
    E['report']('Clothing_fit_' + item, {'item': item, 'size': size, 'mesh': mesh_path})
    return mesh_path


def build(item):
    result = {'item': item, 'cloth': {'Quantum': E['cloth'](item, 'Quantum', CLOTHING[item], root=ROOT)}}
    for size in E['TARGET_BODIES']:
        if unreal.EditorAssetLibrary.does_asset_exist(fitted_path(item, size)):
            result['cloth'][size] = E['cloth'](item, size, fitted_path(item, size), root=ROOT)
    result['outfit'] = E['outfit'](item, result['cloth'], root=ROOT)
    result['wardrobe_item'] = wardrobe_item(item, result['outfit'])
    E['report']('Clothing_' + item, result)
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
            E['report']('Clothing_' + item + '_error', {'error': traceback.format_exc()})

    state['handle'] = unreal.register_slate_post_tick_callback(run)
    print('Scheduled clothing outfit build: ' + item)


def key_text(key):
    return key.export_text()


def set_read_only(character, prop, text):
    """Write an editor property that Python sees as read-only (VisibleAnywhere), from export text."""
    result = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(character.get_path_name(), prop, text, False))
    E['require'](result.get('success'), 'Could not set %s: %s' % (prop, result))


def add_wardrobe_section(character):
    """List ROOT in the character's wardrobe panel as an Outfits section."""
    sections = [s.export_text() for s in character.get_editor_property('wardrobe_paths')]
    section = '(ContentDirectoryToMonitor=(Path="%s"),SlotName="%s",ClassesToFilter=("%s"))' % (ROOT, OUTFITS_SLOT, OUTFIT_CLASS)
    if not any(('"%s"' % ROOT) in s and ('"%s"' % OUTFITS_SLOT) in s for s in sections):
        set_read_only(character, 'WardrobePaths', '(' + ','.join(sections + [section]) + ')')


def selected(instance, slot):
    return [s.get_editor_property('selection') for s in instance.get_slot_selection_data()
            if str(s.get_editor_property('selection').get_editor_property('slot_name')) == slot]


def wear(character_path=CHARACTER, items=tuple(CLOTHING)):
    character = unreal.load_asset(character_path)
    collection = character.get_editor_property('internal_collection')
    instance = collection.get_editor_property('default_instance')
    character.modify()
    collection.modify()
    instance.modify()
    add_wardrobe_section(character)
    replaced = set()
    for item in items:
        wi = E['require'](unreal.load_asset(wardrobe_item_path(item)), 'Build the wardrobe item first: ' + item)
        keys = [k for k in collection.get_item_keys_for_wardrobe_item(wi) if str(collection.get_item_slot_name(k)) == OUTFITS_SLOT]
        key = keys[0] if keys else E['require'](collection.try_add_item_from_wardrobe_item(OUTFITS_SLOT, wi), 'Palette rejected ' + item)
        # try_add_slot_selection accepts the same item twice, so check first.
        if key_text(key) not in {key_text(s.get_editor_property('selected_item')) for s in selected(instance, OUTFITS_SLOT)}:
            selection = unreal.MetaHumanPipelineSlotSelection()
            selection.set_editor_property('slot_name', OUTFITS_SLOT)
            selection.set_editor_property('selected_item', key)
            instance.try_add_slot_selection(selection)
        # The wardrobe tool adds dropped assets through a WI_<mesh> item next to the mesh.
        mesh = CLOTHING[item]
        replaced |= {key_text(k) for k in collection.get_item_keys_for_principal_asset(unreal.load_asset(mesh))}
        vendor_wi = unreal.load_asset(mesh.rsplit('/', 1)[0] + '/WI_' + mesh.rsplit('/', 1)[1])
        if vendor_wi:
            replaced |= {key_text(k) for k in collection.get_item_keys_for_wardrobe_item(vendor_wi)}
    # The vendor meshes are deselected but kept in the palette to switch back.
    kept = [s for s in selected(instance, SKELETAL_MESH_SLOT) if key_text(s.get_editor_property('selected_item')) not in replaced]
    instance.set_single_slot_selection(SKELETAL_MESH_SLOT, unreal.MetaHumanPaletteItemKey())
    for s in kept:
        instance.try_add_slot_selection(s)
    worn = [str(collection.get_item_display_name(s.get_editor_property('selected_item'))) for s in selected(instance, OUTFITS_SLOT)]
    E['report']('Clothing_worn', {'character': character_path, 'outfits': worn,
                                  'wardrobe_paths': [s.export_text() for s in character.get_editor_property('wardrobe_paths')]})
    return worn
