"""One-time adapter cleanup after building/restarting PADOEditor.

The native editor helper edits in memory. Save only after reference, default and
calculation validation. The original asset/source backup is retained in Saved.
"""
import json
import runpy
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
FOLDER = ROOT/'Saved/TPSMigration/AdapterCleanup'
ANIM = '/Game/PADO/Player/ABP_PADOPlayer'


def migrate():
    assert ROOT == Path(__file__).resolve().parents[1]
    assert (FOLDER/'Before/Content/PADO/Player/ABP_PADOPlayer.uasset').is_file()
    verification = runpy.run_path(str(ROOT/'Scripts/VerifyGASPAdapterCleanup.py'))
    bp = unreal.load_asset(ANIM)
    assets = verification['dependencies']()
    bindings = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_function_bindings(bp, assets))
    assert len(bindings['ordinary_functions']) == 56, 'Already cleaned or inventory changed'
    if not (FOLDER/'BindingsBefore.json').exists():
        (FOLDER/'BindingsBefore.json').write_text(json.dumps(bindings,ensure_ascii=False,indent=2),encoding='utf-8')
    result = unreal.TPSPortLocomotionLibrary.remove_gasp_function_adapters(bp, assets)
    assert result is not None, 'Cleanup failed; asset has not been saved'
    report = json.loads(result)
    assert report['removed_functions'] == 56
    verification['verify']()
    runpy.run_path(str(ROOT/'Scripts/VerifyGASPNativeMath.py'))
    runpy.run_path(str(ROOT/'Scripts/VerifyResidualAnimMath.py'))
    runpy.run_path(str(ROOT/'Scripts/VerifyResidualTransitions.py'))
    defaults = runpy.run_path(str(ROOT/'Scripts/VerifyTPSConsolidation.py'))['verify']()
    assert defaults['success']
    for path in report['changed_assets']:
        asset = unreal.load_asset(path)
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), path
    # Compiling the AnimBP also refreshes dependent class/Chooser references.
    # These are backed-up dependencies, not unrelated dirty project assets.
    for asset in assets:
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=True), asset.get_path_name()
    report['saved_dependencies'] = [a.get_path_name() for a in assets]
    report['success'] = True
    (FOLDER/'Migration.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    (FOLDER/'DefaultsValidation.json').write_text(json.dumps(defaults,indent=2),encoding='utf-8')
    print('ADAPTER_CLEANUP='+json.dumps(report,ensure_ascii=False))


if __name__ == '__main__':
    migrate()
