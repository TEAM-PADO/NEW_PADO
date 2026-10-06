"""Exercise both animation backends on game-thread and worker updates in PIE.

Run with RESIDUAL_MODE='baseline' before migrating, then 'compare' afterward.
Uses live instances only; records functional invariants, not pose search's
nondeterministic clip choices. Dedicated server + two clients are required.
"""
import json
import math
from pathlib import Path
import unreal

MODE = globals().get('RESIDUAL_MODE', 'compare')
FOLDER = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'TPSMigration/ResidualLogic'


def start():
    if getattr(unreal, '_residual_anim_probe', None):
        raise RuntimeError('Probe already running')
    state = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    clients = [w for w in state['worlds'] if w['net_mode'] == 'Client']
    assert len(clients) == 2 and all(len(w['pawns']) == 2 for w in state['worlds'])
    local = next(p for p in clients[0]['pawns'] if p['locally_controlled'])
    pawn = unreal.find_object(None, local['path'])
    anims = [unreal.find_object(None, p['path']).get_editor_property('Mesh').get_anim_instance()
             for w in state['worlds'] for p in w['pawns']]
    original = [(a, a.get_editor_property('UseExperimentalStateMachine'),
                 a.get_editor_property('UseThreadSafeUpdateAnimation'), a.get_editor_property('LocomotionSetup')) for a in anims]
    errors, samples, stages = [], [], []

    def configure(experimental, threaded):
        for a in anims:
            a.set_editor_property('UseExperimentalStateMachine', experimental)
            a.set_editor_property('UseThreadSafeUpdateAnimation', threaded)
            a.set_editor_property('LocomotionSetup', 1 if experimental else 0)

    def capture(label, experimental, threaded, expected):
        s = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
        s.update(label=label, experimental=experimental, threaded=threaded)
        for w in s['worlds']:
            for p in w['pawns']:
                a = unreal.find_object(None, p['path']).get_editor_property('Mesh').get_anim_instance()
                speed = a.get_editor_property('Speed2D')
                props = {n: str(a.get_editor_property(n)) for n in ['StateMachineState','BlendStackInputs','NoValidAnim','Search Cost']}
                props['speed'] = speed
                props['has_owner'] = a.get_editor_property('HasOwningActor')
                props['databases'] = len(a.get_editor_property('ValidDatabases'))
                props['valid_anims'] = len(a.get_editor_property('ValidAnims'))
                props['experimental'] = a.get_editor_property('UseExperimentalStateMachine')
                props['threaded'] = a.get_editor_property('UseThreadSafeUpdateAnimation')
                props['locomotion_setup'] = a.get_editor_property('LocomotionSetup')
                p['residual'] = props
                if (props['experimental'] != experimental or props['threaded'] != threaded
                        or props['locomotion_setup'] != (1 if experimental else 0)):
                    errors.append(label + ': animation backend/update path was not selected')
                if not math.isfinite(speed) or not props['has_owner']:
                    errors.append(label + ': invalid native snapshot')
                if w['net_mode'] == 'Client':
                    if not experimental and (not a.get_editor_property('CurrentSelectedAnim') or not a.get_editor_property('CurrentSelectedDatabase')):
                        errors.append(label + ': Motion Matching missing a result')
                    if experimental and not a.get_editor_property('NoValidAnim'):
                        text = a.get_editor_property('BlendStackInputs').export_text()
                        if 'Anim_' not in text or 'Animation' not in text:
                            errors.append(label + ': BlendStack accepted an empty animation')
                if p['path'] == local['path']:
                    if expected == 'moving' and speed < 10:
                        errors.append(label + ': movement was not updated')
                    if expected == 'crouch' and not p['native_state']['crouched']:
                        errors.append(label + ': crouch was not updated')
                    if expected == 'jump' and not p['native_state']['falling']:
                        errors.append(label + ': jump was not updated')
                    if experimental and expected == 'moving' and 'LOCOMOTION' not in props['StateMachineState']:
                        errors.append(label + ': BlendStack did not enter locomotion')
                    if experimental and expected == 'jump' and 'IN_AIR' not in props['StateMachineState']:
                        errors.append(label + ': BlendStack did not enter in-air')
        samples.append(s)
        print('RESIDUAL_ANIM_SAMPLE=' + label)

    for index, (experimental, threaded) in enumerate([(False, False), (True, False), (False, True), (True, True)]):
        base = index * 8.0
        prefix = ('BlendStack' if experimental else 'MotionMatching') + ('Worker' if threaded else 'GameThread')
        stages.extend([
            (base + .1, lambda e=experimental,t=threaded: configure(e,t)),
            (base + .8, lambda l=prefix,e=experimental,t=threaded: capture(l+'Idle',e,t,'idle')),
            (base + 1., lambda: unreal.TPSPortTestLibrary.drive_client(clients[0]['pie_instance'],1.6,unreal.Vector2D(0,1),False,True,unreal.Rotator(yaw=90))),
            (base + 2., lambda l=prefix,e=experimental,t=threaded: capture(l+'Moving',e,t,'moving')),
            (base + 3., lambda: pawn.set_crouch_intent(True)),
            (base + 3.6, lambda l=prefix,e=experimental,t=threaded: capture(l+'Crouch',e,t,'crouch')),
            (base + 3.8, lambda: pawn.set_crouch_intent(False)),
            (base + 4.5, pawn.jump),
            (base + 4.75, lambda l=prefix,e=experimental,t=threaded: capture(l+'Jump',e,t,'jump')),
            (base + 4.9, pawn.stop_jumping),
            (base + 6., lambda l=prefix,e=experimental,t=threaded: capture(l+'Landed',e,t,'idle')),
        ])
    started = pawn.get_game_time_since_creation()

    def finish():
        for a,e,t,setup in original:
            a.set_editor_property('UseExperimentalStateMachine',e)
            a.set_editor_property('UseThreadSafeUpdateAnimation',t)
            a.set_editor_property('LocomotionSetup',setup)
        unreal.unregister_slate_post_tick_callback(unreal._residual_anim_probe)
        unreal._residual_anim_probe = None
        result = dict(success=not errors, mode=MODE, errors=errors, samples=samples)
        FOLDER.mkdir(parents=True,exist_ok=True)
        (FOLDER/('PIEBaseline.json' if MODE=='baseline' else 'PIEValidation.json')).write_text(json.dumps(result,ensure_ascii=False,indent=2))
        print('RESIDUAL_ANIM_COMPLETED='+str(not errors)+' '+json.dumps(errors))

    def tick(_delta):
        try:
            elapsed = pawn.get_game_time_since_creation()-started
            while stages and elapsed >= stages[0][0]:
                _,operation=stages.pop(0)
                operation()
            if not stages:
                finish()
        except Exception as error:
            errors.append(str(error))
            finish()
    unreal._residual_anim_probe = unreal.register_slate_post_tick_callback(tick)
    print('RESIDUAL_ANIM_STARTED='+MODE)


start()
