"""One listen-server/two-player PIE check using real Enhanced Input processing.

Run start() after PIE is ready. Only live PIE objects and transient input are changed.
"""
import json
import math
import time
import traceback
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parents[1]


def start():
    assert Path(unreal.Paths.project_dir()).resolve() == ROOT.resolve()
    assert not getattr(unreal, '_pd_flashlight_probe', None), 'Probe already running'
    snapshot = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    server = next(w for w in snapshot['worlds'] if w['net_mode'] == 'ListenServer')
    client = next(w for w in snapshot['worlds'] if w['net_mode'] == 'Client')
    host = unreal.find_object(None, next(p['path'] for p in server['pawns'] if p['locally_controlled']))
    owner = unreal.find_object(None, next(p['path'] for p in client['pawns'] if p['locally_controlled']))
    peers = [unreal.find_object(None, p['path']) for w in snapshot['worlds'] for p in w['pawns']]
    action = unreal.load_asset('/Game/PADO/Player/Input/IA_Flashlight')
    context = unreal.load_asset('/Game/PADO/Player/Input/IMC_PADOPlayer')
    mappings = list(context.get_editor_property('default_key_mappings').get_editor_property('mappings'))
    rows = [m for m in mappings if m.get_editor_property('action') == action]
    assert len(rows) == 1 and str(rows[0].get_editor_property('key').get_editor_property('key_name')) == 'V'
    assert all(p.get_controller().get_editor_property('flashlight_action') == action for p in [host, owner])
    library = unreal.get_default_object(unreal.load_class(None, '/Script/Engine.SubsystemBlueprintLibrary'))

    def subsystem(pawn):
        return library.call_method('GetLocalPlayerSubsystem', args=(pawn.get_controller(),
            unreal.EnhancedInputLocalPlayerSubsystem.static_class()))

    systems = [subsystem(host), subsystem(owner)]
    assert all(systems) and action
    ids = [p.get_editor_property('player_state').get_editor_property('player_id') for p in [host, owner]]
    peer_ids = {p.get_path_name(): p.get_editor_property('player_state').get_editor_property('player_id') for p in peers}
    output = ROOT / 'Saved/Flashlight'
    output.mkdir(parents=True, exist_ok=True)
    state = {'start': time.monotonic(), 'stage': 0, 'samples': [], 'errors': [], 'handle': None}
    unreal._pd_flashlight_probe = state

    def sample(label, host_on, client_on, check_direction=False):
        rows = []
        for pawn in peers:
            identity = peer_ids[pawn.get_path_name()]
            expected = host_on if identity == ids[0] else client_on
            light = pawn.get_editor_property('flashlight')
            rotation = light.get_world_rotation()
            mesh = pawn.get_editor_property('mesh')
            socket = pawn.get_editor_property('flashlight_socket')
            expected_rotation = unreal.MathLibrary.transform_rotation(
                mesh.get_socket_transform(socket, unreal.RelativeTransformSpace.RTS_WORLD),
                light.get_editor_property('relative_rotation'))
            error = max(abs((getattr(rotation, a) - getattr(expected_rotation, a) + 180) % 360 - 180)
                        for a in ['pitch', 'yaw', 'roll'])
            expected_position = unreal.MathLibrary.transform_location(
                mesh.get_socket_transform(socket, unreal.RelativeTransformSpace.RTS_WORLD),
                light.get_editor_property('relative_location'))
            distance = (expected_position - light.get_world_location()).length()
            row = {'pawn': pawn.get_path_name(), 'player_id': identity,
                   'on': pawn.is_flashlight_on(), 'visible': light.is_visible(),
                   'angle_error': error, 'attachment_error_cm': distance,
                   'position': str(light.get_world_location()), 'rotation': str(rotation)}
            rows.append(row)
            assert pawn.is_flashlight_on() == expected, label + ': replicated state ' + pawn.get_path_name()
            assert light.is_visible() == expected, label + ': rendered visibility ' + pawn.get_path_name()
            assert light.get_attach_parent() == mesh and light.get_attach_socket_name() == socket
            assert distance < 0.1, label + ': light did not follow the socket'
            assert not light.get_editor_property('replicates'), 'Light transform must stay local'
            if expected and check_direction:
                assert math.isfinite(error) and error < 0.1, label + ': light did not inherit socket rotation'
        state['samples'].append({'label': label, 'rows': rows})
        print('FLASHLIGHT_SAMPLE=' + label)

    def turn_view():
        owner.get_controller().set_control_rotation(unreal.Rotator(pitch=-25, yaw=90))
        owner.set_crouch_intent(True)

    def kill():
        identity = ids[1]
        authority = next(p for p in peers if p.get_path_name().startswith(server['pawns'][0]['path'].split(':')[0])
                         and p.get_editor_property('player_state').get_editor_property('player_id') == identity)
        assert unreal.TPSPortTestLibrary.queue_world_call(authority.get_health_component(), 'Kill', 0)

    stages = [
        (0.1, lambda: sample('DefaultOff', False, False)),
        (1.2, lambda: sample('HostHeldOn', True, False, True)),
        (2.0, lambda: sample('HostReleasedStaysOn', True, False)),
        (3.3, lambda: sample('HostSecondPressOff', False, False)),
        (4.8, lambda: sample('ClientHeldOn', False, True, True)),
        (5.8, lambda: sample('ClientReleasedStaysOn', False, True)),
        (6.0, turn_view),
        (7.7, lambda: sample('CrouchAndViewDirection', False, True, True)),
        (8.0, lambda: owner.set_crouch_intent(False)),
        (9.0, lambda: sample('StandingAttachment', False, True, True)),
        (9.3, kill),
        (10.5, lambda: sample('DeathTurnsOff', False, False)),
        (12.0, lambda: sample('DeadInputRejected', False, False)),
    ]

    def finish():
        for system in systems:
            system.inject_input_vector_for_action(action, unreal.Vector(), [], [])
        unreal.unregister_slate_post_tick_callback(state['handle'])
        unreal._pd_flashlight_probe = None
        report = {'success': not state['errors'], 'errors': state['errors'], 'samples': state['samples']}
        (output / 'PIE.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        print('FLASHLIGHT_PIE_COMPLETE=' + str(report['success']))

    def tick(_delta):
        try:
            t = time.monotonic() - state['start']
            host_value = 0.5 <= t < 1.5 or 2.5 <= t < 2.8
            client_value = 4.0 <= t < 5.2 or 11.0 <= t < 11.3
            for system, value in zip(systems, [host_value, client_value]):
                system.inject_input_vector_for_action(action, unreal.Vector(int(value), 0, 0), [], [])
            while state['stage'] < len(stages) and t >= stages[state['stage']][0]:
                stages[state['stage']][1]()
                state['stage'] += 1
            if state['stage'] == len(stages):
                finish()
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('FLASHLIGHT_PIE_STARTED')
