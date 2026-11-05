"""Use each existing weapon's own Enum entry rule, pose machine/cache and aim assets."""
import json
import re
from pathlib import Path

import unreal

PLAYER = '/Game/PADO/Player/ABP_PADOPlayer'
ROOT = '/Game/PADO/Player/Anims/UEFN/'
BRANCHES = {
    'AssaultRifle': ('RiflePose', 'Rifle', 'Rifle'),
    'Shotgun': ('Shotgun', 'Shotgun', 'Shotgun'),
    'SniperRifle': ('SniperPose', 'Sniper', 'SniperRifle'),
}


def checked(raw):
    data = json.loads(raw)
    assert data.get('success'), data
    return data


def graph_data(name):
    return checked(unreal.CURemoteLibrary.get_blueprint_graph_data(PLAYER, name))


def clear_obsolete_asset_pins(bp):
    """Remove orphaned inputs left when the former dynamic asset pins are hidden."""
    authored = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(bp, [], True))
    objects = authored['owned_objects']
    machines = [o['path'] for o in objects if o['class'].endswith('.AnimGraphNode_StateMachine')
                and any(p['name'] == 'EditorStateMachineGraph'
                        and any(p['value'].endswith('.' + branch[0] + "'") for branch in BRANCHES.values())
                        for p in o['properties'])]
    removed = 0
    for obj in objects:
        if not any(obj['path'].startswith(machine + '.') for machine in machines):
            continue
        if obj['class'].endswith('.AnimGraphNode_RotationOffsetBlendSpace'):
            prop, asset_prop = 'BlendSpace', 'blend_space'
        elif obj['class'].endswith('.AnimGraphNode_SequencePlayer'):
            prop, asset_prop = 'Sequence', 'sequence'
        else:
            continue
        node = unreal.find_object(None, obj['path'])
        option = next(p for p in node.get_editor_property('show_pin_for_properties')
                      if str(p.get_editor_property('property_name')) == prop)
        if option.get_editor_property('show_pin'):
            continue
        asset = node.get_editor_property('node').get_editor_property(asset_prop)
        for pin in unreal.BlueprintEditorLibrary.list_all_pins(node):
            if str(pin.get_pin_name()) == prop:
                assert not pin.list_connected_pins(), 'A hidden asset pin still has a connection.'
                node.modify()
                # The schema notifies UK2Node, which removes an unconnected orphaned pin.
                assert pin.break_pin_links()
                removed += 1
        assert all(str(p.get_pin_name()) != prop for p in unreal.BlueprintEditorLibrary.list_all_pins(node))
        assert node.get_editor_property('node').get_editor_property(asset_prop) == asset
    return removed


def verify():
    bp = unreal.load_asset(PLAYER)
    authored = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(bp, [], True))
    objects = {o['path']: {**o, 'props': {p['name']: p['value'] for p in o['properties']}}
               for o in authored['owned_objects'] if 'ExecuteUbergraph' not in o['path']}
    main, upper = graph_data('AnimGraph'), graph_data('UpperBodyPose')
    main_nodes = {n['node_guid']: n for n in main['nodes']}
    upper_nodes = {n['node_guid']: n for n in upper['nodes']}
    text = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, 'AnimGraph'))['t3d_text']
    assert 'bOrphanedPin=True' not in text, 'An obsolete graph input pin remains.'
    assert 'MemberName="IsLongGunHeldPose"' not in text
    assert not re.search(r'Name="PDWeapon_Aim(?:AO|Base)"', text), 'A shared dynamic AO selector remains.'
    result = {}
    for weapon, (machine_name, state_name, directory) in BRANCHES.items():
        state = next(n for n in upper['nodes'] if n['node_class'] == 'AnimStateNode' and n['node_title'] == state_name)
        entry_guids = [c['source_node'] for c in upper['connections'] if c['target_node'] == state['node_guid']]
        assert len(entry_guids) == 1
        entry = upper_nodes[entry_guids[0]]
        assert entry['node_class'] == 'AnimStateTransitionNode'
        # Rule names are unique so every rule can be inspected without ambiguous graph-name matching.
        rule = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, 'TransitionTo' + weapon))['t3d_text']
        assert 'MemberName="HeldPose"' in rule
        assert 'K2Node_EnumEquality' in rule
        assert re.search(r'PinName="B"[^\n]*DefaultValue="' + weapon + '"', rule), weapon
        assert 'LinkedTo=(PDWeapon_MatchHeldPose ' in rule, 'Entry result is not connected to its enum comparison.'
        assert 'IsLongGunHeldPose' not in rule
        machine = next(o for o in objects.values() if o['class'].endswith('.AnimGraphNode_StateMachine')
                       and o['props'].get('EditorStateMachineGraph', '').endswith('.' + machine_name + "'"))
        machine_object = unreal.find_object(None, machine['path'])
        machine_info = next(n for n in main['nodes'] if n['node_name'] == machine_object.get_name())
        cache_guids = [c['target_node'] for c in main['connections'] if c['source_node'] == machine_info['node_guid']]
        assert len(cache_guids) == 1
        cache_info = main_nodes[cache_guids[0]]
        assert cache_info['node_class'] == 'AnimGraphNode_SaveCachedPose'
        cache_path = bp.get_path_name() + ':AnimGraph.' + cache_info['node_name']
        state_prefix = bp.get_path_name() + ':AnimGraph.AnimGraphNode_StateMachine_5.UpperBodyPose.' + state['node_name'] + '.'
        readers = [o for o in objects.values() if o['path'].startswith(state_prefix)
                   and o['class'].endswith('.AnimGraphNode_UseCachedPose')]
        assert len(readers) == 1
        # Unreal Python does not expose this TWeakObjectPtr; the authored reflection export retains its exact path.
        assert readers[0]['props'].get('SaveCachedPoseNode', '').endswith("'" + cache_path + "'"), (weapon, cache_path)
        aims = [o for o in objects.values() if o['path'].startswith(machine['path'] + '.')
                and o['class'].endswith('.AnimGraphNode_RotationOffsetBlendSpace')]
        assert len(aims) == 1
        aim = unreal.find_object(None, aims[0]['path'])
        ao = aim.get_editor_property('node').get_editor_property('blend_space')
        expected_ao = ROOT + directory + '/UEFN_AO_' + ('Rifle' if weapon == 'AssaultRifle' else weapon) + '_Player'
        assert ao.get_path_name().split('.')[0] == expected_ao, (weapon, ao)
        expected_base = ROOT + directory + '/UEFN_MF_' + ('Rifle' if weapon == 'AssaultRifle' else weapon) + '_Idle_ADS'
        sequences = [unreal.find_object(None, o['path']).get_editor_property('node').get_editor_property('sequence')
                     for o in objects.values() if o['path'].startswith(machine['path'] + '.')
                     and o['class'].endswith('.AnimGraphNode_SequencePlayer')]
        assert any(s and s.get_path_name().split('.')[0] == expected_base for s in sequences), weapon
        result[weapon] = {'enum_rule': 'HeldPose == ' + weapon, 'machine': machine_name,
                          'cache': cache_info['node_name'], 'ao': ao.get_path_name(), 'base': expected_base}
    assert len({r['cache'] for r in result.values()}) == 3
    # Pistol keeps its existing state/conduit and private pose cache.
    pistol_state = next(n for n in upper['nodes'] if n['node_class'] == 'AnimStateNode' and n['node_title'] == 'Pistol')
    prefix = bp.get_path_name() + ':AnimGraph.AnimGraphNode_StateMachine_5.UpperBodyPose.' + pistol_state['node_name'] + '.'
    pistol_reader = next(o for o in objects.values() if o['path'].startswith(prefix) and o['class'].endswith('.AnimGraphNode_UseCachedPose'))
    assert pistol_reader['props']['NameOfCache'] == 'PistolPose'
    return {'weapons': result, 'pistol_state_preserved': True, 'no_common_long_gun_call': True,
            'no_shared_aim_selectors': True, 'distinct_weapon_caches': True}


def apply(report_directory):
    folder = Path(report_directory)
    folder.mkdir(parents=True, exist_ok=True)
    bp = unreal.load_asset(PLAYER)
    source = lambda directory, name: unreal.load_asset(ROOT + directory + '/' + name)
    result = unreal.PDWeaponPoseAuthoringLibrary.configure_weapon_aim_variants(bp,
        source('Shotgun', 'UEFN_AO_Shotgun_Player'), source('Shotgun', 'UEFN_MF_Shotgun_Idle_ADS'),
        source('SniperRifle', 'UEFN_AO_SniperRifle_Player'), source('SniperRifle', 'UEFN_MF_SniperRifle_Idle_ADS'))
    assert result is not None, 'Native branch repair failed.'
    removed_pins = clear_obsolete_asset_pins(bp)
    compiled = checked(unreal.CURemoteLibrary.compile_blueprint(PLAYER))
    assert compiled.get('error_count', 0) == 0, compiled
    verification = verify()
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
    text = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, 'AnimGraph'))['t3d_text']
    (folder / 'AnimGraph.after.t3d').write_text(text, encoding='utf-8')
    report = {'success': True, 'compile': compiled, 'verification': verification,
              'removed_obsolete_asset_pins': removed_pins, 'saved': PLAYER}
    (folder / 'result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False))
    return report
