"""Rebake native sequence tracks using the calibrated, bound engine retargeter.

Preserves existing assets, source data, runtime logic and all authored event data.
BeforeRebake contains the previous native outputs. Run start() once in the editor.
"""
import json
import importlib.util
import re
import shutil
import traceback
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit'
DEST = '/Game/PADO/Player/Anims/MHC/'


def backup(package):
    relative = Path('Content')/(package.removeprefix('/Game/')+'.uasset')
    target = REPORT/'BeforeRebake'/relative
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT/relative, target)


def start(synchronous=False):
    assert not (REPORT/'RebakeApplied.json').exists(), 'A completed rebake must not be run again'
    mapping = json.loads((REPORT.parent/'Applied.json').read_text(encoding='utf-8'))['mapping']
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    source_mesh = unreal.load_asset('/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin')
    target_mesh = unreal.load_asset('/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh')
    skeleton = unreal.load_asset(DEST+'SKEL_PADOPlayer')
    retarget_path = DEST+'Rig/RTG_UEFN_to_MHC'
    backup(retarget_path)
    retargeter = unreal.load_asset(retarget_path)
    controller = unreal.IKRetargeterController.get_controller(retargeter)
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE, unreal.load_asset('/Game/PADO/MHC/Rig/IK_UEFN_Mannequin'))
    target_rig = unreal.load_asset(DEST+'Rig/IK_MHC_Player')
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET, target_rig)
    controller.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    controller.set_retarget_op_enabled(2, True)
    ik_controller = controller.get_op_controller(2)
    settings = ik_controller.get_settings()
    chains = list(settings.get_editor_property('chains'))
    for chain in chains:
        chain.set_editor_property('enable_ik', 'Leg' in str(chain.get_editor_property('target_chain_name')))
    settings.set_editor_property('chains', chains)
    ik_controller.set_settings(settings)
    # Helpers are virtual bones generated from the final FK pose, not raw mesh bones.
    controller.set_retarget_op_enabled(5, False)
    speed_spec = importlib.util.spec_from_file_location('pd_rebake_speed_units', str(ROOT/'Scripts/RepairNativeSpeedCurves.py'))
    speed_module = importlib.util.module_from_spec(speed_spec)
    speed_spec.loader.exec_module(speed_module)
    native_speed_scale = speed_module.distance_scale(controller, source_mesh, target_mesh)
    assert all(controller.get_target_ik_rig_for_op(controller.get_op_name(i)) == target_rig for i in [1, 2])
    assert unreal.EditorAssetLibrary.save_loaded_asset(retargeter, False)

    groups = {}
    animations, resources = [], []
    for old, new in mapping.items():
        data = reg.get_asset_by_object_path(old+'.'+old.rsplit('/', 1)[-1])
        obj = unreal.load_asset(old)
        if isinstance(obj, unreal.AnimSequence):
            assert new.startswith(DEST), new
            backup(new)
            animations.append((old, new))
            groups.setdefault(new.rsplit('/', 1)[0], []).append(old)
        else:
            resources.append(new)
    batches = [(folder, values[i:i+16]) for folder, values in sorted(groups.items())
               for i in range(0, len(values), 16)]
    for package in resources+['/Game/PADO/Player/ABP_PADOPlayer', '/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess', '/Game/PADO/Player/BP_PADOPlayer']:
        backup(package)
    state = {'phase': 'bake', 'index': 0, 'completed': 0, 'rows': [], 'errors': [], 'done': False,
             'attach_tracks_restored': 0, 'authored_events_restored': 0}
    unreal._pd_native_rebake = state

    def write(name):
        (REPORT/(name+'.json')).write_text(json.dumps({k:v for k,v in state.items() if k != 'handle'}, indent=2), encoding='utf-8')

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            if state['phase'] == 'bake':
                if state['index'] == len(batches):
                    state['phase'], state['index'] = 'indexes', 0
                    return
                folder, originals = batches[state['index']]
                scratch_folder = DEST+'_RebakeStage/'+folder.removeprefix(DEST)
                args = unreal.IKRetargetBatchOperationInputs()
                args.set_editor_property('assets_to_retarget', [reg.get_asset_by_object_path(p+'.'+p.rsplit('/', 1)[-1]) for p in originals])
                args.set_editor_property('source_mesh', source_mesh)
                args.set_editor_property('target_mesh', target_mesh)
                args.set_editor_property('ik_retarget_asset', retargeter)
                args.set_editor_property('search', 'UEFN_')
                args.set_editor_property('replace', 'MHC_')
                args.set_editor_property('target_path', scratch_folder)
                args.set_editor_property('include_referenced_assets', False)
                args.set_editor_property('overwrite_existing_files', False)
                args.set_editor_property('retain_additive_flags', True)
                result = unreal.IKRetargetBatchOperation.run_batch_retarget(args)
                assert len(result) == len(originals), folder
                for old in originals:
                    target = unreal.load_asset(mapping[old])
                    assert target and target.get_editor_property('skeleton') == skeleton, mapping[old]
                    temporary = unreal.load_asset(scratch_folder+'/'+mapping[old].rsplit('/', 1)[-1])
                    tracks = unreal.PDAnimationAuthoringLibrary.copy_retargeted_bone_tracks(temporary, target)
                    assert tracks > 0, 'In-place track copy failed: '+mapping[old]
                    attach = unreal.PDAnimationAuthoringLibrary.copy_traversal_attachment_track(unreal.load_asset(old), target)
                    assert attach >= 0, 'Attachment marker failed: '+old
                    state['attach_tracks_restored'] += attach
                    assert unreal.PDAnimationAuthoringLibrary.rescale_native_speed_curve(unreal.load_asset(old), target, native_speed_scale) >= 0
                    assert unreal.EditorAssetLibrary.save_loaded_asset(target, False), mapping[old]
                state['completed'] += len(originals)
                state['index'] += 1
                write('RebakeProgress')
                unreal.SystemLibrary.collect_garbage()
                return
            if state['phase'] == 'indexes':
                databases = [p for p in resources if isinstance(unreal.load_asset(p), unreal.PoseSearchDatabase)]
                if state['index'] < len(databases):
                    package = databases[state['index']]
                    poses = unreal.PDAnimationAuthoringLibrary.build_pose_search_index(unreal.load_asset(package))
                    assert poses > 0, package
                    state['rows'].append({'database': package, 'poses': poses})
                    state['index'] += 1
                    return
                chooser = unreal.load_asset(DEST+'GASP/Characters/MHC_Mannequin/Animations/Traversal/CHT_TraversalMontages_CMC')
                assert unreal.PDTraversalEditorLibrary.prepare_traversal_chooser(chooser) > 0
                state['phase'], state['done'] = 'complete', True
                write('RebakeApplied')
                if state.get('handle') is not None:
                    unreal.unregister_slate_post_tick_callback(state['handle'])
                print('NATIVE_REBAKE_COMPLETE', state['completed'], len(state['rows']))
        except Exception:
            state['errors'].append(traceback.format_exc())
            state['done'] = True
            state.pop('replacements', None)
            write('RebakeFailure')
            if state.get('handle') is not None:
                unreal.unregister_slate_post_tick_callback(state['handle'])
            print('NATIVE_REBAKE_FAILED', state['errors'])
        finally:
            state['busy'] = False
    state['handle'] = None if synchronous else unreal.register_slate_post_tick_callback(tick)
    write('RebakeProgress')
    print('NATIVE_REBAKE_STARTED', len(animations), len(batches))
    if synchronous:
        while not state['done']:
            tick(0.0)


if __name__ == '__main__':
    start(synchronous=True)
