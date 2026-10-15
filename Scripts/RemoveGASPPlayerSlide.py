"""Remove the reviewed optional player branch through Narsha after a full build."""
import json
from pathlib import Path
import unreal


def run():
    root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
    assert root == Path(__file__).resolve().parents[1]
    assert not unreal.EditorLevelLibrary.get_pie_worlds(True)
    assert not unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()
    out = root / 'Saved/SlideRemoval/20261015'
    assert not (out / 'AssetRemoval.json').exists(), 'Already removed; inspect receipts before retrying'
    receipt = json.loads((root / 'Saved/AnimationConnection/20261014/SlideConnectionResult.json').read_text())
    paths = [p.split('.')[0] for p in receipt['created']]
    assert len(paths) == 9 and len(set(paths)) == 9
    assert all(p.endswith('/CHT_PDPlayer_Slide') or p.endswith('/PSN_PDSlide')
               or '/Databases/PlayerSlide/PSD_PDSlide_' in p for p in paths)
    assets = [unreal.load_asset(p) for p in paths]
    assert all(assets)
    parent = unreal.load_asset('/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/CHT_PoseSearchDatabases')
    branch = next(a for a in assets if a.get_name() == 'CHT_PDPlayer_Slide')
    assert unreal.TPSPortAnimationLibrary.remove_gated_database_chooser_row(parent, branch, 'TPSUsesSlideSearch')
    expected = json.loads((root / 'Saved/AnimationConnection/20261014/CHT_PoseSearchDatabases.json').read_text())
    actual = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(parent, [], False))
    expected_fields = {p['name']: p['value'] for p in expected['object']['properties']}
    actual_fields = {p['name']: p['value'] for p in actual['object']['properties']}
    differences = {k: [expected_fields.get(k), actual_fields.get(k)]
                   for k in set(expected_fields) | set(actual_fields) if expected_fields.get(k) != actual_fields.get(k)}
    assert not differences, differences
    assert unreal.EditorAssetLibrary.save_loaded_asset(parent, False)
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_modified_asset_files([str(root / 'Content/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/CHT_PoseSearchDatabases.uasset')])
    options = unreal.AssetRegistryDependencyOptions(include_hard_package_references=True, include_soft_package_references=True)
    outside = {p: [str(ref) for ref in registry.get_referencers(p, options) if str(ref) not in paths] for p in paths}
    assert not any(outside.values()), outside
    assert unreal.EditorAssetLibrary.delete_loaded_assets(assets)
    missing = [p for p in paths if unreal.EditorAssetLibrary.does_asset_exist(p)]
    assert not missing, missing
    result = {'passed': True, 'restored_chooser_authored_properties': True, 'deleted_packages': paths,
              'outside_referencers': outside, 'source_slide_clips_preserved': True}
    (out / 'AssetRemoval.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('SLIDE_BRANCH_REMOVED', len(paths))
    return result
