"""Keep physical speed measurements in the distance units of the native bake.

Only MoveData_Speed changes. Source key times, interpolation and gameplay settings
are preserved. Values come from the preserved source, making application idempotent.
"""
import importlib.util
import json
import struct
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit'


def distance_scale(controller, source_mesh, target_mesh):
    heights = []
    for side, mesh in [(unreal.RetargetSourceOrTarget.SOURCE, source_mesh),
                       (unreal.RetargetSourceOrTarget.TARGET, target_mesh)]:
        modifier = unreal.SkeletonModifier()
        assert modifier.set_skeletal_mesh(mesh)
        pose = controller.get_current_retarget_pose(side)
        assert not any(str(n).casefold() == 'root' for n in pose.get_editor_property('bone_rotation_offsets')), 'Evaluate rotated root poses explicitly'
        heights.append(modifier.get_bone_transform('pelvis', True).translation.z + pose.get_editor_property('root_translation_offset').z)
    value = heights[1]/heights[0]*controller.get_op_controller(0).get_settings().get_editor_property('scale_horizontal')
    return struct.unpack('f', struct.pack('f', value))[0]


def run():
    assert not (REPORT/'SpeedCurveScaleApplied.json').exists(), 'Speed correction already completed'
    scale_audit = json.loads((REPORT/'RootAndSpeedConsistency.json').read_text(encoding='utf-8'))
    assert not scale_audit['scaled_root_mismatches_over_0_1_cm']
    controller = unreal.IKRetargeterController.get_controller(unreal.load_asset('/Game/PADO/Player/Anims/MHC/Rig/RTG_UEFN_to_MHC'))
    scale = distance_scale(controller,
        unreal.load_asset('/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'),
        unreal.load_asset('/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh'))
    assert abs(scale-scale_audit['expected_root_scale'][0]) < 1e-6
    coverage = json.loads((REPORT/'SpeedCurveCoverage.json').read_text(encoding='utf-8'))
    result = {'distance_scale': scale, 'rows': [], 'errors': [],
              'basis': 'Uniform native root scaling verified on all 1074 sequences; source speed curves measured root speed before scaling.',
              'limit': 'Speed-data consistency is not full-body quality certification.'}
    for row in coverage['rows']:
        if 'MoveData_Speed' not in row['speed_curves']:
            continue
        source, target = [unreal.load_asset(row[key]) for key in ['source', 'target']]
        assert unreal.PDAnimationAuthoringLibrary.rescale_native_speed_curve(source, target, scale) == 1, row['target']
        max_error = max(abs(unreal.AnimationLibrary.get_float_value_at_time(target, 'MoveData_Speed', source.get_play_length()*i/32)
                            - unreal.AnimationLibrary.get_float_value_at_time(source, 'MoveData_Speed', source.get_play_length()*i/32)*scale)
                        for i in range(33))
        assert max_error < .05, (row['target'], max_error)
        assert unreal.EditorAssetLibrary.save_loaded_asset(target, False), row['target']
        result['rows'].append({'source': row['source'], 'target': row['target'], 'evaluated_curve_max_error_cm_s': max_error})
    result['sequences_updated'] = len(result['rows'])
    assert result['sequences_updated'] == 735
    (REPORT/'SpeedCurveScaleApplied.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('NATIVE_SPEED_CURVES_APPLIED', result['sequences_updated'], scale)
    spec = importlib.util.spec_from_file_location('pd_speed_fidelity', str(ROOT/'Scripts/AuditNativeMetaHumanMigration.py'))
    audit = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(audit)
    audit.start_data_fidelity(synchronous=True)
    fidelity = json.loads((REPORT/'DataFidelity.json').read_text(encoding='utf-8'))
    assert not fidelity['errors'] and fidelity['failure_count'] == 0
    print('NATIVE_SPEED_AND_DATA_VALIDATED')


if __name__ == '__main__':
    run()
