"""Make a player Blueprint for another MetaHuman character: a child of BP_PADOPlayer whose
body, face, grooms and clothing come from that character's assembled Blueprint.

Gameplay, animation and components stay inherited from BP_PADOPlayer; only the meshes,
groom assets/bindings and their material overrides are overridden by component name.

  make('Frigate')   /Game/PADO/Player/BP_PADOPlayer_Frigate from /Game/PADO/MHC/Frigate/BP_Frigate
"""
import unreal

PARENT = '/Game/PADO/Player/BP_PADOPlayer'
PLAYER_FOLDER = '/Game/PADO/Player'
# Player component -> the assembled BP_<name> component it takes its mesh from. The body is the
# character's inherited Mesh since the MetaHuman animation migration; assemblies still call it Body.
MESH_COMPONENTS = {'CharacterMesh0': 'Body', 'Face': 'Face', 'SkeletalMesh': 'SkeletalMesh', 'SkeletalMesh1': 'SkeletalMesh1',
                   'SkeletalMesh2': 'SkeletalMesh2', 'SkeletalMesh3': 'SkeletalMesh3'}
GROOM_COMPONENTS = ['Hair', 'Eyebrows', 'Eyelashes', 'Beard', 'Mustache', 'Fuzz']


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def templates(blueprint, for_blueprint=None):
    """Component templates by name; for_blueprint returns that Blueprint's editable copies of inherited ones."""
    ss = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    out = {}
    for handle in ss.k2_gather_subobject_data_for_blueprint(blueprint):
        data = lib.get_data(handle)
        obj = lib.get_object_for_blueprint(data, for_blueprint) if for_blueprint else lib.get_associated_object(data)
        if obj:
            out.setdefault(obj.get_name().replace('_GEN_VARIABLE', ''), obj)
    return out


def make(name):
    source = require(unreal.load_asset('/Game/PADO/MHC/%s/BP_%s' % (name, name)), 'Assemble %s first' % name)
    path = '%s/BP_PADOPlayer_%s' % (PLAYER_FOLDER, name)
    child = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not child:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property('parent_class', unreal.load_asset(PARENT).generated_class())
        child = require(unreal.AssetToolsHelpers.get_asset_tools().create_asset(path.rsplit('/', 1)[1], PLAYER_FOLDER, unreal.Blueprint, factory),
                        'Could not create ' + path)
    src = templates(source)
    dst = templates(child, child)
    report = {}
    for comp, assembled in MESH_COMPONENTS.items():
        s, d = src.get(assembled), require(dst.get(comp), 'BP_PADOPlayer has no component ' + comp)
        mesh = s.get_editor_property('skeletal_mesh_asset') if s else None
        d.set_editor_property('skeletal_mesh_asset', mesh)
        if comp == 'Face' and s:
            d.set_editor_property('anim_class', s.get_editor_property('anim_class'))
        report[comp] = mesh.get_path_name() if mesh else None
    for comp in GROOM_COMPONENTS:
        s, d = src.get(comp), dst.get(comp)
        if not d:
            continue
        for prop in ('groom_asset', 'binding_asset', 'override_materials'):
            d.set_editor_property(prop, s.get_editor_property(prop) if s else ([] if prop == 'override_materials' else None))
        groom = d.get_editor_property('groom_asset')
        report[comp] = groom.get_path_name() if groom else None
    require(unreal.BlueprintEditorLibrary.compile_blueprint(child) is None or True, 'compile')
    require('UP_TO_DATE' in str(child.get_editor_property('status')), path + ' has compiler issues')
    require(unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False), 'Could not save ' + path)
    # Re-read after compile: the overrides must survive it.
    after = templates(child, child)
    for comp in MESH_COMPONENTS:
        mesh = after[comp].get_editor_property('skeletal_mesh_asset')
        require((mesh.get_path_name() if mesh else None) == report[comp], comp + ' override lost')
    return {'blueprint': path, 'components': report}
