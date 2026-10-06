"""Native animation interface inventory, Execute_ dispatch and real Notify regression.

Reports/backups are generated under Saved. Human documentation belongs in Docs.
"""
import json
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
FOLDER = ROOT/'Saved/TPSMigration/NativeInterfaces'
ANIM = '/Game/PADO/Player/ABP_PADOPlayer'
NOTIFY = '/Game/PADO/GASP/Blueprints/AnimNotifies/BP_NotifyState_EarlyTransition'
NATIVE = '/Script/PADO.PDLocomotionAnimInterface'
RETIRED = ['/Game/PADO/GASP/Blueprints/BPI_SandboxCharacter_ABP',
           '/Game/PADO/GASP/Blueprints/Data/BPI_InteractionTransform']


def references():
    options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True, include_hard_package_references=True,
        include_searchable_names=True, include_soft_management_references=True,
        include_hard_management_references=True)
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    return {p: [str(v) for v in registry.get_referencers(p, options) or []] for p in RETIRED}


def verify(check_references=True):
    bp, notify = unreal.load_asset(ANIM), unreal.load_asset(NOTIFY)
    native = unreal.load_class(None, NATIVE)
    cdo = unreal.get_default_object(bp.generated_class())
    assert unreal.SystemLibrary.does_implement_interface(cdo, native)
    for asset in [bp, notify]:
        assert 'UP_TO_DATE' in str(asset.get_editor_property('status')), asset
    bindings = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_function_bindings(bp, [notify]))
    assert not bindings['ordinary_functions'] and not bindings['interfaces'], bindings['interfaces']
    before = json.loads((FOLDER/'BindingsBefore.json').read_text())
    names = {name for interface in before['interfaces'] for name in interface['functions']}
    stale = [b for b in bindings['bindings'] if b['name'] in names]
    assert not stale, stale
    anim_graphs = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_graphs(bp))
    assert not any(g['name'] in names for g in anim_graphs['graphs'])
    notify_graphs = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_graphs(notify))
    text = json.dumps(notify_graphs)
    assert all(p not in text for p in RETIRED)
    calls = [n for g in notify_graphs['graphs'] for n in g['nodes']
             if n.get('function') in ['GetGait', 'SetNotifyTransitionReTransition', 'SetNotifyTransitionToLoop']]
    assert len(calls) == 3
    assert all(any(p.get('subtype') == NATIVE for p in n['pins']) for n in calls)
    gait = next(n for n in calls if n['function'] == 'GetGait')
    assert any(p.get('subtype') == '/Script/PADO.ETPSGait' for p in gait['pins'])
    # Clip-authored Notify settings retain their original type and display values.
    notify_cdo = unreal.get_default_object(notify.generated_class())
    assert type(notify_cdo.get_editor_property('GaitNotEqual')).__name__ == 'E_Gait'
    refs = references() if check_references else None
    if refs is not None: assert not any(refs.values()), refs
    result = dict(success=True, ordinary_functions=0, local_interface_graphs=0,
                  native_interface=NATIVE, native_functions=7, notify_native_calls=3,
                  stale_references=stale, retired_interface_references=refs,
                  graphs=len(anim_graphs['graphs']), nodes=sum(len(g['nodes']) for g in anim_graphs['graphs']))
    for name, data in [('StructureValidation', result), ('BindingsAfter', bindings), ('NotifyGraphsAfter', notify_graphs)]:
        (FOLDER/(name+'.json')).write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
    print('NATIVE_INTERFACE_STRUCTURE='+json.dumps(result))
    return result


def verify_dispatch(instance=None):
    bp = unreal.load_asset(ANIM)
    if instance is None:
        assert unreal.TPSPortLocomotionLibrary.prepare_animation_math_verification(bp)
        instance = unreal.get_default_object(bp.generated_class())
    report = json.loads(unreal.TPSPortLocomotionLibrary.verify_gasp_interface_dispatch(instance))
    assert report['success'], report
    return report


def verify_notify(mode='compare'):
    state = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    world = next(w for w in state['worlds'] if w['net_mode'] == 'Client')
    player = next(p for p in world['pawns'] if p['locally_controlled'])
    mesh = unreal.find_object(None, player['path']).get_editor_property('Mesh')
    anim = mesh.get_anim_instance()
    notify = unreal.new_object(unreal.load_asset(NOTIFY).generated_class())
    fields = ['Gait', 'NotifyTransition_Re-Transition', 'NotifyTransition_ToLoop']
    original = {k: anim.get_editor_property(k) for k in fields}
    gait_type = type(original['Gait'])
    filter_type = type(notify.get_editor_property('GaitNotEqual'))
    condition_type = type(notify.get_editor_property('TransitionCondition'))
    destination_type = type(notify.get_editor_property('TransitionDestination'))
    results = []
    try:
        for gait_index,gait in enumerate(['WALK','RUN','SPRINT']):
            for excluded in ['WALK','RUN','SPRINT']:
                for condition in ['ALWAYS','GAIT_NOT_EQUAL']:
                    for destination in ['RE_TRANSITION','TRANSITION_TO_LOOP']:
                        assert unreal.TPSPortLocomotionLibrary.set_gasp_interface_test_gait(anim,gait_index)
                        anim.call_method('TPSSetNotifyTransitionReTransition',args=(False,))
                        anim.call_method('TPSSetNotifyTransitionToLoop',args=(False,))
                        notify.set_editor_property('GaitNotEqual',getattr(filter_type,excluded))
                        notify.set_editor_property('TransitionCondition',getattr(condition_type,condition))
                        notify.set_editor_property('TransitionDestination',getattr(destination_type,destination))
                        returned = unreal.TPSPortLocomotionLibrary.tick_gasp_interface_test_notify(notify,mesh,True)
                        actual = {k:anim.get_editor_property(k) for k in fields[1:]}
                        active = condition == 'ALWAYS' or gait != excluded
                        assert actual[fields[1]] == (active and destination == 'RE_TRANSITION'), actual
                        assert actual[fields[2]] == (active and destination == 'TRANSITION_TO_LOOP'), actual
                        results.append(dict(gait=gait,excluded=excluded,condition=condition,destination=destination,
                                            returned=returned,flags=actual,name=notify.call_method('GetNotifyName')))
        # A blending-out context must suppress the same Notify destinations.
        for destination in ['RE_TRANSITION','TRANSITION_TO_LOOP']:
            notify.set_editor_property('TransitionCondition',getattr(condition_type,'ALWAYS'))
            notify.set_editor_property('TransitionDestination',getattr(destination_type,destination))
            anim.call_method('TPSSetNotifyTransitionReTransition',args=(False,))
            anim.call_method('TPSSetNotifyTransitionToLoop',args=(False,))
            unreal.TPSPortLocomotionLibrary.tick_gasp_interface_test_notify(notify,mesh,False)
            assert not any(anim.get_editor_property(k) for k in fields[1:])
    finally:
        index = next(i for i,n in enumerate(['WALK','RUN','SPRINT']) if original['Gait'] == getattr(gait_type,n))
        assert unreal.TPSPortLocomotionLibrary.set_gasp_interface_test_gait(anim,index)
        anim.call_method('TPSSetNotifyTransitionReTransition',args=(original[fields[1]],))
        anim.call_method('TPSSetNotifyTransitionToLoop',args=(original[fields[2]],))
    if mode == 'baseline':
        path = FOLDER/'NotifyBaseline.json'
        assert not path.exists(), 'Do not overwrite original Notify behavior'
        path.write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')
    else:
        baseline = json.loads((FOLDER/'NotifyBaseline.json').read_text(encoding='utf-8'))
        assert results == baseline, 'Notify behavior/name changed'
    result = dict(success=True, mode=mode, cases=len(results), comparisons=len(results)*3,
                  inactive_context_cases=2, results=results)
    (FOLDER/('NotifyBaselineValidation.json' if mode=='baseline' else 'NotifyValidation.json')).write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print('NATIVE_NOTIFY='+json.dumps(dict(success=True,mode=mode,cases=len(results),comparisons=len(results)*3)))
    return result
