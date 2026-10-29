"""Author a mesh-only FlashlightSocket for each current player body's reference pose.

Reuses the existing socket authoring bridge. Preserves existing socket edits and never
saves a character Blueprint, a shared Skeleton, or a map.
"""
import json
import shutil
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / 'Saved/Flashlight/BodyMount'


def configure():
    assert Path(unreal.Paths.project_dir()).resolve() == ROOT.resolve()
    OUTPUT.mkdir(parents=True, exist_ok=True)
    subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    results = []
    visited = set()
    for data in registry.get_assets_by_path('/Game/PADO/Player', recursive=False):
        if not str(data.asset_name).startswith('BP_PADOPlayer'):
            continue
        blueprint = data.get_asset()
        default = unreal.get_default_object(blueprint.generated_class())
        if not isinstance(default, unreal.TPSCharacterBase):
            continue
        body = default.get_editor_property('mesh').get_editor_property('skeletal_mesh_asset')
        if body.get_path_name() in visited:
            continue
        visited.add(body.get_path_name())
        socket = body.find_socket('FlashlightSocket')
        created = False
        if socket is None:
            relative = Path(body.get_path_name().split('.')[0].removeprefix('/Game/') + '.uasset')
            backup = OUTPUT / 'BeforeAssets' / relative
            backup.parent.mkdir(parents=True, exist_ok=True)
            if not backup.exists():
                shutil.copy2(ROOT / 'Content' / relative, backup)
            actor = subsystem.spawn_actor_from_class(blueprint.generated_class(), unreal.Vector(0, 0, 5000), transient=True)
            try:
                component = actor.get_editor_property('mesh')
                assert component.does_socket_exist('spine_04'), body.get_path_name()
                reference = component.get_socket_transform('spine_04', unreal.RelativeTransformSpace.RTS_ACTOR)
                # Socket +X points along the character's forward direction in the reference pose.
                rotation = unreal.MathLibrary.inverse_transform_rotation(reference, unreal.Rotator())
                error = unreal.TPSPortBlueprintLibrary.add_skeletal_mesh_socket(
                    body, 'FlashlightSocket', 'spine_04', unreal.Vector(12, 24, 10), rotation)
                assert error == '', error
                created = True
            finally:
                subsystem.destroy_actor(actor)
            socket = body.find_socket('FlashlightSocket')
            assert socket and socket.get_outer() == body, 'Socket must belong to the mesh'
            assert unreal.EditorAssetLibrary.save_loaded_asset(body, only_if_is_dirty=False)
        results.append({'mesh': body.get_path_name(), 'created': created,
                        'socket_owner': socket.get_outer().get_path_name(),
                        'bone': str(socket.bone_name), 'location': str(socket.relative_location),
                        'rotation': str(socket.relative_rotation)})
    assert results, 'No player meshes found'
    (OUTPUT / 'Sockets.json').write_text(json.dumps({'success': True, 'meshes': results}, ensure_ascii=False, indent=2), encoding='utf-8')
    print('FLASHLIGHT_SOCKETS=' + json.dumps(results, ensure_ascii=False))


configure()
