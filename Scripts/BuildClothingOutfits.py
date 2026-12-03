"""Resizable MetaHuman Outfits for vendor clothing worn through the MetaHuman Character wardrobe.

The MF_Military_MegaBundle clothes are skeletal meshes authored on the vendor body.
In the SkeletalMesh wardrobe slot they only follow the bones, so on another body the
neck floats and skin pokes through. As Outfits (source size: the MetaHuman body
conformed to the vendor body the garment was made on, Quantum for female garments,
QuantumMale for male ones; see SOURCE_SIZE) the MetaHuman build resizes them to the
character's body with Epic's template; its body skin-weight transfer suits soft clothing.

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
  relieve(item)      push that mesh out where the body pokes through (before hand finishing)
  fit_direct(item)   same Fitted mesh, without an Outfit, for DIRECT_FIT garments (refuses to overwrite edits)
  build(item)        Cloth Assets -> Outfit (vendor-body size + hand-fitted sizes) -> wardrobe item
  schedule(item)     build after the current tick (long Dataflow evaluation)
  wear(character)   add ROOT as a wardrobe section, add the wardrobe items to the
                    palette and select them, deselecting the vendor meshes they replace
                    in the SkeletalMesh slot. The character is left unsaved for review.
"""
import json
import math
import traceback
from pathlib import Path
import runpy
import unreal

PROJECT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
E = runpy.run_path(str(PROJECT / 'Scripts/BuildEquipmentOutfits.py'))
F = runpy.run_path(str(PROJECT / 'Scripts/FitEquipmentToBody.py'))
ROOT = '/Game/PADO/MHC/Outfit'
CHARACTER = '/Game/PADO/MHC/Echo/MHC_Echo'
# Character sizes: the size name is the key of E['TARGET_BODIES'] (merged head+body).
FITTED = ROOT + '/Fitted'
OUTFIT_PIPELINE = '/MetaHumanCharacter/BuildPipeline/DefaultWardobePipeline/DefaultOutfitPipeline'
SKELETAL_MESH_PIPELINE = '/MetaHumanCharacter/BuildPipeline/DefaultWardobePipeline/DefaultSkeletalMeshPipeline'
OUTFITS_SLOT = 'Outfits'
SKELETAL_MESH_SLOT = 'SkeletalMesh'
OUTFIT_CLASS = "/Script/CoreUObject.Class'/Script/ChaosOutfitAssetEngine.ChaosOutfitAsset'"
SKELETAL_MESH_CLASS = "/Script/CoreUObject.Class'/Script/Engine.SkeletalMesh'"
VENDOR = '/Game/MF_Military_MegaBundle/Mesh/Female/'
VENDOR_MALE = '/Game/MF_Military_MegaBundle/Mesh/Male/'
CLOTHING = {
    'Tshirt_Tucked': VENDOR + 'Clothes_Modules/Tshirt_Tucked/SKM_F_Tshirt_Tucked_Bege',
    'Pants_Cargo': VENDOR + 'Pants_Modules/Pants_Cargo/SKM_F_Pants_Cargo_Bege',
    'Shirt_Combat': VENDOR_MALE + 'Cloth/Shirt_Combat/SKM_Shirt_Combat_CamoDark',
    'Pants_InBoots': VENDOR_MALE + 'Pants/Pants_InBoots_Knees/SKM_Pants_InBoots_CamoDark',
    'Shirt_Combat_F': VENDOR + 'Clothes_Modules/Shirt_Combat/SKM_F_Shirt_Combat_Bege',
    'Gloves_Tactical': VENDOR + 'Arms_Modules/F_Arms_Gloves_Tactical/SKM_F_Arms_Gloves_Tactical_bege',
    'Balaclava_Mouth': VENDOR + 'Face_Modules/Balaclava_Mouth/SKM_F_Balaclava_Mouth_Bege',
    'Haircut_Ponytail_Cap_Glasses': VENDOR + 'Head_Modules/Haircut_Ponytail_Cap_Glasses/SKM_F_Haircut_Ponytail_Cap_Glasses_Bege',
}
# Size name of the vendor body each garment was authored on (E['SOURCE_BODIES']).
SOURCE_SIZE = {'Shirt_Combat': 'QuantumMale', 'Pants_InBoots': 'QuantumMale'}
# Garments the Outfit route cannot place, because the source size is not the vendor body
# there: the MetaHuman hands differ from the vendor hands, and Quantum keeps the PADO face.
# Each entry is the FitEquipmentToBody function, its arguments and the relieve arguments
# for what still pokes through afterwards, or None (see fit_direct).
DIRECT_FIT = {
    'Gloves_Tactical': ('fit', {'move': 'bones', 'contact_max': 2.0, 'rest_radius': 0.6, 'sigma': 0.8,
                                'flexible_min_diagonal': 0.0, 'blend_radius': 1.0},
                        {'clearance': 0.2, 'radius': 1.2}),
    'Balaclava_Mouth': ('fit_helmet', {'strap_below': 1000.0}, None),
    # Every vertex is on the head bone: placed whole like a helmet shell, no strap pulled onto the face.
    'Haircut_Ponytail_Cap_Glasses': ('fit_helmet', {'strap_below': -1000.0}, None),
}
# Garments each character wears.
WORN = {
    '/Game/PADO/MHC/Echo/MHC_Echo': ('Tshirt_Tucked', 'Pants_Cargo'),
    '/Game/PADO/MHC/Frigate/MHC_Frigate': ('Shirt_Combat', 'Pants_InBoots'),
}
# Labels under the thumbnails in the wardrobe panel.
THUMBNAIL_NAMES = {'Tshirt_Tucked': '티셔츠', 'Pants_Cargo': '카고 바지', 'Shirt_Combat': '전투 셔츠', 'Pants_InBoots': '부츠인 바지',
                   'Shirt_Combat_F': '전투 셔츠(여)'}


def wardrobe_item_path(item):
    return ROOT + '/WI_OA_' + item


def wardrobe_item(item, outfit_path, path=None, pipeline_path=OUTFIT_PIPELINE):
    """Self-contained wardrobe item for the Outfit, as the wardrobe tool makes for dropped assets."""
    path = path or wardrobe_item_path(item)
    # Characters keep the item in their palette by path, so an existing item is updated in place.
    wi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not wi:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        wi = E['require'](asset_tools.create_asset(path.rsplit('/', 1)[1], path.rsplit('/', 1)[0], unreal.MetaHumanWardrobeItem,
                                                   unreal.MetaHumanWardrobeItemFactory()), 'Could not create ' + path)
    wi.modify()
    outfit_object = unreal.load_asset(outfit_path).get_path_name()
    reference = unreal.EditorOnlyAssetReference()
    reference.import_text('(Asset="%s",AssetIdentifier="%s")' % (outfit_object, outfit_object))
    wi.set_editor_property('principal_asset', reference)
    pipeline = unreal.new_object(unreal.load_asset(pipeline_path).generated_class(), outer=wi)
    wi.set_editor_property('pipeline', pipeline)
    wi.set_editor_property('thumbnail_name', THUMBNAIL_NAMES.get(item, item))
    E['save'](path)
    return path


def fitted_folder(size):
    """Character-size meshes live in a folder per character, so a character's wardrobe section
    lists only its own clothing. Echo's two meshes predate this and stay in FITTED."""
    return FITTED if size == 'Echo' else FITTED + '/' + size


def fitted_path(item, size):
    return fitted_folder(size) + '/SKM_%s_%s' % (item, size)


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


def relieve(item, size='Frigate', clearance=0.4, radius=4.0, passes=3, under=None):
    """Push a character-size garment out of the character's body, before hand finishing.

    Every garment vertex closer than clearance to the skin (or inside it) needs a push
    along the skin normal. Each vertex takes the largest push of its neighbours within
    radius, faded with distance, so both layers of the cloth and the area around a poke
    move together as a smooth bulge instead of single vertices. Skin weights, UVs and
    vertex order stay as they are; only positions change.

    under: the item worn over part of this garment (a tucked hem under the pants).
    Vertices inside that item need no push: they are hidden there, and pushing them out
    of the body would push them through the outer garment.
    """
    mesh_path = fitted_path(item, size)
    asset = E['require'](unreal.load_asset(mesh_path), 'Run prepare_fit first: ' + mesh_path)
    body = F['Body'](unreal.load_asset(E['TARGET_BODIES'][size]))
    dm = F['load_mesh'](asset)
    gp = F['positions'](dm)
    report = {'item': item, 'size': size, 'mesh': mesh_path, 'vertices': len(gp), 'passes': []}
    over = F['Body'](unreal.load_asset(fitted_path(under, size))) if under else None
    for _ in range(passes):
        normals, need = [], {}
        for i, g in enumerate(gp):
            pb, nb = F['surface_point'](body, *F['nearest'](body, g))
            normals.append(nb)
            gap = (g - pb).dot(nb)
            if gap < clearance and not (over and skin_gap(over, g) < 0.0):
                need[i] = clearance - gap
        if not need:
            break
        points = [(g.x, g.y, g.z) for g in gp]
        cells = {}
        for i in need:
            p = points[i]
            cells.setdefault((int(p[0] // radius), int(p[1] // radius), int(p[2] // radius)), []).append(i)
        moved = []
        for j, p in enumerate(points):
            key = (int(p[0] // radius), int(p[1] // radius), int(p[2] // radius))
            push = 0.0
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    for dz in (-1, 0, 1):
                        for i in cells.get((key[0] + dx, key[1] + dy, key[2] + dz), ()):
                            q = points[i]
                            d = math.sqrt((q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2 + (q[2] - p[2]) ** 2)
                            if d < radius:
                                push = max(push, need[i] * 0.5 * (1.0 + math.cos(math.pi * d / radius)))
            moved.append(gp[j] + normals[j] * push if push > 0.0 else gp[j])
        gp = moved
        report['passes'].append({'close_or_inside': len(need), 'max_push_cm': round(max(need.values()), 2)})
    F['set_positions'](dm, gp)
    options = unreal.GeometryScriptCopyMeshToAssetOptions()
    options.set_editor_property('use_original_vertex_order', True)
    options.set_editor_property('enable_recompute_normals', False)
    options.set_editor_property('enable_recompute_tangents', True)
    options.set_editor_property('emit_transaction', False)
    unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dm, asset, options, unreal.GeometryScriptMeshWriteLOD())
    E['save'](mesh_path)
    after = F['positions'](F['load_mesh'](asset))
    E['require'](len(after) == len(gp), 'Vertex count changed on write: %d -> %d' % (len(gp), len(after)))
    report['inside_after'] = sum(1 for g in after if skin_gap(body, g) < 0.0)
    E['report']('Clothing_relieve_' + item, report)
    return report


def skin_gap(body, point):
    """Distance from the skin along its normal; negative inside the body."""
    pb, nb = F['surface_point'](body, *F['nearest'](body, point))
    return (point - pb).dot(nb)


def fit_direct(item, size='Echo', overwrite=False):
    """Fit a DIRECT_FIT garment straight onto the character's assembled meshes as its Fitted mesh.

    Refuses to replace an existing mesh, which may hold hand edits.
    """
    mesh_path = fitted_path(item, size)
    E['require'](overwrite or not unreal.EditorAssetLibrary.does_asset_exist(mesh_path),
                 mesh_path + ' exists and may hold hand edits; pass overwrite=True to replace it')
    route, arguments, relief = DIRECT_FIT[item]
    folder = '/Game/PADO/MHC/%s/' % size
    targets = {'target_body': folder + 'Body/SKM_MHC_%s_BodyMesh' % size}
    if route == 'fit_helmet':
        targets['target_face'] = folder + 'Face/SKM_MHC_%s_FaceMesh' % size
    result = F[route](CLOTHING[item], save=True, output_path=fitted_folder(size), name=mesh_path.rsplit('/', 1)[1], **targets, **arguments)
    if relief:
        result['relieve'] = relieve(item, size=size, **relief)
    E['report']('Clothing_fit_' + item, result)
    return result


def build(item):
    source_size = SOURCE_SIZE.get(item, 'Quantum')
    result = {'item': item, 'cloth': {source_size: E['cloth'](item, source_size, CLOTHING[item], root=ROOT)}}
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


def add_wardrobe_section(character, folder=ROOT, slot=OUTFITS_SLOT, asset_class=OUTFIT_CLASS):
    """List a folder in the character's wardrobe panel as a section of the given slot."""
    sections = [s.export_text() for s in character.get_editor_property('wardrobe_paths')]
    section = '(ContentDirectoryToMonitor=(Path="%s"),SlotName="%s",ClassesToFilter=("%s"))' % (folder, slot, asset_class)
    if not any(('"%s"' % folder) in s and ('"%s"' % slot) in s for s in sections):
        set_read_only(character, 'WardrobePaths', '(' + ','.join(sections + [section]) + ')')


def selected(instance, slot):
    return [s.get_editor_property('selection') for s in instance.get_slot_selection_data()
            if str(s.get_editor_property('selection').get_editor_property('slot_name')) == slot]


def wear(character_path=CHARACTER, items=None):
    items = items or WORN[character_path]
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


def fitted_wardrobe_item_path(item, size):
    return fitted_folder(size) + '/WI_SKM_%s_%s' % (item, size)


def wear_fitted(character_path, size, items=None):
    """Wear the character-size meshes as they are (SkeletalMesh slot) instead of the Outfits.

    The MetaHuman build resizes an Outfit even onto its own exact size, and for Shirt_Combat
    that resize put four vertices at the origin (a strip from the cuff to the floor). The
    fitted meshes are already on this character's body with its skin weights, so they need
    no resize. The Outfits of the same garments are deselected.
    """
    items = items or WORN[character_path]
    character = unreal.load_asset(character_path)
    collection = character.get_editor_property('internal_collection')
    instance = collection.get_editor_property('default_instance')
    character.modify()
    collection.modify()
    instance.modify()
    add_wardrobe_section(character, fitted_folder(size), SKELETAL_MESH_SLOT, SKELETAL_MESH_CLASS)
    outfit_keys = set()
    for item in items:
        outfit_wi = unreal.load_asset(wardrobe_item_path(item))
        if outfit_wi:
            outfit_keys |= {key_text(k) for k in collection.get_item_keys_for_wardrobe_item(outfit_wi)}
        path = wardrobe_item(item, fitted_path(item, size), fitted_wardrobe_item_path(item, size), SKELETAL_MESH_PIPELINE)
        wi = unreal.load_asset(path)
        keys = [k for k in collection.get_item_keys_for_wardrobe_item(wi) if str(collection.get_item_slot_name(k)) == SKELETAL_MESH_SLOT]
        key = keys[0] if keys else E['require'](collection.try_add_item_from_wardrobe_item(SKELETAL_MESH_SLOT, wi), 'Palette rejected ' + path)
        if key_text(key) not in {key_text(s.get_editor_property('selected_item')) for s in selected(instance, SKELETAL_MESH_SLOT)}:
            selection = unreal.MetaHumanPipelineSlotSelection()
            selection.set_editor_property('slot_name', SKELETAL_MESH_SLOT)
            selection.set_editor_property('selected_item', key)
            instance.try_add_slot_selection(selection)
    kept = [s for s in selected(instance, OUTFITS_SLOT) if key_text(s.get_editor_property('selected_item')) not in outfit_keys]
    instance.set_single_slot_selection(OUTFITS_SLOT, unreal.MetaHumanPaletteItemKey())
    for s in kept:
        instance.try_add_slot_selection(s)
    E['save'](character_path)
    worn = {slot: [str(collection.get_item_display_name(s.get_editor_property('selected_item'))) for s in selected(instance, slot)]
            for slot in (SKELETAL_MESH_SLOT, OUTFITS_SLOT)}
    E['report']('Clothing_worn_fitted', {'character': character_path, 'worn': worn})
    return worn
