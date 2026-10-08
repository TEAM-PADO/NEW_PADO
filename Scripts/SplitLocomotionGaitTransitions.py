"""One-time gait DB split, invoked through MCP after a normal editor build/restart.

Backups must exist in Saved/LocomotionSpeedFix/Before. Save only the affected
databases, normalization sets, Choosers and AnimBP after checking the split.
"""
import json
import re
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
FOLDER = ROOT / 'Saved/LocomotionSpeedFix'
DATA = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData'
LAYOUTS = [('Dense', 'Dense'), ('Sparse', 'Sparse'), ('Extreme_Sparse', 'ExtremeSparse')]


def names(database):
    return [database.get_animation_asset(i).get_name()
            for i in range(database.get_num_animation_assets())]


def migrate():
    assert ROOT == Path(__file__).resolve().parents[1]
    assert hasattr(unreal.TPSPortAnimationLibrary, 'split_gait_transition_database'), 'Restart after the normal build first'
    assert not (FOLDER / 'Migration.json').exists(), 'Migration already completed'
    plan = []
    for folder, chooser_suffix in LAYOUTS:
        chooser_path = DATA + '/CHT_PoseSearchDatabases_' + chooser_suffix
        chooser = unreal.load_asset(chooser_path)
        assert chooser is not None, chooser_path
        for gait in ['Run', 'Sprint']:
            source = f'{DATA}/Databases/{folder}/PSD_{folder}_Stand_{gait}_Loops'
            destination = source.removesuffix('_Loops') + '_Transitions'
            assert (FOLDER / 'Before' / (source.replace('/Game/', 'Content/') + '.uasset')).is_file(), source
            assert not unreal.EditorAssetLibrary.does_asset_exist(destination), destination
            loops = unreal.load_asset(source)
            original = names(loops)
            expected = {f'M_Neutral_Transition_{previous}_to_{gait}_{foot}foot'
                        for previous in (['Walk', 'Sprint'] if gait == 'Run' else ['Run', 'Walk'])
                        for foot in ['L', 'R']}
            expected.intersection_update(original)
            if not expected:
                print('NO_GAIT_TRANSITIONS=' + source)
                continue
            plan.append((loops, destination, chooser, original, expected))

    changed, reports = {}, []
    for loops, destination, chooser, original, expected in plan:
        transitions = unreal.EditorAssetLibrary.duplicate_asset(loops.get_path_name(), destination)
        assert transitions is not None, destination
        result = unreal.TPSPortAnimationLibrary.split_gait_transition_database(loops, transitions, chooser)
        assert result is not None, 'Split failed; original files have not been saved'
        report = json.loads(result)
        assert set(names(transitions)) == expected
        assert len(names(transitions)) == len(expected)
        assert set(names(loops)).isdisjoint(expected)
        assert sorted(names(loops) + names(transitions)) == sorted(original)
        normalization = loops.get_editor_property('NormalizationSet')
        assert transitions in normalization.get_editor_property('Databases')
        assert loops.get_editor_property('Schema') == transitions.get_editor_property('Schema')
        for asset in [loops, transitions, chooser, normalization]:
            changed[asset.get_path_name()] = asset
        reports.append(report)

    bp = unreal.load_asset('/Game/PADO/Player/ABP_PADOPlayer')
    node = unreal.find_object(None, bp.get_path_name() + ':AnimGraph.AnimGraphNode_MotionMatching_0')
    assert node is not None
    data = node.get_editor_property('Node')
    before = data.export_text()
    rate = data.get_editor_property('PlayRate')
    assert abs(rate.min - 0.85) < 0.0001 and abs(rate.max - 1.15) < 0.0001
    rate.set_editor_property('min', 0.55)
    data.set_editor_property('PlayRate', rate)
    node.set_editor_property('Node', data)
    after = node.get_editor_property('Node').export_text()
    without_rate = lambda text: re.sub(r'PlayRate=\(Min=[^,]+,Max=[^)]+\)', 'PlayRate=CHECKED', text)
    assert without_rate(before) == without_rate(after), 'Another Motion Matching setting changed'
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    changed[bp.get_path_name()] = bp
    for path, asset in changed.items():
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), path
    result = {'success': True, 'splits': reports, 'play_rate': [0.55, 1.15],
              'saved_assets': list(changed), 'live_coding': False}
    FOLDER.mkdir(parents=True, exist_ok=True)
    (FOLDER / 'Migration.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    print('GAIT_TRANSITION_SPLIT=' + json.dumps(result, ensure_ascii=False))


if __name__ == '__main__':
    migrate()
