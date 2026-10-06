"""Compare native predicates with expressions read from the original BP export.

The reference evaluator consumes the saved node/pin links, rather than a second
copy of the C++ rules. Engine state clocks and animation-completion results are
explicit inputs; the four-mode PIE probe exercises their actual graph bindings.
"""
import json
import random
import struct
from pathlib import Path
import unreal

root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
folder = root/'Saved/TPSMigration/ResidualLogic'
graphs = json.loads((folder/'GraphsBefore.json').read_text())['graphs']
rules = [(int(g['path'].split('AnimStateTransitionNode_')[-1].split('.')[0]),g)
         for g in graphs if g['class']=='AnimationTransitionGraph' and 'AnimStateTransitionNode_' in g['path']]
assert len(rules)==17
bp = unreal.load_asset('/Game/PADO/Player/ABP_PADOPlayer')
assert unreal.TPSPortLocomotionLibrary.prepare_animation_math_verification(bp)
cdo = unreal.get_default_object(bp.generated_class())
keys = ['HasVelocity','HasAcceleration','Speed2D','UseExperimentalStateMachine','NoValidAnim',
        'Stance','Stance_LastFrame','Gait','Gait_LastFrame','MovementDirection','MovementDirectionLastFrame',
        'MovementMode','TargetRotation','TargetRotationOnTransitionStart','TargetRotationDelta',
        'BlendStackInputs','NotifyTransition_Re-Transition','NotifyTransition_ToLoop','Trj_CurrentVelocity','Trj_FutureVelocity']
original = {k:cdo.get_editor_property(k) for k in keys}
original = {k:v.copy() if isinstance(v,unreal.StructBase) else v for k,v in original.items()}


def members(value):
    return [getattr(type(value),n) for n in dir(type(value)) if n.isupper() and not n.startswith('_') and hasattr(getattr(type(value),n),'value')]


def reference(graph, time, complete):
    by_pin = {p['id']:(n,p) for n in graph['nodes'] for p in n['pins']}
    memo = {}

    def output(identifier):
        if identifier in memo:return memo[identifier]
        node,pin=by_pin[identifier]
        ins={p['name']:p for p in node['pins'] if p['input']}

        def value(name):
            p=ins[name]
            if p['links']:return output(p['links'][0])
            text=p['default']
            if p['type']=='bool':return text.lower()=='true'
            if p['type'] in ('real','int'):return float(text or 0)
            if p['type']=='byte':
                typ=type(original['MovementMode'])
                return typ.IN_AIR if text=='NewEnumerator5' else typ.ON_GROUND
            return text

        cls=node['class']; fn=node.get('function')
        if cls=='K2Node_VariableGet':result=cdo.get_editor_property(node['variable'])
        elif cls=='K2Node_AnimGetter':result=time
        elif cls=='K2Node_BreakStruct':
            source=next(p['name'] for p in node['pins'] if p['input'] and p['links'])
            result=value(source).get_editor_property(pin['name'])
        elif cls=='K2Node_EnumInequality':result=value('A')!=value('B')
        elif cls=='K2Node_EnumEquality':result=value('A')==value('B')
        elif cls=='K2Node_Select':result=value('Option 1' if value('Index') else 'Option 0')
        elif fn in ('BooleanAND','BooleanOR'):
            values=[value(n) for n,p in ins.items() if p['type']=='bool']
            result=all(values) if fn=='BooleanAND' else any(values)
        elif fn=='Not_PreBool':result=not value('A')
        elif fn=='Greater_DoubleDouble':result=value('A')>value('B')
        elif fn=='Less_DoubleDouble':result=value('A')<value('B')
        elif fn=='Array_Contains':result=any(str(v).lower()==str(value('ItemToFind')).lower() for v in value('TargetArray'))
        elif fn=='NormalizedDeltaRotator':result=(value('A').yaw-value('B').yaw+180)%360-180
        elif fn=='Abs':result=abs(struct.unpack('f',struct.pack('f',value('A')))[0])
        elif fn=='IsAnimationAlmostComplete':result=complete
        elif fn:
            native = {'IsMoving': 'TPSIsMoving', 'IsPivoting': 'TPSIsPivoting',
                      'ShouldTurnInPlace': 'TPSShouldTurnInPlace'}
            result=cdo.call_method(native.get(fn,fn))
        else:raise RuntimeError('Unsupported original expression: '+str(node))
        memo[identifier]=result
        return result

    result=next(n for n in graph['nodes'] if n['class']=='AnimGraphNode_TransitionResult')
    pin=next(p for p in result['pins'] if p['name']=='bCanEnterTransition')
    return output(pin['links'][0]) if pin['links'] else pin['default']=='true'


times=[-.00001,0.,.00001,.49999,.5,.50001,.74999,.75,.75001,2.99999,3.,3.00001]
rand=random.Random(41)
cases=[dict(time=t, complete=bool(i%2), moving=bool(i%3), changed=bool(i%2),
            tags=tags, loop=bool(i%2), notify=bool(i%3), yaw=yaw, ground=bool(i%2))
       for i,t in enumerate(times) for tags in [[],['Pivot'],['Start'],['TurnInPlace']] for yaw in [0,90,90.00001,180]]
cases += [dict(time=rand.choice(times),complete=bool(rand.getrandbits(1)),moving=bool(rand.getrandbits(1)),
               changed=bool(rand.getrandbits(1)),tags=rand.choice([[],['Pivot'],['Start'],['TurnInPlace'],['Pivot','Start']]),
               loop=bool(rand.getrandbits(1)),notify=bool(rand.getrandbits(1)),yaw=rand.choice([0,90,90.00001,180]),ground=bool(rand.getrandbits(1))) for _ in range(128)]
blend_fields={p['name'].split('_')[0]:p['name'] for _,g in rules for n in g['nodes'] if n['class']=='K2Node_BreakStruct' for p in n['pins'] if not p['input']}
differences=[]
try:
    for index,case in enumerate(cases):
        for name in ['HasVelocity','HasAcceleration']:cdo.set_editor_property(name,case['moving'])
        cdo.set_editor_property('Speed2D',400 if case['moving'] else 0)
        cdo.set_editor_property('UseExperimentalStateMachine',True)
        cdo.set_editor_property('NoValidAnim',case['notify'])
        for current,previous in [('Stance','Stance_LastFrame'),('Gait','Gait_LastFrame'),('MovementDirection','MovementDirectionLastFrame')]:
            values=members(original[current]); assert len(values)>1,current
            cdo.set_editor_property(previous,values[0]);cdo.set_editor_property(current,values[int(case['changed'])])
        mode=type(original['MovementMode'])
        cdo.set_editor_property('MovementMode',mode.ON_GROUND if case['ground'] else mode.IN_AIR)
        cdo.set_editor_property('TargetRotation',unreal.Rotator(yaw=case['yaw']))
        cdo.set_editor_property('TargetRotationOnTransitionStart',unreal.Rotator())
        cdo.set_editor_property('TargetRotationDelta',case['yaw'])
        cdo.set_editor_property('Trj_CurrentVelocity',unreal.Vector(500,0,0))
        cdo.set_editor_property('Trj_FutureVelocity',unreal.Vector(0,500,0))
        for name in ['NotifyTransition_Re-Transition','NotifyTransition_ToLoop']:cdo.set_editor_property(name,case['notify'])
        blend=original['BlendStackInputs'].copy()
        blend.set_editor_property(blend_fields['Loop'],case['loop'])
        blend.set_editor_property(blend_fields['Tags'],case['tags'])
        cdo.set_editor_property('BlendStackInputs',blend)
        for rule,graph in rules:
            expected=reference(graph,case['time'],case['complete'])
            actual=cdo.tps_evaluate_state_transition(rule,case['time'],case['complete'])
            if actual!=expected:differences.append(dict(case=index,rule=rule,expected=expected,actual=actual))
finally:
    for k,v in original.items():cdo.set_editor_property(k,v)
report=dict(success=not differences,cases=len(cases),rules=len(rules),comparisons=len(cases)*len(rules),differences=differences)
(folder/'TransitionValidation.json').write_text(json.dumps(report,indent=2))
print('RESIDUAL_TRANSITIONS',json.dumps({**report,'differences':differences[:15]}))
assert report['success'],differences[:15]
