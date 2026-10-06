"""Reviewed one-time migration after a full PADOEditor build/restart.

Human documentation belongs in Docs/GASP_CPP_Migration.md. Backups, raw graph
exports and machine validation results live under Saved/TPSMigration/ResidualLogic.
"""
import json
import runpy
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
FOLDER = ROOT / 'Saved/TPSMigration/ResidualLogic'
ANIM = '/Game/PADO/Player/ABP_PADOPlayer'


def migrate():
    assert ROOT == Path(__file__).resolve().parents[1]
    bp = unreal.load_asset(ANIM)
    before = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_graphs(bp))
    migrated_rules = sum(n.get('function') == 'TPSEvaluateStateTransition'
                         for g in before['graphs'] for n in g['nodes'])
    assert migrated_rules == 0, 'Already migrated; use VerifyResidualAnimStructure.py to verify this asset'
    assert (FOLDER/'Before/Content/PADO/Player/ABP_PADOPlayer.uasset').is_file(), 'Missing asset backup'
    baseline = json.loads((FOLDER/'PIEBaseline.json').read_text())
    assert baseline['success'] and len(baseline['samples']) == 20, 'Missing four-mode runtime baseline'
    assert all(p['residual'].get('locomotion_setup') == (1 if s['experimental'] else 0)
               and p['residual'].get('experimental') == s['experimental']
               and p['residual'].get('threaded') == s['threaded']
               for s in baseline['samples'] for w in s['worlds'] for p in w['pawns']), 'Baseline must select the actual animation backend and update path'
    if not (FOLDER/'GraphsBefore.json').exists():
        (FOLDER/'GraphsBefore.json').write_text(json.dumps(before,ensure_ascii=False,indent=2))
    result = unreal.TPSPortLocomotionLibrary.migrate_remaining_gasp_locomotion(bp)
    assert result is not None, 'Native migration failed; inspect GASP residual port log'
    assert unreal.BlueprintEditorLibrary.compile_blueprint(bp) is True
    assert 'UP_TO_DATE' in str(bp.get_editor_property('status'))
    assert unreal.TPSPortLocomotionLibrary.prepare_animation_math_verification(bp)
    runpy.run_path(str(ROOT/'Scripts/VerifyResidualAnimMath.py'))
    runpy.run_path(str(ROOT/'Scripts/VerifyGASPNativeMath.py'))
    runpy.run_path(str(ROOT/'Scripts/VerifyResidualAnimStructure.py'))
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    after = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_graphs(bp))
    (FOLDER/'GraphsAfter.json').write_text(json.dumps(after,ensure_ascii=False,indent=2))
    report = {'success':True,'result':result,'before_graphs':len(before['graphs']),'after_graphs':len(after['graphs']),
              'before_nodes':sum(len(g['nodes']) for g in before['graphs']),
              'after_nodes':sum(len(g['nodes']) for g in after['graphs'])}
    (FOLDER/'Migration.json').write_text(json.dumps(report,ensure_ascii=False,indent=2))
    print('RESIDUAL_MIGRATION',json.dumps(report,ensure_ascii=False))


if __name__ == '__main__':
    migrate()
