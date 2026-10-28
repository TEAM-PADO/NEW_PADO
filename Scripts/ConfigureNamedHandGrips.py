"""Move existing weapon wrist targets to standard mesh sockets through UE APIs.

Run once through NarshaMCP before rebuilding the native selector. Existing
weapon/body sockets are preserved. No map, skeleton or inventory is changed.
"""
import json
import shutil
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT / 'Saved/MetaHumanHandRig/NamedGrips'
WEAPONS = ['AssaultRifle', 'Pistol', 'Shotgun', 'SniperRifle']
GRIPS = ['LH_Default', 'LH_Aim']


def socket_state(mesh):
    return {str(s.socket_name): {
        'owner': s.get_outer().get_path_name(), 'bone': str(s.bone_name),
        'transform': s.get_socket_local_transform().export_text()
    } for s in (mesh.get_socket_by_index(i) for i in range(mesh.num_sockets()))}


def backup_asset(asset):
    package = asset.get_path_name().split('.')[0].removeprefix('/Game/')
    src = ROOT / ('Content/' + package + '.uasset')
    dst = REPORT / ('Packages/' + package + '.uasset')
    dst.parent.mkdir(parents=True, exist_ok=True)
    if not dst.exists():
        shutil.copy2(src, dst)


def apply():
    assert not unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(), 'Stop PIE first.'
    assert not (REPORT / 'Migration.json').exists(), 'Already migrated; do not overwrite fitted sockets.'
    REPORT.mkdir(parents=True, exist_ok=True)
    rows = []
    pending = []
    # Resolve all old targets before writing any asset.
    for name in WEAPONS:
        definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + name)
        ik = definition.presentation.hand_ik
        mesh = definition.presentation.skeletal_mesh
        assert mesh and ik.enabled
        assert all(not mesh.find_socket(g) for g in GRIPS), name
        old_name = ik.get_editor_property('left_hand_socket')
        if str(old_name) != 'None':
            old = mesh.find_socket(old_name)
            assert old, (name, str(old_name))
            parent = old.bone_name
            local = unreal.MathLibrary.compose_transforms(ik.left_hand_target, old.get_socket_local_transform())
        else:
            modifier = unreal.SkeletonModifier()
            assert modifier.set_skeletal_mesh(mesh)
            parent = modifier.get_all_bone_names()[0]
            local = unreal.MathLibrary.make_relative_transform(ik.left_hand_target,
                modifier.get_bone_transform(parent, True))
        backup_asset(definition)
        backup_asset(mesh)
        backup_asset(mesh.skeleton)
        row = {'weapon': name, 'mesh': mesh.get_path_name(), 'previous_socket': str(old_name),
            'previous_target': ik.left_hand_target.export_text(), 'existing_sockets': socket_state(mesh),
            'parent': str(parent), 'socket_transform': local.export_text()}
        pending.append((definition, mesh, parent, local))
        rows.append(row)
    (REPORT / 'Before.json').write_text(json.dumps(rows, indent=2), encoding='utf-8')
    for definition, mesh, parent, local in pending:
        for grip in GRIPS:
            result = unreal.TPSPortBlueprintLibrary.add_skeletal_mesh_socket(
                mesh, grip, parent, local.translation, local.rotation.rotator())
            assert result is not None, (grip, result)
            socket = mesh.find_socket(grip)
            socket.set_socket_local_transform(local)
        ik = definition.presentation.hand_ik
        ik.set_editor_property('left_hand_target', unreal.Transform())
        ik.set_editor_property('left_hand_socket', unreal.Name('None'))
        assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
        assert unreal.EditorAssetLibrary.save_loaded_asset(definition, False)
    for row, (_, mesh, _, _) in zip(rows, pending):
        after = socket_state(mesh)
        assert all(after[k] == v for k, v in row['existing_sockets'].items()), row['weapon']
        assert set(after) == set(row['existing_sockets']) | set(GRIPS)
    report = {'success': True, 'grips': GRIPS, 'weapons': rows,
        'existing_sockets_preserved': True, 'default_and_aim_start_at_same_authored_target': True}
    (REPORT / 'Migration.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print('NAMED_GRIPS_MIGRATED', json.dumps({'success': True, 'weapons': WEAPONS, 'grips': GRIPS}))
