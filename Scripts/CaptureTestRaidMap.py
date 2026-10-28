"""Create an overhead map and matching calibration. Never saves the source level.

Run via `-ExecCmds="py <script>"` in an isolated editor (not a commandlet).
Pass -PDMapCaptureExit to close that isolated editor after capture. Re-running updates only
the named UI map texture/data assets; final level art is supplied separately.
Add -PDMapCaptureRuinedCity to capture the playable ruined-city raid instead of the test map.
"""
import json
import runpy
import time
from pathlib import Path
import unreal

IS_RUINED_CITY = '-PDMapCaptureRuinedCity' in unreal.SystemLibrary.get_command_line()
MAP_NAME = 'RuinedCity' if IS_RUINED_CITY else 'TestBlockOut'
LEVEL = '/Game/PADO/Levels/L_Raid_RuinedCity' if IS_RUINED_CITY else '/Game/PADO/Core/Levels/L_TestMap_BlockOut'
FOLDER = '/Game/PADO/UI/Map'
SIZE = 2048
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not IS_RUINED_CITY and not unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
    # Existing project versions keep this test map in Levels rather than Core/Levels.
    LEVEL = '/Game/PADO/Levels/L_TestMap_BlockOut'
if not levels.load_level(LEVEL):
    raise RuntimeError('Could not load raid level: ' + LEVEL)
boxes = []
geometry = []
for actor in actors.get_all_level_actors():
    # Include city instancing/Blueprint geometry and landscape, as well as ordinary mesh actors.
    is_geometry = isinstance(actor, unreal.StaticMeshActor)
    if IS_RUINED_CITY:
        is_geometry = bool(actor.get_components_by_class(unreal.StaticMeshComponent)) or isinstance(actor, unreal.LandscapeProxy)
        # Gameplay props and editor extraction-area meshes must not become baked map markers.
        identity = (actor.get_actor_label() + ' ' + actor.get_class().get_name()).lower()
        if any(token in identity for token in ('lootbox', 'supplybox', 'extractionarea')):
            continue
    if not is_geometry:
        continue
    origin, extent = actor.get_actor_bounds(False)
    if 0 < max(extent.x, extent.y) < 500000 and 'sky' not in actor.get_actor_label().lower():
        # The flat landscape extends far beyond the city. Keep it in the picture, but fit the
        # map to actual streets/buildings instead of the unused surrounding terrain.
        if not IS_RUINED_CITY or not isinstance(actor, unreal.LandscapeProxy):
            boxes.append((origin, extent))
        geometry.append(actor)
if not boxes:
    raise RuntimeError('No static geometry bounds for calibration')
low_x = min(o.x - e.x for o, e in boxes)
high_x = max(o.x + e.x for o, e in boxes)
low_y = min(o.y - e.y for o, e in boxes)
high_y = max(o.y + e.y for o, e in boxes)
cx, cy = (low_x + high_x) / 2, (low_y + high_y) / 2
span = max(high_x - low_x, high_y - low_y) * 1.05
unreal.log('MAP_BOUNDS: ' + str((cx, cy, span, len(boxes))))
top = max(o.z + e.z for o, e in boxes) + 10000
world = editor.get_editor_world()
capture_actor = actors.spawn_actor_from_class(
    unreal.SceneCapture2D, unreal.Vector(cx, cy, top), unreal.Rotator(pitch=-90, yaw=0, roll=0))
try:
    capture = capture_actor.get_component_by_class(unreal.SceneCaptureComponent2D)
    target = unreal.RenderingLibrary.create_render_target2d(world, SIZE, SIZE, unreal.TextureRenderTargetFormat.RTF_RGBA8)
    capture.set_editor_property('projection_type', unreal.CameraProjectionMode.ORTHOGRAPHIC)
    capture.set_editor_property('ortho_width', span)
    capture.set_editor_property('texture_target', target)
    capture.set_editor_property('capture_source', unreal.SceneCaptureSource.SCS_BASE_COLOR)
    capture.set_editor_property('capture_every_frame', False)
    capture.set_editor_property('primitive_render_mode', unreal.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST)
    for mesh_actor in geometry:
        capture.show_only_actor_components(mesh_actor)
    capture.set_editor_property('auto_calculate_ortho_planes', False)
    # Neutral unlit overhead capture is readable without depending on test-map lighting.
    capture.set_editor_property('show_flag_settings', [unreal.EngineShowFlagsSetting('Lighting', False),
                                                      unreal.EngineShowFlagsSetting('Fog', False)])
    started = time.monotonic()
    phase = 0
    handle = None

    def finish_capture(delta):
        global phase, handle
        if time.monotonic() - started < (15 if IS_RUINED_CITY else 5):
            return
        if phase == 0:
            capture.capture_scene()
            phase = 1
            return
        unreal.unregister_slate_post_tick_callback(handle)
        try:
            out = Path(unreal.Paths.project_saved_dir()) / 'Automation' / 'Map'
            if IS_RUINED_CITY:
                out = out / MAP_NAME
            out.mkdir(parents=True, exist_ok=True)
            unreal.RenderingLibrary.export_render_target(world, target, str(out), MAP_NAME + '.png')
            task = unreal.AssetImportTask()
            task.set_editor_property('filename', str(out / (MAP_NAME + '.png')))
            task.set_editor_property('destination_path', FOLDER)
            task.set_editor_property('destination_name', 'T_Map_' + MAP_NAME)
            task.set_editor_property('automated', True)
            task.set_editor_property('replace_existing', True)
            task.set_editor_property('save', True)
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            image = unreal.load_asset(FOLDER + '/T_Map_' + MAP_NAME)
            if not image:
                raise RuntimeError('Capture texture import failed')
            image.set_editor_property('never_stream', True)
            image.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            # Base-color captures have zero alpha. The map is opaque; discard that channel.
            image.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
            image.set_editor_property('compression_no_alpha', True)
            if IS_RUINED_CITY:
                # Base-color render targets export linear values; avoid decoding those as sRGB again.
                image.set_editor_property('srgb', False)
                image.set_editor_property('adjust_brightness_curve', 0.45)
            unreal.EditorAssetLibrary.save_loaded_asset(image, only_if_is_dirty=False)
            data = unreal.load_asset(FOLDER + '/DA_Map_' + MAP_NAME) if unreal.EditorAssetLibrary.does_asset_exist(FOLDER + '/DA_Map_' + MAP_NAME) else None
            if not data:
                factory = unreal.DataAssetFactory()
                factory.set_editor_property('data_asset_class', unreal.PDMapData)
                data = unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_Map_' + MAP_NAME, FOLDER, unreal.PDMapData, factory)
            points = []
            for x, y, u, v in [(cx + span/2, cy - span/2, 0, 0),
                                (cx + span/2, cy + span/2, SIZE, 0),
                                (cx - span/2, cy - span/2, 0, SIZE)]:
                point = unreal.PDMapReferencePoint()
                point.set_editor_property('world', unreal.Vector2D(x, y))
                point.set_editor_property('pixel', unreal.Vector2D(u, v))
                points.append(point)
            data.set_editor_property('level', world)
            data.set_editor_property('image', image)
            data.set_editor_property('image_size', unreal.IntPoint(SIZE, SIZE))
            data.set_editor_property('reference_points', points)
            unreal.EditorAssetLibrary.save_loaded_asset(data, only_if_is_dirty=False)
            (out / 'Calibration.json').write_text(json.dumps(dict(level=LEVEL, center=[cx, cy], span=span, size=SIZE)), encoding='utf-8')
            if IS_RUINED_CITY:
                # Import the tab labels in the same isolated asset preparation run.
                runpy.run_path(str(Path(unreal.Paths.project_dir()) / 'Scripts/UpdateMapStrings.py'), run_name='__main__')
            unreal.log('MAP_CAPTURE_OK: ' + str(out))
        finally:
            actors.destroy_actor(capture_actor)
            if '-PDMapCaptureExit' in unreal.SystemLibrary.get_command_line():
                unreal.SystemLibrary.quit_editor()

    handle = unreal.register_slate_post_tick_callback(finish_capture)
except Exception:
    actors.destroy_actor(capture_actor)
    raise
