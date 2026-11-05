"""Capture the authored map and inspect its anchors in an isolated editor."""
import json
import time
from pathlib import Path
import unreal as u

ROOT = Path(u.Paths.project_dir()).resolve()
assert ROOT.name == 'NEW_PADO'
OUT = ROOT / 'Saved' / 'DeepStation'
MAP = '/Game/PADO/Levels/Station/DeepStation/L_Station_Deep'
editor = u.get_editor_subsystem(u.UnrealEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
world = editor.get_editor_world()
assert world.get_path_name().split('.')[0] == MAP, world.get_path_name()
all_actors = list(actors.get_all_level_actors())
cameras = {a.get_actor_label(): a for a in all_actors if isinstance(a, u.CameraActor)}
checks = {
    'map': MAP,
    'actor_count': len(all_actors),
    'player_starts': sum(isinstance(a, u.PlayerStart) for a in all_actors),
    'service_npcs': [a.get_actor_label() for a in all_actors if isinstance(a, u.PDServiceNPC)],
    'preparation_controls': sum(isinstance(a, u.PDStationPreparationDoor) for a in all_actors),
    'missing_static_meshes': [a.get_actor_label() for a in all_actors
                              if isinstance(a, u.StaticMeshActor) and not a.static_mesh_component.static_mesh],
    'capture_files': [],
}
assert checks['player_starts'] == 4
assert len(checks['service_npcs']) == 3
assert checks['preparation_controls'] == 1
assert not checks['missing_static_meshes']
capture_actor = actors.spawn_actor_from_class(u.SceneCapture2D, u.Vector(-950, 420, 215))
capture_actor.set_actor_label('Transient station review capture')
capture = capture_actor.get_component_by_class(u.SceneCaptureComponent2D)
capture.set_mobility(u.ComponentMobility.MOVABLE)
target = u.RenderingLibrary.create_render_target2d(world, 1600, 900, u.TextureRenderTargetFormat.RTF_RGBA8)
capture.set_editor_property('texture_target', target)
capture.set_editor_property('capture_source', u.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
capture.set_editor_property('capture_every_frame', True)
capture.set_editor_property('always_persist_rendering_state', True)
capture.set_editor_property('fov_angle', 82)
settings=capture.get_editor_property('post_process_settings')
settings.set_editor_property('override_dynamic_global_illumination_method', True)
settings.set_editor_property('dynamic_global_illumination_method', u.DynamicGlobalIlluminationMethod.LUMEN)
settings.set_editor_property('override_reflection_method', True)
settings.set_editor_property('reflection_method', u.ReflectionMethod.LUMEN)
capture.set_editor_property('post_process_settings',settings)
views = [
    ('01-station-overview.png', (-950, 420, 220), (-2, -25, 0)),
    ('02-city-framed-view.png', (-180, -350, 225), (2, -90, 0)),
    ('03-transit-machine.png', (260, -70, 205), (-2, 7, 0)),
    ('04-shooting-annex.png', (-560, 835, 185), (-2, 90, 0)),
    ('05-downward-occlusion.png', (-180, -510, 220), (-30, -90, 0)),
]
u.SystemLibrary.execute_console_command(world, 'r.Streaming.PoolSize 3000')
u.SystemLibrary.execute_console_command(world, 'r.ScreenPercentage 100')
u.SystemLibrary.execute_console_command(world, 'r.DynamicRes.OperationMode 0')
started = time.monotonic()
state = {'index': 0, 'phase': 0, 'last': started, 'handle': None}


def tick(delta):
    now = time.monotonic()
    if now - started < 15:
        return
    try:
        index = state['index']
        filename, position, rotation = views[index]
        if state['phase'] == 0:
            capture_actor.set_actor_location_and_rotation(u.Vector(*position),
                u.Rotator(pitch=rotation[0], yaw=rotation[1], roll=rotation[2]), False, False)
            state['last'] = now
            state['phase'] = 1
            return
        if now - state['last'] < 2:
            return
        if state['phase'] == 1:
            capture.capture_scene()
            state['phase'] = 2
            state['last'] = now
            return
        u.RenderingLibrary.export_render_target(world, target, str(OUT), filename)
        checks['capture_files'].append(str(OUT / filename))
        print('DEEP_STATION_CAPTURED', filename)
        state['index'] += 1
        state['phase'] = 0
        if state['index'] == len(views):
            u.unregister_slate_post_tick_callback(state['handle'])
            actors.destroy_actor(capture_actor)
            (OUT / 'review_report.json').write_text(json.dumps(checks, ensure_ascii=False, indent=2), encoding='utf-8')
            print('DEEP_STATION_REVIEW_READY')
            if '-PDReviewExit' in u.SystemLibrary.get_command_line():
                u.SystemLibrary.quit_editor()
    except Exception as error:
        u.unregister_slate_post_tick_callback(state['handle'])
        (OUT / 'review_error.txt').write_text(str(error), encoding='utf-8')
        u.log_error(str(error))
        u.SystemLibrary.quit_editor()


state['handle'] = u.register_slate_post_tick_callback(tick)
