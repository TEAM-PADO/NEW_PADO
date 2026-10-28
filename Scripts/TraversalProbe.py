"""Meaningful PIE checks. Called through Narsha MCP; never changes production assets."""
import json,time,math
from pathlib import Path
import unreal

BASE=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'ParkourPort'
BASE.mkdir(parents=True,exist_ok=True)

def start(label='Standalone',include_rejection=False,only_cases=None,sample_interval=0.04,owner_mode=None):
    assert getattr(unreal,'_pd_suite_handle',None) is None,'Probe already running'
    # Uncooked editor databases build asynchronously on first use. Prepare them without running a pose query.
    definition=unreal.load_asset('/Game/PADO/GASP/Traversal/DA_PDTraversal_Default')
    chooser=definition.get_editor_property('MontageChooser')
    assert unreal.PDTraversalEditorLibrary.prepare_traversal_chooser(chooser)>0,'Traversal search indexes failed to build'
    initial=json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    worlds=initial['worlds']
    client_world=next(w for w in worlds if w['net_mode']==owner_mode) if owner_mode else next((w for w in worlds if w['net_mode']=='Client'),worlds[0])
    owner_info=next(p for p in client_world['pawns'] if p['locally_controlled'])
    owner=unreal.find_object(None,owner_info['path'])
    controller=owner.get_controller()
    controller.reset_ignore_input_flags()
    controller.set_control_rotation(unreal.Rotator())
    input_subsystem=unreal.get_default_object(unreal.load_class(None,'/Script/Engine.SubsystemBlueprintLibrary')).call_method(
        'GetLocalPlayerSubsystem',args=(controller,unreal.EnhancedInputLocalPlayerSubsystem.static_class()))
    move_action=controller.get_editor_property('MoveAction')
    identity=int(owner.get_editor_property('player_state').get_editor_property('player_id'))
    def player_identity(info):
        pawn=unreal.find_object(None,info['path'])
        ps=pawn.get_editor_property('player_state') if pawn else None
        return int(ps.get_editor_property('player_id')) if ps else -1
    authority_world=next(w for w in worlds if w['net_mode'] in ('Standalone','DedicatedServer','ListenServer'))
    authority_info=next(p for p in authority_world['pawns'] if player_identity(p)==identity)
    authority=unreal.find_object(None,authority_info['path'])
    observations=[]
    for w in worlds:
        for info in w['pawns']:
            if player_identity(info)==identity:
                observations.append((w['pie_instance'],w['net_mode'],info['local_role'],unreal.find_object(None,info['path'])))
    # Keep other real players out of the fixture's clearance sweeps.
    for index,info in enumerate(authority_world['pawns']):
        if player_identity(info)==identity: continue
        pawn=unreal.find_object(None,info['path'])
        half=pawn.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_half_height()
        pawn.set_actor_location_and_rotation(unreal.Vector(400+index*100,3600,half+2.15),unreal.Rotator(yaw=0),False,True)
    cases=[{'name':'Hurdle','lane':0,'depth':50,'expected':'Hurdle','duration':3.8},
           {'name':'Mantle','lane':1,'depth':220,'expected':'Mantle','duration':3.8},
           {'name':'Climb','lane':2,'depth':220,'expected':'Mantle','duration':5.8},
           {'name':'MantleInputBlendOut','lane':1,'depth':220,'expected':'Mantle','duration':3.8,'move_during':True},
           {'name':'ClimbInputBlendOut','lane':2,'depth':220,'expected':'Mantle','duration':5.8,'move_during':True},
           {'name':'CancelClimb','lane':2,'depth':220,'expected':'Mantle','duration':4.8},
           {'name':'Vault','lane':3,'depth':50,'expected':'Vault','duration':3.8},
           {'name':'MovableFallback','lane':4,'depth':50,'expected':None,'duration':2.8},
           {'name':'BlockedFallback','lane':5,'depth':50,'expected':None,'duration':2.8},
           {'name':'EmptyFallback','lane':6,'depth':0,'expected':None,'duration':2.8},
           {'name':'RepeatedJump','lane':0,'depth':50,'expected':'Hurdle','duration':3.8},
           {'name':'Knockback','lane':0,'depth':50,'expected':'Hurdle','duration':3.8},
           {'name':'AfterKnockback','lane':0,'depth':50,'expected':'Hurdle','duration':3.8},
           {'name':'AirCatch','lane':0,'depth':50,'expected':'Hurdle','duration':3.8}]
    if include_rejection:
        cases.append({'name':'ServerRejectReleased','lane':0,'depth':50,'expected':None,'duration':3.8})
        cases.append({'name':'AfterRejection','lane':0,'depth':50,'expected':'Hurdle','duration':3.8})
    cases.append({'name':'Death','lane':0,'depth':50,'expected':'Hurdle','duration':3.8})
    if only_cases: cases=[c for c in cases if c['name'] in only_cases]
    result={'label':label,'initial_worlds':[{'mode':w['net_mode'],'id':w['pie_instance']} for w in worlds],'cases':[],'errors':[]}
    state={'index':-1,'phase':'next','started':0,'sample_at':0,'pressed':False,'repeated':False,'cancelled':False,'removed':False,'restored':False}
    unreal._pd_traversal_probe_state=state

    def snapshot():
        values=[]
        for ident,mode,role,pawn in observations:
            value=json.loads(unreal.PDTraversalEditorLibrary.capture_traversal_state(pawn))
            value.update(world=ident,mode=mode,role=role)
            values.append(value)
        return values
    def press(pressed):
        assert unreal.PDTraversalEditorLibrary.inject_jump(owner,pressed),'Actual Jump injection failed'
        state['pressed']=pressed
    def write():
        (BASE/(label+'_Progress.json')).write_text(json.dumps(result,indent=2),encoding='utf-8')
    def finish_case():
        case=cases[state['index']]; report=result['cases'][-1]; samples=report['samples']
        auth=[v for s in samples for v in s['worlds'] if v['mode'] in ('Standalone','DedicatedServer','ListenServer')]
        own=[v for s in samples for v in s['worlds'] if v['world']==client_world['pie_instance']]
        if case['expected']:
            report['action_seen']=any(v['active'] and v['action']==case['expected'] for v in auth)
            report['prediction_seen']=any(v['active'] for v in own)
        else:
            report['ordinary_jump_seen']=any(v['vz']>200 for v in own)
            report['server_started_traversal']=any(v['active'] for v in auth)
        final=snapshot(); report['final']=final
        report['cleanup_ok']=all(not v['active'] and v.get('active_traversal_abilities',0)==0 and v.get('hands_blocked',0)==(1 if case['name']=='Death' else 0) and v['ignored_components']==0
            and v.get('traversal_abilities',0)==(0 if v['role']=='SimulatedProxy' else 1) for v in final)
        if case['expected']:
            report['observer_saw_traversal']=all(any(v['active'] for s in samples for v in s['worlds'] if v['world']==ident)
                for ident,mode,role,pawn in observations if role=='SimulatedProxy')
        server_final=next(v for v in final if v['mode'] in ('Standalone','DedicatedServer','ListenServer'))
        errors=[math.dist([v['x'],v['y'],v['z']],[server_final['x'],server_final['y'],server_final['z']]) for v in final]
        report['max_final_position_error_cm']=round(max(errors),3)
        if case['name'] in ('Hurdle','Vault'): report['crossed_obstacle']=server_final['x']>case['depth']/2
        if case['name'] in ('Mantle','Climb'): report['on_top']=server_final['z']>(250 if case['name']=='Climb' else 100)+80
        normal_grounded=case['name'] in ('Hurdle','Mantle','Climb','MantleInputBlendOut','ClimbInputBlendOut','RepeatedJump','AfterKnockback','AfterRejection','AirCatch')
        if normal_grounded:
            exits=[]
            for ident,mode,role,pawn in observations:
                if role=='SimulatedProxy': continue
                peer=[(s['t'],v) for s in samples for v in s['worlds'] if v['world']==ident]
                first=next((i for i,(_,v) in enumerate(peer) if v['active']),None)
                tail=peer[first:] if first is not None else []
                exits.append({'world':ident,'role':role,
                    'first_exit_mode':next((v['movement_mode'] for _,v in tail if not v['active']),None),
                    'falling_samples':sum(v['movement_mode']==3 for _,v in tail),
                    'landing_samples':sum(v.get('just_landed',False) for _,v in tail),
                    'max_grounded_floor_distance':max((v.get('floor_distance',0) for _,v in tail if not v['active'] and v['movement_mode']==1),default=0)})
            report['grounded_exits']=exits
            report['no_extra_fall_or_landing']=bool(exits) and all(e['first_exit_mode']==1 and e['falling_samples']==0 and e['landing_samples']==0 for e in exits)
        if case['name']=='CancelClimb':
            report['cancelled_in_air']=state['cancelled'] and any(not v['active'] and v['movement_mode']==3 for v in own)
        if case['name']=='Vault':
            report['airborne_exit_preserved']=any(not v['active'] and v['movement_mode']==3 for v in own)
        if case['name']=='RepeatedJump': report['sequence_count']=len({v['sequence'] for v in own if v['active']})
        if case['name']=='AirCatch': report['catch_montage_seen']=any(v['active'] and 'Catch' in v['montage'] for v in auth)
        if case['name']=='Death': report['dead_on_all_peers']=all(not v['alive'] for v in final)
        checks=[report['cleanup_ok']]
        if case['expected']: checks.extend([report['action_seen'],report['prediction_seen']])
        if case['expected']: checks.append(report['observer_saw_traversal'])
        else: checks.extend([report['ordinary_jump_seen'],not report['server_started_traversal']])
        for key in ('crossed_obstacle','on_top'): 
            if key in report: checks.append(report[key])
        for key in ('no_extra_fall_or_landing','cancelled_in_air','airborne_exit_preserved'):
            if key in report: checks.append(report[key])
        if case['name']=='RepeatedJump': checks.append(report['sequence_count']==1)
        if case['name']=='AirCatch': checks.append(report['catch_montage_seen'])
        if case['name']=='Death': checks.extend([report['dead_on_all_peers'],report.get('death_ready',False)])
        # Falling into a cliff is compared at slightly different network presentation times.
        if case['name']!='Vault': checks.append(report['max_final_position_error_cm']<15)
        report['passed']=all(checks)
        print(label,case['name'],'PASS' if report['passed'] else 'FAIL')
        write()

    def tick(delta):
        try:
            now=owner.get_game_time_since_creation()
            if state['phase']=='next':
                input_subsystem.inject_input_vector_for_action(move_action,unreal.Vector(),[],[])
                state['index']+=1
                if state['index']>=len(cases):
                    result['passed']=all(c['passed'] for c in result['cases']) and not result['errors']
                    (BASE/(label+'_Result.json')).write_text(json.dumps(result,indent=2),encoding='utf-8')
                    unreal.unregister_slate_post_tick_callback(unreal._pd_suite_handle);unreal._pd_suite_handle=None
                    print('PARKOUR_SUITE_FINISHED',label,result['passed']);return
                case=cases[state['index']]
                state['case']=case['name']
                for _,_,_,pawn in observations:
                    pawn.get_component_by_class(unreal.PDTraversalComponent).cancel_traversal()
                    pawn.get_component_by_class(unreal.PDTraversalComponent).release_jump()
                movement=authority.get_tps_movement();movement.stop_movement_immediately()
                movement.set_movement_mode(unreal.MovementMode.MOVE_WALKING)
                authority.set_crouch_intent(False)
                authority.set_sprint_intent(False);authority.set_aim_intent(False);authority.set_walk_intent(False)
                half=authority.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_half_height()
                x=-case['depth']/2-105 if case['depth'] else -130
                authority.set_actor_location_and_rotation(unreal.Vector(x,case['lane']*600,half+2.15),unreal.Rotator(yaw=0),False,True)
                # Autonomous clients own their facing; ordinary server teleports do not reset it.
                owner.set_actor_rotation(unreal.Rotator(yaw=0),True)
                state.update(phase='settle',started=now,sample_at=0,pressed=False,repeated=False,cancelled=False,removed=False,restored=False)
                result['cases'].append({'name':case['name'],'samples':[]})
                write();return
            case=cases[state['index']]
            elapsed=now-state['started']
            # Hold actual movement only until the authored blend-out starts; do not
            # run off the far edge and mistake that later fall for the traversal exit.
            moving=case.get('move_during',False) and owner.get_component_by_class(unreal.PDTraversalComponent).is_traversing()
            input_subsystem.inject_input_vector_for_action(move_action,unreal.Vector(0,1 if moving else 0,0),[],[])
            if state['phase']=='settle':
                if elapsed<0.9:return
                if case['name']=='AirCatch':
                    # The controlled fixture begins a falling ledge catch on each owning copy.
                    for pawn in (authority,owner) if authority!=owner else (authority,):
                        half=pawn.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_half_height()
                        pawn.set_actor_location(unreal.Vector(-130,0,half+45),False,True)
                        movement=pawn.get_tps_movement()
                        movement.set_movement_mode(unreal.MovementMode.MOVE_FALLING)
                result['cases'][-1]['before_press']=snapshot()
                # Do not preview the Chooser here: a query advances PoseSearch's reselection history.
                press(True);state.update(phase='running',started=now);return
            elapsed=now-state['started']
            if elapsed<0.12: press(True)
            elif state['pressed']: press(False)
            if case['name']=='RepeatedJump' and 0.3<elapsed<0.42: press(True);state['repeated']=True
            if case['name']=='Knockback' and elapsed>0.3 and not state['cancelled']:
                request=unreal.PDKnockbackRequest(direction=unreal.Vector(-1,0,0),horizontal_speed=300,vertical_speed=300)
                assert authority.get_component_by_class(unreal.PDKnockbackComponent).apply_knockback(request)
                state['cancelled']=True
            if case['name']=='CancelClimb' and elapsed>0.9 and not state['cancelled']:
                authority.get_component_by_class(unreal.PDTraversalComponent).cancel_traversal()
                state['cancelled']=True
            if case['name']=='Death' and elapsed>0.3 and not state['cancelled']:
                report=result['cases'][-1]
                expected_observers={i for i,m,r,p in observations if r=='SimulatedProxy'}
                seen_observers={v['world'] for sample in report['samples'] for v in sample['worlds'] if v['role']=='SimulatedProxy' and v['active']}
                # Kill only after observers have seen the traversal; this tests interruption,
                # while early death before replication is recorded separately.
                ready=expected_observers.issubset(seen_observers) and json.loads(unreal.PDTraversalEditorLibrary.capture_traversal_state(authority))['active']
                if ready or elapsed>2.0:
                    report['death_ready']=ready
                    report['death_time']=elapsed
                    assert authority.get_component_by_class(unreal.PDHealthComponent).kill(None,None)
                    state['cancelled']=True
            if case['name']=='ServerRejectReleased':
                if elapsed>0.025 and not state['removed']:
                    objects=unreal.GameplayStatics.get_all_actors_of_class(authority,unreal.StaticMeshActor)
                    obstacle=next(a for a in objects if a.get_actor_label()=='PD_Obstacle_Hurdle')
                    state['obstacle']=obstacle;obstacle.set_actor_enable_collision(False);state['removed']=True
                if elapsed>0.8 and state['removed'] and not state['restored']:
                    state['obstacle'].set_actor_enable_collision(True);state['restored']=True
            if elapsed-state['sample_at']>=sample_interval:
                result['cases'][-1]['samples'].append({'t':round(elapsed,3),'worlds':snapshot()});state['sample_at']=elapsed
            if elapsed>=case['duration']:
                if state['pressed']:press(False)
                finish_case();state['phase']='next'
        except Exception as e:
            result['errors'].append(str(e));write()
            unreal.unregister_slate_post_tick_callback(unreal._pd_suite_handle);unreal._pd_suite_handle=None
            print('PARKOUR_SUITE_ERROR',label,str(e))
    unreal._pd_suite_handle=unreal.register_slate_post_tick_callback(tick)
    print('PARKOUR_SUITE_STARTED',label,'observing',len(observations),'worlds')
