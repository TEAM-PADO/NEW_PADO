"""Summarize recorded actual-input peer and camera evidence (ordinary Python)."""
import json
import math
from pathlib import Path


def analyze(folder):
    folder = Path(folder)
    rows = [json.loads(line) for line in (folder / 'Samples.jsonl').read_text(encoding='utf-8').splitlines()]
    settled = ('Idle', 'WalkStop', 'RunStop', 'StopBeforeCrouch', 'CrouchReleasedRetained',
               'CrouchStop', 'StandReleased', 'Landed', 'SprintCrouchStop',
               'SprintAutoExitReleased', 'JumpFromCrouchLanded', 'RapidFinalSettled', 'FinalStop')
    checks = []
    for name in settled:
        row = next(row for row in reversed(rows) if row['case'] == name)
        peers = row['peers']
        error = max(math.dist(a['location'], b['location']) for a in peers for b in peers)
        same = len({(p['crouched'], p['sliding'], p['movement_mode']) for p in peers}) == 1
        checks.append({'case': name, 'position_error_cm': error, 'same_posture_and_slide': same,
                       'passed': len(peers) == 3 and same and error < 15})
    local = [(r, next(p for p in r['peers'] if p['local'])) for r in rows]
    custom_mode_samples = [p for row in rows for p in row['peers'] if p['custom_mode_active']]
    removed_db_samples = [p for row in rows for p in row['peers']
                         if '/PlayerSlide/' in (p['selected_database'] or '')]
    sprint_crouch = [p for row, p in local if row['case'] == 'SprintCrouchReleasedRetained' and row['stage_t'] > .5]
    sprint_exit = [p for row, p in local if row['case'] == 'CrouchToSprint' and row['stage_t'] > .5]
    jump_exit = [p for row, p in local if row['case'] == 'JumpFromCrouchAir']
    action_checks = {'held_sprint_does_not_undo_later_crouch': bool(sprint_crouch) and all(p['crouched'] for p in sprint_crouch),
                     'new_sprint_press_clears_toggle': bool(sprint_exit) and all(not p['crouched'] and not p['wants_crouch'] and p['speed'] > 450 for p in sprint_exit),
                     'crouch_jump_starts_in_air': bool(jump_exit) and any(p['falling'] and not p['crouched'] and not p['wants_crouch'] for p in jump_exit)}
    crouch_samples = [p for r, p in local if r['case'] == 'CrouchReleasedRetained']
    transitions = []
    for (previous, a), (row, b) in zip(local, local[1:]):
        if a['crouched'] != b['crouched'] and row['case'] == 'CrouchPressHold':
            transitions.append({'dt': row['t'] - previous['t'],
                                'capsule_z_step': b['location'][2] - a['location'][2],
                                'view_z_step': b['camera']['view_location'][2] - a['camera']['view_location'][2],
                                'camera_target_offset': b['camera']['target_offset']})
    result = {'passed': all(c['passed'] for c in checks) and not custom_mode_samples and not removed_db_samples
              and bool(sprint_crouch) and all(p['speed'] <= 160 and p['crouched'] for p in sprint_crouch)
              and all(action_checks.values())
              and all(p['crouched'] for p in crouch_samples),
              'checks': checks, 'max_settled_position_error_cm': max(c['position_error_cm'] for c in checks),
              'custom_mode_samples': len(custom_mode_samples), 'removed_db_samples': len(removed_db_samples),
              'sprint_crouch_peak_settled_speed': max((p['speed'] for p in sprint_crouch), default=None),
              'action_checks': action_checks,
              'crouch_retained_after_release': bool(crouch_samples) and all(p['crouched'] for p in crouch_samples),
              'first_crouch_camera_transition': transitions,
              'observed_animations': sorted({p['selected_animation'] for r in rows for p in r['peers'] if p['selected_animation']})}
    (folder / 'NetworkChecks.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    return result


if __name__ == '__main__':
    import sys
    result = analyze(sys.argv[1])
    print(json.dumps({k: v for k, v in result.items() if k != 'observed_animations'}, indent=2))
    raise SystemExit(0 if result['passed'] else 1)
