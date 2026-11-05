"""Copy the player's edited rifle aim for independent shotgun/sniper editing, then wire weapon selection.

Run apply(report_directory) in Unreal Editor Python after building PADOEditor.
Original rifle/AI animation assets are never saved. Existing destinations are never overwritten.
"""

import json
import re
import traceback
from pathlib import Path

import unreal

PLAYER = '/Game/PADO/Player/ABP_PADOPlayer'
ROOT = '/Game/PADO/Player/Anims/UEFN/'
RIFLE = ROOT + 'Rifle/'


def object_path(obj):
    return obj.get_path_name() if obj else None


def samples(asset):
    result = []
    for sample in asset.get_editor_property('sample_data'):
        value = sample.get_editor_property('sample_value')
        result.append({'animation': object_path(sample.get_editor_property('animation')),
                       'value': [value.x, value.y, value.z], 'rate': sample.get_editor_property('rate_scale')})
    return result


def pose(asset, time):
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('retrieve_additive_as_full_pose', True)
    evaluated = unreal.AnimPoseExtensions.get_anim_pose_at_time(asset, time, options)
    result = {}
    for bone in unreal.AnimPoseExtensions.get_bone_names(evaluated):
        t = unreal.AnimPoseExtensions.get_bone_pose(evaluated, bone, unreal.AnimPoseSpaces.WORLD)
        result[str(bone)] = [t.translation.x, t.translation.y, t.translation.z,
                            t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w,
                            t.scale3d.x, t.scale3d.y, t.scale3d.z]
    return result


def apply(report_directory):
    folder = Path(report_directory)
    folder.mkdir(parents=True, exist_ok=True)
    report = {'success': False, 'created': [], 'saved': [], 'checks': {}, 'variants': {}}
    try:
        assert Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve() == Path('F:/UE_Project/NEW_PADO').resolve()
        dirty = {str(p.get_name()) for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()}
        assert not any(p == PLAYER or p.startswith(RIFLE) for p in dirty), 'Save the edited player/rifle assets before running this migration.'
        names = ['UEFN_AO_Rifle_Player', 'UEFN_MF_Rifle_Idle_ADS'] + [
            'UEFN_MM_Rifle_Idle_ADS_AO_' + s + '_Player' for s in ['CC', 'CU', 'CD']]
        sources = {name: unreal.load_asset(RIFLE + name) for name in names}
        assert all(sources.values()), 'A source rifle aim asset is missing.'
        original_ao = sources[names[0]]
        source_samples = samples(original_ao)
        assert len(source_samples) == 3
        assert {s['animation'] for s in source_samples} == {object_path(sources[n]) for n in names[2:]}
        original_base = sources[names[1]]
        for name in names[2:]:
            source = sources[name]
            assert source.get_editor_property('additive_anim_type') == unreal.AdditiveAnimationType.AAT_ROTATION_OFFSET_MESH_SPACE
            assert source.get_editor_property('ref_pose_seq') == original_base
        weapon_poses = {'Pistol': unreal.PDHeldPose.PISTOL, 'AssaultRifle': unreal.PDHeldPose.ASSAULT_RIFLE,
                        'Shotgun': unreal.PDHeldPose.SHOTGUN, 'SniperRifle': unreal.PDHeldPose.SNIPER_RIFLE}
        definitions = {name: unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + name) for name in weapon_poses}
        assert all(definitions.values()), 'A weapon item definition is missing.'
        # These two old names must load through enum redirects before any item is resaved.
        assert definitions['Pistol'].get_editor_property('presentation').get_editor_property('held_pose') == weapon_poses['Pistol']
        assert definitions['AssaultRifle'].get_editor_property('presentation').get_editor_property('held_pose') == weapon_poses['AssaultRifle']
        report['checks']['legacy_item_enum_redirects_load_correctly'] = True
        destinations = {weapon: {name: ROOT + weapon + '/' + name.replace('Rifle', weapon) for name in names}
                        for weapon in ['Shotgun', 'SniperRifle']}
        assert not any(unreal.EditorAssetLibrary.does_asset_exist(path) for paths in destinations.values() for path in paths.values()), 'Destination already exists; refusing overwrite.'
        source_poses = {}
        for name in names[1:]:
            length = unreal.AnimationLibrary.get_sequence_length(sources[name])
            source_poses[name] = {str(t): pose(sources[name], t) for t in sorted({0.0, length / 2.0, length})}
        report['source_poses'] = source_poses
        variants = {}
        maximum_difference = 0.0
        for weapon, paths in destinations.items():
            copies = {}
            for name in names:
                duplicate = unreal.EditorAssetLibrary.duplicate_asset(RIFLE + name, paths[name])
                assert duplicate, 'Copy failed: ' + paths[name]
                copies[name] = duplicate
                report['created'].append(object_path(duplicate))
            base = copies[names[1]]
            for name in names[2:]:
                duplicate = copies[name]
                duplicate.set_editor_property('ref_pose_seq', base)
                # A linked Sequencer must be created for the new weapon, rather than rebaking into the rifle.
                user_data = list(duplicate.get_editor_property('asset_user_data'))
                duplicate.set_editor_property('asset_user_data', [d for d in user_data
                    if d and d.get_class().get_name() != 'AnimSequenceLevelSequenceLink'])
            ao = copies[names[0]]
            replacements = {object_path(sources[name]): copies[name] for name in names[2:]}
            values = list(ao.get_editor_property('sample_data'))
            for sample in values:
                sample.set_editor_property('animation', replacements[object_path(sample.get_editor_property('animation'))])
            ao.set_editor_property('sample_data', values)
            ao.set_editor_property('preview_base_pose', base)
            expected = [{**s, 'animation': object_path(replacements[s['animation']])} for s in source_samples]
            assert samples(ao) == expected, 'The copied AO points to another weapon.'
            for name in names[1:]:
                for time, source_pose in source_poses[name].items():
                    copied_pose = pose(copies[name], float(time))
                    assert source_pose.keys() == copied_pose.keys()
                    maximum_difference = max(maximum_difference, max(
                        abs(a-b) for bone in source_pose for a,b in zip(source_pose[bone], copied_pose[bone])))
            variants[weapon] = copies
            report['variants'][weapon] = {'ao': object_path(ao), 'base': object_path(base), 'samples': samples(ao)}
        assert maximum_difference < 0.00001, 'A duplicated pose differs from the edited rifle source.'
        report['checks']['maximum_copied_pose_component_difference'] = maximum_difference
        bp = unreal.load_asset(PLAYER)
        shotgun, sniper = variants['Shotgun'], variants['SniperRifle']
        result = unreal.PDWeaponPoseAuthoringLibrary.configure_weapon_aim_variants(bp,
            shotgun[names[0]], shotgun[names[1]], sniper[names[0]], sniper[names[1]])
        # Unreal Python consumes a bool return as success and returns the out parameter (empty string on success).
        assert result is not None, 'Native weapon graph migration failed.'
        complete(report, folder, names, sources, source_samples, variants, definitions, weapon_poses, bp)
    except Exception:
        report['error'] = traceback.format_exc()
    finally:
        (folder / 'apply_result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        print('WEAPON_POSE_VARIANTS ' + json.dumps({k:v for k,v in report.items() if k != 'source_poses'}, ensure_ascii=False))
    if not report['success']:
        raise RuntimeError(report['error'])
    return report


def complete(report, folder, names, sources, source_samples, variants, definitions, weapon_poses, bp):
    from SeparateWeaponEnumBranches import clear_obsolete_asset_pins, verify
    report['removed_obsolete_asset_pins'] = clear_obsolete_asset_pins(bp)
    compile_result = json.loads(unreal.CURemoteLibrary.compile_blueprint(PLAYER))
    report['compile'] = compile_result
    assert compile_result.get('success') and compile_result.get('error_count', 0) == 0, compile_result
    assert 'BS_UP_TO_DATE' in str(bp.get_editor_property('status'))
    graph = json.loads(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, 'AnimGraph'))
    assert graph.get('success')
    text = graph['t3d_text']
    assert not re.search(r'DefaultValue="(?:EPDHeldPose::)?(?:OneHanded|TwoHanded)"', text)
    report['branch_verification'] = verify()
    (folder / 'AnimGraph.after.t3d').write_text(text, encoding='utf-8')
    report['checks']['legacy_graph_pin_defaults_removed'] = True
    report['checks']['independent_weapon_enum_branches_connected'] = True
    # Save the entire change only after copying and compiling its complete graph.
    for copies in variants.values():
        for asset in copies.values():
            assert unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            report['saved'].append(object_path(asset))
    for name, definition in definitions.items():
        presentation = definition.get_editor_property('presentation')
        presentation.set_editor_property('held_pose', weapon_poses[name])
        definition.set_editor_property('presentation', presentation)
        assert unreal.EditorAssetLibrary.save_loaded_asset(definition, False)
        report['saved'].append(object_path(definition))
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
    report['saved'].append(object_path(bp))
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    registry.scan_files_synchronous([str(project / ('Content/' + object_path(asset).split('.')[0].removeprefix('/Game/') + '.uasset'))
        for copies in variants.values() for asset in copies.values()], True)
    registry.wait_for_completion()
    dependencies = {}
    options = unreal.AssetRegistryDependencyOptions(include_soft_package_references=True,
        include_hard_package_references=True, include_searchable_names=False,
        include_soft_management_references=False, include_hard_management_references=False)
    for weapon, copies in variants.items():
        for asset in copies.values():
            package = object_path(asset).split('.')[0]
            deps = [str(x) for x in registry.get_dependencies(package, options)]
            assert deps, 'No serialized dependencies read for ' + package
            assert not any(d.startswith(RIFLE) for d in deps), (package, deps)
            other = 'SniperRifle' if weapon == 'Shotgun' else 'Shotgun'
            assert not any(d.startswith(ROOT + other + '/') for d in deps), (package, deps)
            for dependency in deps:
                if dependency.startswith('/Game/'):
                    assert unreal.EditorAssetLibrary.does_asset_exist(dependency), (package, dependency)
            if asset == copies[names[0]]:
                assert all(object_path(copies[name]).split('.')[0] in deps for name in names[2:])
            elif asset in [copies[name] for name in names[2:]]:
                assert object_path(copies[names[1]]).split('.')[0] in deps
            dependencies[package] = deps
    report['dependencies'] = dependencies
    report['checks']['no_cross_weapon_animation_dependencies'] = True
    report['checks']['original_rifle_ao_samples_unchanged'] = samples(sources[names[0]]) == source_samples
    assert report['checks']['original_rifle_ao_samples_unchanged']
    report['success'] = True

