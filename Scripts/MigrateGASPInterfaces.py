"""One-time native interface migration; save only after verification.

Run after building/restarting, recording VerifyGASPInterfaces.verify_notify('baseline'),
and stopping PIE. Source/assets must already be backed up in NativeInterfaces/Before.
"""
import json
import runpy
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
FOLDER = ROOT/'Saved/TPSMigration/NativeInterfaces'


def migrate():
    assert ROOT == Path(__file__).resolve().parents[1]
    validation = runpy.run_path(str(ROOT/'Scripts/VerifyGASPInterfaces.py'))
    bp = unreal.load_asset(validation['ANIM'])
    notify = unreal.load_asset(validation['NOTIFY'])
    inventory = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_function_bindings(bp, [notify]))
    assert len(inventory['interfaces']) == 2, 'Already migrated or interface inventory changed'
    assert not inventory['ordinary_functions']
    for p in [validation['ANIM'],validation['NOTIFY']]+validation['RETIRED']:
        assert (FOLDER/'Before/Content'/Path(p.removeprefix('/Game/')+'.uasset')).is_file(), p
    baseline = json.loads((FOLDER/'NotifyBaselineValidation.json').read_text())
    assert baseline['success'] and baseline['cases'] == 36
    dirty = [p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()]
    assert not dirty, ('Save user edits before migration',dirty)
    assets = runpy.run_path(str(ROOT/'Scripts/VerifyGASPAdapterCleanup.py'))['dependencies']()
    for asset in assets:
        package = asset.get_path_name().split('.')[0]
        assert (FOLDER/'Before/Content'/Path(package.removeprefix('/Game/')+'.uasset')).is_file(), package
    result = unreal.TPSPortLocomotionLibrary.migrate_gasp_interfaces(bp, [notify])
    assert result and result.startswith('{'), result or 'Migration failed; nothing has been saved'
    report = json.loads(result)
    assert report['success'] and report['removed_implementation_graphs'] == 10
    validation['verify'](check_references=False)
    dispatch = validation['verify_dispatch']()
    (FOLDER/'DispatchValidation.json').write_text(json.dumps(dispatch,indent=2),encoding='utf-8')
    for script in ['VerifyGASPNativeMath.py','VerifyResidualAnimMath.py','VerifyResidualTransitions.py','VerifyResidualAnimStructure.py']:
        runpy.run_path(str(ROOT/'Scripts'/script))
    defaults = runpy.run_path(str(ROOT/'Scripts/VerifyTPSConsolidation.py'))['verify']()
    assert defaults['success']
    for asset in [bp,notify]+assets:
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset,only_if_is_dirty=True), asset
    # Save notifications update the registry on a later tick. Refresh the saved
    # packages synchronously before deciding whether the old contracts are unused.
    files = [str(ROOT/'Content'/Path(a.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset'))
             for a in [bp,notify]+assets]
    unreal.AssetRegistryHelpers.get_asset_registry().scan_modified_asset_files(files)
    refs = validation['references']()
    assert not any(refs.values()), refs
    for path in validation['RETIRED']:
        assert unreal.EditorAssetLibrary.delete_asset(path), path
    report['retired_assets'] = validation['RETIRED']
    report['saved_assets'] = sorted({a.get_path_name() for a in [bp,notify]+assets})
    report['success'] = True
    (FOLDER/'Migration.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    (FOLDER/'DefaultsValidation.json').write_text(json.dumps(defaults,indent=2),encoding='utf-8')
    validation['verify']()
    print('NATIVE_INTERFACE_MIGRATION='+json.dumps(report))


if __name__ == '__main__':
    migrate()
