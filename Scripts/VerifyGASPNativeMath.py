"""Run inside the editor with GASP_VERIFY_MODE='baseline' or 'compare'."""
import itertools
import json
import math
import re
from pathlib import Path

import unreal

MODE = globals().get('GASP_VERIFY_MODE', 'compare')
ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
AUDIT = ROOT / 'Saved/TPSNativeAudit'
BP = unreal.load_asset(globals().get('GASP_VERIFY_BLUEPRINT', '/Game/PADO/Player/ABP_PADOPlayer'))
if MODE == 'compare' and not unreal.TPSPortLocomotionLibrary.prepare_animation_math_verification(BP):
    raise RuntimeError('Could not initialize native animation bindings for verification')
CDO = unreal.get_default_object(BP.generated_class())
QUERIES = ['IsMoving', 'IsStarting', 'IsPivoting', 'CalculateRelativeAccelerationAmount',
           'ShouldTurnInPlace', 'ShouldSpinTransition', 'JustLanded_Light', 'JustLanded_Heavy',
           'Get_AOValue', 'Get_AO_Yaw', 'Get_LeanAmount', 'Get_TrajectoryTurnAngle', 'Get_LandVelocity',
           'Get_StrafeYawRotationOffset', 'Get_MMBlendTime', 'Get_MMInterruptMode',
           'Get_OffsetRootTranslationHalfLife', 'Get_OffsetRootTranslationRadius',
           'Get_OrientationWarpingWarpingSpace', 'Get_MMNotifyRecencyTimeOut',
           'AllowFootPinning', 'Get_MovementDirectionThresholds']

# Keep the recorded BP result keys while querying the inherited native functions.
# Ordinary BP forwarding definitions were removed after their bindings were ported.
NATIVE_QUERIES = dict(zip(QUERIES, [
    'TPSIsMoving', 'TPSIsStarting', 'TPSIsPivoting', 'TPSCalculateRelativeAccelerationAmount',
    'TPSShouldTurnInPlace', 'TPSShouldSpinTransition', 'TPSJustLandedLight', 'TPSJustLandedHeavy',
    'TPSGetAOValue', 'TPSGetAOYaw', 'TPSGetLeanAmount', 'TPSGetTrajectoryTurnAngle', 'TPSGetLandVelocity',
    'TPSGetStrafeYawRotationOffset', 'TPSGetMMBlendTime', 'TPSGetMMInterruptMode',
    'TPSGetOffsetRootTranslationHalfLife', 'TPSGetOffsetRootTranslationRadius',
    'TPSGetOrientationWarpingSpace', 'TPSGetMMNotifyRecencyTimeOut',
    'TPSAllowFootPinning', 'TPSGetMovementDirectionThresholds']))


def query(name):
    if MODE == 'baseline':
        return CDO.call_method(name)
    result = CDO.call_method(NATIVE_QUERIES[name])
    if name == 'Get_MovementDirectionThresholds':
        # The old BP returned an asset struct; C++ exposes its four numeric outputs.
        thresholds = CDO.get_editor_property('MovementDirectionThresholds').copy()
        for field, number in zip(['FL', 'FR', 'BL', 'BR'], result):
            source_set(thresholds, field, number)
        return thresholds
    return result

FIELDS = {}
for path in (AUDIT / 'anim').glob('*.t3d'):
    for field in re.findall(r'\b([A-Za-z][A-Za-z0-9]*_\d+_[A-F0-9]{32})\b', path.read_text(encoding='utf-8')):
        FIELDS.setdefault(field.split('_')[0], field)


def source_set(source, name, value):
    source.set_editor_property(FIELDS.get(name, name), value)


def normalize(value):
    if isinstance(value, (bool, int, float, str)):
        return value
    if isinstance(value, (unreal.Vector, unreal.Vector2D, unreal.Quat)):
        return [float(getattr(value, p)) for p in ('x', 'y', 'z', 'w') if hasattr(value, p)]
    if isinstance(value, unreal.StructBase):
        return value.export_text()
    return str(value)


def equal(a, b):
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(equal(x, y) for x, y in zip(a, b))
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return math.isclose(a, b, rel_tol=1e-5, abs_tol=1e-5)
    if isinstance(a, str) and isinstance(b, str) and a.startswith('(') and b.startswith('('):
        # Struct export text retains field names, but compares numeric values with
        # the same tolerance as vector/scalar outputs (float BP pins vs doubles).
        numeric = r'(?<==)[+-]?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?'
        if re.sub(numeric, '#', a) == re.sub(numeric, '#', b):
            before, after = re.findall(numeric, a), re.findall(numeric, b)
            return len(before) == len(after) and all(equal(float(x), float(y)) for x, y in zip(before, after))
    return a == b


keys = ['MovementMode', 'MovementMode_LastFrame', 'MovementState', 'MovementState_LastFrame',
        'RotationMode', 'RotationMode_LastFrame', 'Gait', 'Gait_LastFrame', 'Stance', 'Stance_LastFrame',
        'MovementDirection', 'MovementDirectionLastFrame', 'MovementDirectionBias',
        'Velocity', 'Velocity_LastFrame', 'Acceleration', 'VelocityAcceleration', 'Speed2D',
        'Trj_FutureVelocity', 'RootTransform', 'CharacterTransform', 'HeavyLandSpeedThreshold',
        'UseExperimentalStateMachine', 'OffsetRootBoneEnabled', 'CurrentDatabaseTags', 'CharacterProperties',
        'TargetRotation', 'TargetRotationDelta', 'MovementDirectionThresholds']
original = {k: CDO.get_editor_property(k) for k in keys}
enum_types = {k: type(original[k]) for k in keys if k in ('MovementMode', 'MovementState', 'RotationMode', 'Gait', 'Stance', 'MovementDirection', 'MovementDirectionBias')}

cases = []
for ground, moving, gait, stance, rotation in itertools.product([True, False], [True, False], ['WALK', 'RUN', 'SPRINT'], ['STAND', 'CROUCH'], ['ORIENT_TO_MOVEMENT', 'STRAFE', 'AIM']):
    cases.append(dict(ground=ground, moving=moving, gait=gait, stance=stance, rotation=rotation,
                      angle=80, speed=300 if moving else 0, land=-700, sm=False, max_accel=2048, max_decel=2048))
for angle in [-180, -140, -120, -60, -45, -40, 0, 30, 40, 45, 60, 120, 140, 180]:
    for sm in [False, True]:
        cases.append(dict(ground=True, moving=True, gait='RUN', stance='STAND', rotation='STRAFE',
                          angle=angle, speed=350, land=-699, sm=sm, max_accel=2048, max_decel=2048))
for land, limit in itertools.product([-700.01, -700, -699.99, 0, 699.99, 700, 700.01], [0, 2048]):
    cases.append(dict(ground=True, moving=False, gait='WALK', stance='STAND', rotation='AIM',
                      angle=0, speed=0, land=land, sm=False, max_accel=limit, max_decel=limit))

results = []
try:
    for i, case in enumerate(cases):
        for key, value in original.items():
            CDO.set_editor_property(key, value)
        for key, label in [('MovementMode', 'ON_GROUND' if case['ground'] else 'IN_AIR'),
                           ('MovementState', 'MOVING' if case['moving'] else 'IDLE'),
                           ('Gait', case['gait']), ('Stance', case['stance']), ('RotationMode', case['rotation'])]:
            CDO.set_editor_property(key, getattr(enum_types[key], label))
        CDO.set_editor_property('MovementDirection', enum_types['MovementDirection'].LL)
        CDO.set_editor_property('MovementDirectionBias', enum_types['MovementDirectionBias'].LEFT_FOOT_FORWARD)
        CDO.set_editor_property('Velocity', unreal.Vector(case['speed'], 0, 120 if not case['ground'] else 0))
        CDO.set_editor_property('VelocityAcceleration', unreal.Vector(1024, 512, 0))
        angle = math.radians(case['angle'])
        CDO.set_editor_property('Acceleration', unreal.Vector(math.cos(angle) * 2048, math.sin(angle) * 2048, 0) if case['moving'] else unreal.Vector())
        CDO.set_editor_property('Trj_FutureVelocity', unreal.Vector(math.cos(angle) * 500, math.sin(angle) * 500, 0))
        CDO.set_editor_property('Speed2D', case['speed'])
        CDO.set_editor_property('UseExperimentalStateMachine', case['sm'])
        # The recorded sample baseline uses this setting. The game adapter enables
        # it; compare identical inputs, then restore the authored game value below.
        CDO.set_editor_property('OffsetRootBoneEnabled', False)
        CDO.set_editor_property('RootTransform', unreal.Transform(rotation=unreal.Rotator(yaw=-70)))
        CDO.set_editor_property('CharacterTransform', unreal.Transform(rotation=unreal.Rotator(yaw=80)))
        source = original['CharacterProperties'].copy()
        source_set(source, 'CurrentMaxAcceleration', float(case['max_accel']))
        source_set(source, 'CurrentMaxDeceleration', float(case['max_decel']))
        source_set(source, 'JustLanded', True)
        source_set(source, 'LandVelocity', unreal.Vector(0, 0, case['land']))
        source_set(source, 'AimingRotation', unreal.Rotator(yaw=30, pitch=20))
        source_set(source, 'OrientationIntent', unreal.Rotator(yaw=60))
        for name in ['MovementMode', 'RotationMode', 'Gait', 'Stance']:
            source_set(source, name, CDO.get_editor_property(name))
        CDO.set_editor_property('CharacterProperties', source)
        values = {q: normalize(query(q)) for q in QUERIES}
        for update, properties in [('Update_MovementDirection', ['MovementDirection', 'MovementDirectionLastFrame', 'MovementDirectionThresholds']),
                                   ('Update_TargetRotation', ['TargetRotation', 'TargetRotationDelta']),
                                   ('Update_States', ['MovementMode', 'MovementMode_LastFrame', 'RotationMode', 'RotationMode_LastFrame',
                                                      'MovementState', 'MovementState_LastFrame', 'Gait', 'Gait_LastFrame', 'Stance', 'Stance_LastFrame'])]:
            native_update = {'Update_MovementDirection': 'TPSUpdateMovementDirection',
                             'Update_TargetRotation': 'TPSUpdateTargetRotation', 'Update_States': 'TPSUpdateStates'}
            CDO.call_method(update if MODE == 'baseline' else native_update[update])
            for prop in properties:
                values[update + '.' + prop] = normalize(CDO.get_editor_property(prop))
        results.append({'case': i, 'inputs': case, 'values': values})
finally:
    for key, value in original.items():
        CDO.set_editor_property(key, value)

if MODE == 'baseline':
    (AUDIT / 'math_baseline.json').write_text(json.dumps(results, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'mode': MODE, 'cases': len(results), 'comparisons': sum(len(r['values']) for r in results), 'success': True}))
else:
    baseline = json.loads((AUDIT / 'math_baseline.json').read_text(encoding='utf-8'))
    differences = []
    for before, after in zip(baseline, results):
        for name in before['values']:
            if not equal(before['values'][name], after['values'][name]):
                differences.append({'case': after['case'], 'function': name, 'before': before['values'][name], 'after': after['values'][name]})
    report = {'mode': MODE, 'success': len(baseline) == len(results) and not differences,
              'cases': len(results), 'comparisons': sum(len(r['values']) for r in results), 'differences': differences}
    (AUDIT / 'math_parity.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({**report, 'differences': differences[:15]}, ensure_ascii=False))
    if not report['success']:
        raise RuntimeError('GASP native calculations differ from the recorded Blueprint baseline')
