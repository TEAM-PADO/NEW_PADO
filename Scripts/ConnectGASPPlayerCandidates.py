"""Reviewed data-only expansion. Run start() through Narsha MCP after building TPSPortEditor.

Keeps all existing rows, schemas, normalization sets and Chooser conditions. Backups
and per-database receipts go to Saved/AnimationConnection/20261014. No runtime list.
"""
import csv
import hashlib
import json
import shutil
import traceback
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
OUT = ROOT / 'Saved/AnimationConnection/20261014'
DATA = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/Databases/'


def start():
    assert ROOT == Path(__file__).resolve().parents[1]
    assert not unreal.EditorLevelLibrary.get_pie_worlds(True), 'End PIE before editing databases'
    assert not unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages(), 'Preserve unsaved authoring'
    assert not getattr(unreal, '_pado_candidate_connection', None), 'Connection already running'
    assert not (OUT / 'ConnectionResult.json').exists(), 'Already connected; inspect receipts before rerunning'
    plan_path = OUT / 'ConnectionPlan.json'
    if not plan_path.exists():
        plan_path = ROOT / 'Plan/기획_PM/GASP포팅/09_검증자료/ConnectionPlan.json'
    plan = json.loads(plan_path.read_text(encoding='utf-8'))
    queue, shared = [], []
    for layout in plan['layouts']:
        for group, paths in plan['groups'].items():
            package = DATA + layout + '/PSD_' + layout + '_' + group
            if unreal.EditorAssetLibrary.does_asset_exist(package):
                queue.append((package, paths))
            else:
                shared.append(package)
    report = {'status': 'running', 'unique_new_clips': plan['unique_clips'],
              'existing_layout_databases': len(queue), 'absent_layout_specializations': shared,
              'databases': [], 'errors': []}
    state = {'busy': False}

    def write():
        (OUT / 'ConnectionProgress.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')

    def tick(_delta):
        # Synchronous DDC waits can pump Slate. Never execute this callback recursively.
        if state['busy']:
            return
        state['busy'] = True
        try:
            if not queue:
                report['status'] = 'passed'
                (OUT / 'ConnectionResult.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
                unreal.unregister_slate_post_tick_callback(unreal._pado_candidate_connection)
                unreal._pado_candidate_connection = None
                print('PADO_CANDIDATES_CONNECTED', len(report['databases']), plan['unique_clips'])
                return
            package, paths = queue.pop(0)
            relative = package.replace('/Game/', 'Content/') + '.uasset'
            backup = OUT / 'Before' / relative
            assert not backup.exists(), 'Existing backup: inspect progress before retrying'
            backup.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / relative, backup)
            db = unreal.load_asset(package)
            before = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(
                db, ['DatabaseAnimationAssets', 'Schema', 'NormalizationSet', 'ExcludeFromDatabaseParameters'], False))
            before_values = {p['name']: p['value'] for p in before['object']['properties']}
            sequences = [unreal.load_asset(p) for p in paths]
            receipt = json.loads(unreal.TPSPortAnimationLibrary.append_locomotion_candidates(db, sequences, 0))
            assert receipt['success'], receipt
            after = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(
                db, list(before_values), False))
            after_values = {p['name']: p['value'] for p in after['object']['properties']}
            assert after_values['DatabaseAnimationAssets'][1:-1].startswith(before_values['DatabaseAnimationAssets'][1:-1] + ','), 'Existing rows changed'
            assert all(after_values[k] == v for k, v in before_values.items() if k != 'DatabaseAnimationAssets'), 'Search contract changed'
            assert unreal.EditorAssetLibrary.save_loaded_asset(db, only_if_is_dirty=False), package
            index = json.loads(unreal.TPSPortAnimationLibrary.verify_pose_search_index(db))
            indexed = {e['animation'].split('.')[0]: e['poses'] for e in index.get('entries', [])}
            assert all(indexed.get(p, 0) > 0 for p in paths), 'An added candidate has no searchable poses'
            receipt.update(candidates=paths, candidate_pose_counts={p: indexed[p] for p in paths},
                           index_poses=index['poses'], existing_rows_preserved=True,
                           before_sha256=hashlib.sha256(backup.read_bytes()).hexdigest(),
                           after_sha256=hashlib.sha256((ROOT / relative).read_bytes()).hexdigest())
            report['databases'].append(receipt)
            write()
        except Exception:
            report['status'] = 'failed'
            report['errors'].append(traceback.format_exc())
            write()
            unreal.unregister_slate_post_tick_callback(unreal._pado_candidate_connection)
            unreal._pado_candidate_connection = None
            unreal.log_error(report['errors'][-1])
        finally:
            state['busy'] = False

    OUT.mkdir(parents=True, exist_ok=True)
    write()
    unreal._pado_candidate_connection = unreal.register_slate_post_tick_callback(tick)
    print('PADO_CANDIDATE_CONNECTION_STARTED', len(queue))
