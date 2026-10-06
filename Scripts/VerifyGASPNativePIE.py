"""Run in single-process PIE with a dedicated server and two clients.

Changes live instances only. Captures the new native variables as well as the
existing replicated snapshot, and writes Saved/TPSNativeAudit/pie_validation.json.
"""
import json
import math
from pathlib import Path
import unreal


def start_native_probe():
    if getattr(unreal, '_gasp_native_probe', None) is not None:
        raise RuntimeError('Native locomotion probe already running')
    state = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    clients = [w for w in state['worlds'] if w['net_mode'] == 'Client']
    if len(clients) != 2:
        raise RuntimeError('Expected a dedicated server and two client worlds')
    local = next(p for p in clients[0]['pawns'] if p['locally_controlled'])
    pawn = unreal.find_object(None, local['path'])
    samples, errors = [], []

    def require(condition, message):
        if not condition:
            errors.append(message)

    def capture(label):
        sample = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
        sample['label'] = label
        for world in sample['worlds']:
            for info in world['pawns']:
                actor = unreal.find_object(None, info['path'])
                anim = actor.get_editor_property('Mesh').get_anim_instance()
                require(isinstance(anim, unreal.TPSAnimInstance), label + ': native AnimInstance missing')
                if not isinstance(anim, unreal.TPSAnimInstance):
                    continue
                require(anim.get_class().get_path_name() == '/Game/PADO/Player/ABP_PADOPlayer.ABP_PADOPlayer_C', label + ': wrong production AnimBP')
                if world['net_mode'] == 'Client':
                    require(anim.get_editor_property('CurrentSelectedAnim') is not None, label + ': Motion Matching selected no animation')
                    require(anim.get_editor_property('CurrentSelectedDatabase') is not None, label + ': Motion Matching selected no database')
                values = {}
                for name in ['Speed2D', 'AccelerationAmount', 'HasVelocity', 'HasAcceleration',
                             'TargetRotationDelta', 'MovementMode', 'MovementState', 'RotationMode', 'Gait', 'Stance']:
                    value = anim.get_editor_property(name)
                    values[name] = value if isinstance(value, (int, float, bool)) else str(value)
                info['native_locomotion'] = values
                require(math.isfinite(values['Speed2D']) and math.isfinite(values['TargetRotationDelta']), label + ': non-finite native calculation')
                require(0 <= values['AccelerationAmount'] <= 1.00001, label + ': acceleration outside normalized range')
        driven = next(p for w in sample['worlds'] for p in w['pawns'] if p['path'] == local['path'])
        if label == 'Crouched':
            require(driven['native_state']['crouched'], 'Crouch snapshot was not updated')
            require('CROUCH' in driven['native_locomotion']['Stance'], 'Native stance was not updated')
        elif label == 'Standing':
            require(not driven['native_state']['crouched'], 'Standing snapshot was not updated')
        elif label == 'Jumping':
            require(driven['native_state']['falling'], 'Jump snapshot was not updated')
            require('IN_AIR' in driven['native_locomotion']['MovementMode'], 'Native movement mode was not updated')
        elif label == 'Landed':
            require(not driven['native_state']['falling'], 'Landing snapshot was not updated')
        elif label in ('Aim', 'Sprint'):
            require(driven['native_locomotion']['Speed2D'] > 10, label + ': native speed was not updated')
            require('MOVING' in driven['native_locomotion']['MovementState'], label + ': native movement state was not updated')
            if label == 'Aim':
                require('AIM' in driven['native_locomotion']['RotationMode'], 'Native aim mode was not updated')
        samples.append(sample)
        print('GASP_NATIVE_PIE_SAMPLE=' + label)

    def move(seconds, aim, sprint):
        if not unreal.TPSPortTestLibrary.drive_client(clients[0]['pie_instance'], seconds,
                unreal.Vector2D(0, 1), aim, sprint, unreal.Rotator(yaw=90)):
            raise RuntimeError('Native client input drive failed')

    # Slate callbacks keep Python nonblocking; the client world clock controls stages.
    started = pawn.get_game_time_since_creation()
    stages = [
        (0.1, lambda: pawn.set_crouch_intent(True)),
        (0.7, lambda: capture('Crouched')),
        (0.8, lambda: pawn.set_crouch_intent(False)),
        (1.5, lambda: capture('Standing')),
        (1.6, pawn.jump), (1.85, lambda: capture('Jumping')),
        (2.0, pawn.stop_jumping), (3.3, lambda: capture('Landed')),
        (3.4, lambda: move(3.0, True, True)), (4.4, lambda: capture('Aim')),
        (6.8, lambda: move(2.0, False, True)), (7.7, lambda: capture('Sprint')),
        (9.8, lambda: capture('Released')),
    ]

    def finish():
        report = {'success': not errors, 'errors': errors, 'samples': samples}
        path = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'TPSNativeAudit/pie_validation.json'
        path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(unreal._gasp_native_probe)
        unreal._gasp_native_probe = None
        print('GASP_NATIVE_PIE_COMPLETED=' + str(not errors) + ' ' + json.dumps(errors))

    def tick(_delta):
        try:
            elapsed = pawn.get_game_time_since_creation() - started
            while stages and elapsed >= stages[0][0]:
                _, operation = stages.pop(0)
                operation()
            if not stages:
                finish()
        except Exception as error:
            errors.append(str(error))
            finish()

    unreal._gasp_native_probe = unreal.register_slate_post_tick_callback(tick)
    print('GASP_NATIVE_PIE_STARTED')


start_native_probe()
