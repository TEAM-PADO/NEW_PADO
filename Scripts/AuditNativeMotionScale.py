"""Read-only audit of root scaling and the speed curves used by the native graph.

This reports numerical consistency, not animation quality. It never writes assets.
"""
import importlib.util
import json
import math
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit'


def load_module(name):
    spec = importlib.util.spec_from_file_location(name, str(ROOT/'Scripts'/(name+'.py')))
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


def run():
    mapping = json.loads((REPORT.parent/'Applied.json').read_text(encoding='utf-8'))['mapping']
    controller = unreal.IKRetargeterController.get_controller(unreal.load_asset(
        '/Game/PADO/Player/Anims/MHC/Rig/RTG_UEFN_to_MHC'))
    settings = controller.get_op_controller(0).get_settings()
    heights = []
    for side, mesh_path in [
        (unreal.RetargetSourceOrTarget.SOURCE, '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'),
        (unreal.RetargetSourceOrTarget.TARGET, '/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh')]:
        modifier = unreal.SkeletonModifier()
        assert modifier.set_skeletal_mesh(unreal.load_asset(mesh_path))
        pose = controller.get_current_retarget_pose(side)
        offset = pose.get_editor_property('root_translation_offset')
        rotations = pose.get_editor_property('bone_rotation_offsets')
        # Pelvis is a direct child of root on these two meshes. A root rotation
        # offset would require evaluating the full retarget pose instead.
        assert 'root' not in [str(name) for name in rotations], 'Root pose rotation requires full-pose evaluation'
        heights.append(modifier.get_bone_transform('pelvis', True).translation.z + offset.z)
    ratio = heights[1]/heights[0]
    scales = [ratio*settings.get_editor_property('scale_horizontal')]*2 + [ratio*settings.get_editor_property('scale_vertical')]
    result = {'reference_pelvis_heights_cm': heights, 'expected_root_scale': scales,
              'pelvis_settings': str(settings), 'root_settings': str(controller.get_op_controller(3).get_settings()),
              'rows': [], 'errors': [],
              'limit': 'Expected root scaling is a conversion check, not evidence of natural movement. Speed curves may be authored/smoothed.'}
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    for old, new in mapping.items():
        data = reg.get_asset_by_object_path(old+'.'+old.rsplit('/', 1)[-1])
        if str(data.asset_class_path.asset_name) != 'AnimSequence':
            continue
        source, target = [unreal.load_asset(path) for path in [old, new]]
        row = {'source': old, 'target': new, 'scaled_root_max_error_cm': 0.0,
               'unscaled_root_max_error_cm': 0.0, 'speed_samples': []}
        for i in range(9):
            time = source.get_play_length()*i/8
            a, b = [unreal.AnimationLibrary.extract_root_track_transform(seq, time).translation for seq in [source, target]]
            av, bv = [a.x, a.y, a.z], [b.x, b.y, b.z]
            row['scaled_root_max_error_cm'] = max(row['scaled_root_max_error_cm'], math.sqrt(sum((bv[j]-av[j]*scales[j])**2 for j in range(3))))
            row['unscaled_root_max_error_cm'] = max(row['unscaled_root_max_error_cm'], math.sqrt(sum((bv[j]-av[j])**2 for j in range(3))))
        names = set(str(n).casefold() for n in unreal.AnimationLibrary.get_animation_curve_names(source, unreal.RawCurveTrackTypes.RCT_FLOAT))
        if 'movedata_speed' in names and 'enable_warping' in names:
            for i in range(1, 8):
                time = source.get_play_length()*i/8
                alpha = unreal.AnimationLibrary.get_float_value_at_time(source, 'Enable_Warping', time)
                if alpha < .5:
                    continue
                values = [unreal.AnimationLibrary.get_float_value_at_time(seq, 'MoveData_Speed', time) for seq in [source, target]]
                if values[0] < 50:
                    continue
                half = min(.01, source.get_play_length()/32)
                speeds = []
                for seq in [source, target]:
                    a, b = [unreal.AnimationLibrary.extract_root_track_transform(seq, time+offset).translation for offset in [-half, half]]
                    speeds.append(math.hypot(b.x-a.x, b.y-a.y)/(2*half))
                row['speed_samples'].append({'time': time, 'warping_alpha': alpha,
                    'source_curve_cm_s': values[0], 'target_curve_cm_s': values[1],
                    'source_root_cm_s': speeds[0], 'target_root_cm_s': speeds[1]})
        result['rows'].append(row)
    result['sequences'] = len(result['rows'])
    result['scaled_root_mismatches_over_0_1_cm'] = [r['target'] for r in result['rows'] if r['scaled_root_max_error_cm'] > .1]
    (REPORT/'RootAndSpeedConsistency.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('ROOT_SPEED_AUDIT', result['sequences'], len(result['scaled_root_mismatches_over_0_1_cm']), scales)
    # These checks were not reached by the previous, incorrectly gated audit.
    load_module('AuditNativeMetaHumanMigration').start_data_fidelity(synchronous=True)
    load_module('ValidateNativeMetaHuman').run()
    legacy = load_module('RepairNativeMetaHumanMigration').runtime_legacy_edges(mapping)
    (REPORT/'RuntimeLegacyEdgesAfterRebake.json').write_text(json.dumps(legacy, indent=2), encoding='utf-8')
    print('POST_REBAKE_LEGACY_EDGES', len(legacy))


if __name__ == '__main__':
    run()
