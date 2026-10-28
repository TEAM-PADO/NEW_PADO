"""Fresh-process validation of the corrected native bank; writes reports only."""
import importlib.util
import json
import shutil
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit'


def module(name):
    spec = importlib.util.spec_from_file_location(name, str(ROOT/'Scripts'/(name+'.py')))
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


def run():
    before = REPORT/'BeforeRebakeEvidence'
    before.mkdir(exist_ok=True)
    for name in ['AllSequenceMotion.json', 'DataFidelity.json', 'DataFidelityRecheck.json']:
        if (REPORT/name).exists() and not (before/name).exists():
            shutil.copy2(REPORT/name, before/name)
    audit = module('AuditNativeMetaHumanMigration')
    audit.start(synchronous=True)
    motion = json.loads((REPORT/'AllSequenceMotion.json').read_text(encoding='utf-8'))
    assert not motion['errors'] and motion['failure_count'] == 0, 'Motion-loss audit failed'
    scale = json.loads((REPORT/'RootAndSpeedConsistency.json').read_text(encoding='utf-8'))
    assert scale['sequences'] == motion['sequences'] and not scale['scaled_root_mismatches_over_0_1_cm'], 'Root conversion differs from configured engine scaling'
    audit.start_data_fidelity(synchronous=True)
    fidelity = json.loads((REPORT/'DataFidelity.json').read_text(encoding='utf-8'))
    assert not fidelity['errors'] and fidelity['failure_count'] == 0, 'Source data fidelity audit failed'
    module('ValidateNativeMetaHuman').run()
    readback = json.loads((REPORT.parent/'ReadbackValidation.json').read_text(encoding='utf-8'))
    assert readback['success'], 'Saved asset readback failed'
    mapping = json.loads((REPORT.parent/'Applied.json').read_text(encoding='utf-8'))['mapping']
    legacy = module('RepairNativeMetaHumanMigration').runtime_legacy_edges(mapping)
    assert not legacy, legacy
    result = {'success': True, 'sequences': motion['sequences'], 'motion_failures': motion['failure_count'],
              'root_unscaled_difference_cm_max': max(r['root_position_error_cm'] for r in motion['results']),
              'expected_root_scale': scale['expected_root_scale'],
              'root_rotation_error_degrees_max': max(r['root_rotation_error_degrees'] for r in motion['results']),
              'animation_data_assets': fidelity['index'], 'float_curves_checked': sum(r['curves_checked'] for r in fidelity['results']),
              'fidelity_failures': fidelity['failure_count'], 'remaining_legacy_edges': legacy,
              'limit': 'Conversion/data checks do not certify naturalness or speed/contact consistency in gameplay.'}
    (REPORT/'FinalDataValidation.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('NATIVE_FINAL_DATA_VALIDATION', result)


if __name__ == '__main__':
    run()
