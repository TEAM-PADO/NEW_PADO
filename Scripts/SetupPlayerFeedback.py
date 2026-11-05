"""Apply the approved player feedback defaults in the editor. Does not modify maps.

runpy.run_path(...)["configure"]() creates switch WAV/SoundWaves, configures all
Fire Action item definitions and binds the existing player clothing components.
Existing switch assets are preserved so sound designers can replace them.
"""
from pathlib import Path
import json
import math
import random
import struct
import wave
import unreal

ROOT = Path(unreal.Paths.project_dir())
FOLDER = '/Game/PADO/Audio/Flashlight'
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'


def _switch_source(name, turned_on):
    """Short original mechanical switch: two damped contacts, no external source."""
    path = ROOT / 'Content/PADO/Audio/Flashlight/Source' / (name + '.wav')
    if path.exists():
        return path
    path.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(41 if turned_on else 73)
    rate = 48000
    samples = []
    frequency = 2300 if turned_on else 1700
    for index in range(int(rate * 0.085)):
        t = index / rate
        value = 0.0
        for start, gain in ((0.002, 0.30), (0.024 if turned_on else 0.031, 0.20)):
            elapsed = t - start
            if elapsed >= 0:
                envelope = (1 - math.exp(-elapsed * 14000)) * math.exp(-elapsed * 380)
                value += gain * envelope * (0.65 * rng.uniform(-1, 1) + 0.35 * math.sin(2 * math.pi * frequency * elapsed))
        samples.append(struct.pack('<h', int(max(-1, min(1, value)) * 32767)))
    with wave.open(str(path), 'wb') as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(rate)
        output.writeframes(b''.join(samples))
    return path


def _templates(blueprint):
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    result = {}
    for handle in subsystem.k2_gather_subobject_data_for_blueprint(blueprint):
        data = library.get_data(handle)
        obj = library.get_object_for_blueprint(data, blueprint)
        if obj:
            result.setdefault(obj.get_name().replace('_GEN_VARIABLE', ''), obj)
    return result


def configure():
    library = unreal.EditorAssetLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    sound_class = unreal.load_asset('/Game/PADO/Audio/SoundClasses/SCL_Effects')
    assert sound_class, 'SCL_Effects not found'
    library.make_directory(FOLDER)
    attenuation_path = FOLDER + '/ATT_FlashlightToggle'
    attenuation = unreal.load_asset(attenuation_path)
    if not attenuation:
        attenuation = tools.create_asset('ATT_FlashlightToggle', FOLDER, unreal.SoundAttenuation, unreal.SoundAttenuationFactory())
        settings = attenuation.get_editor_property('attenuation')
        settings.set_editor_property('attenuate', True)
        settings.set_editor_property('spatialize', True)
        settings.set_editor_property('attenuation_shape_extents', unreal.Vector(80, 0, 0))
        settings.set_editor_property('falloff_distance', 650.0)
        attenuation.set_editor_property('attenuation', settings)
        library.save_loaded_asset(attenuation)
    sounds = []
    for name, state in (('SW_FlashlightOn', True), ('SW_FlashlightOff', False)):
        path = FOLDER + '/' + name
        sound = unreal.load_asset(path)
        if not sound:
            task = unreal.AssetImportTask()
            task.set_editor_property('filename', str(_switch_source(name, state)))
            task.set_editor_property('destination_path', FOLDER)
            task.set_editor_property('destination_name', name)
            task.set_editor_property('automated', True)
            task.set_editor_property('save', False)
            tools.import_asset_tasks([task])
            sound = unreal.load_asset(path)
            assert sound, 'Sound import failed: ' + path
            sound.set_editor_property('sound_class_object', sound_class)
            sound.set_editor_property('attenuation_settings', attenuation)
            library.save_loaded_asset(sound)
        sounds.append(sound)

    empty_sound = unreal.load_asset('/Game/PADO/Item/FX/AssaultRifle/empty-gun-shot-6209')
    assert empty_sound, 'Existing empty gun sound not found'
    empty_sound.set_editor_property('sound_class_object', sound_class)
    library.save_loaded_asset(empty_sound)
    weapons = []
    for path in library.list_assets('/Game/PADO/Item/Definition', recursive=True, include_folder=False):
        item = unreal.load_asset(path)
        if not isinstance(item, unreal.PDItemDefinition):
            continue
        action = item.get_editor_property('use_action')
        if isinstance(action, unreal.PDFireActionDefinition):
            action.set_editor_property('empty_fire_sound', empty_sound)
            assert library.save_loaded_asset(item), path
            weapons.append(path)

    blueprint = unreal.load_asset(PLAYER)
    assert blueprint, PLAYER
    cdo = unreal.get_default_object(blueprint.generated_class())
    cdo.set_editor_property('flashlight_on_sound', sounds[0])
    cdo.set_editor_property('flashlight_off_sound', sounds[1])
    clothing = _templates(blueprint).get('ClothingMaterials')
    assert clothing, 'Native ClothingMaterials component not found'
    clothing.set_editor_property('mesh_component_names', {
        'LowerBody': 'SkeletalMesh', 'UpperBody': 'SkeletalMesh1',
        'Gloves': 'SkeletalMesh2', 'Mask': 'SkeletalMesh3',
    })
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    assert 'UP_TO_DATE' in str(blueprint.get_editor_property('status')), 'Player BP compile failed'
    assert library.save_loaded_asset(blueprint), PLAYER
    # Compile the existing child as well; it inherits audio and the part bindings.
    child = unreal.load_asset('/Game/PADO/Player/BP_PADOPlayer_Frigate')
    if child:
        unreal.BlueprintEditorLibrary.compile_blueprint(child)
        assert 'UP_TO_DATE' in str(child.get_editor_property('status')), 'Frigate BP compile failed'
        assert library.save_loaded_asset(child), 'Frigate save failed'
    result = {'weapons': weapons, 'player': PLAYER, 'switch_sounds': [s.get_path_name() for s in sounds]}
    report = ROOT / 'Saved/PlayerFeedback/Setup.json'
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    unreal.log('PlayerFeedback setup: ' + json.dumps(result, ensure_ascii=False))
    return result
