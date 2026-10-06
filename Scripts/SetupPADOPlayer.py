"""Run via NEW_PADO's Narsha connection after code build and asset migration."""
import json
from pathlib import Path
import unreal

TARGET = Path(__file__).resolve().parents[1]
REPORT = {"success": False, "compiled": {}, "saved": [], "created": []}

def require(ok, message):
    if not ok:
        raise RuntimeError(message)

def load(path):
    result = unreal.EditorAssetLibrary.load_asset(path)
    require(result is not None, "Missing asset: " + path)
    return result

def compile_bp(bp):
    ok = unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    REPORT["compiled"][bp.get_path_name()] = str(bp.get_editor_property("status"))
    require(ok is True and bp.generated_class() is not None, "Blueprint compile failed: " + bp.get_path_name())

def save(asset):
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), "Save failed: " + asset.get_path_name())
    REPORT["saved"].append(asset.get_path_name())

def main():
    require(Path(unreal.Paths.project_dir()).resolve() == TARGET, "Wrong target project")
    require(unreal.TPSCharacterBase.static_class().get_path_name() == "/Script/PADO.TPSCharacterBase", "Native character belongs to the wrong module")
    base_anim = load("/Game/PADO/Player/ABP_PADOPlayer")
    require(base_anim.get_blueprint_parent_class() == unreal.TPSAnimInstance.static_class(), "AnimBP class redirect failed")
    compile_bp(base_anim)
    save(base_anim)
    base_player = load("/Game/PADO/Player/BP_PADOPlayer")
    require(base_player.get_blueprint_parent_class() == unreal.TPSCharacterBase.static_class(), "Player class redirect failed")
    compile_bp(base_player)
    save(base_player)
    sample_mode = load("/Game/PADO/Player/BP_PADOGameMode")
    compile_bp(sample_mode)
    save(sample_mode)
    profile = load("/Game/PADO/GASP/TPS/Data/DA_TPSDefault")
    require(isinstance(profile, unreal.TPSAnimationProfile), "Profile class redirect failed")
    save(profile)
    save(load("/Game/PADO/GASP/TPS/Tests/DA_TPSExampleOnly"))

    player = base_player
    save(player)
    game_mode = sample_mode
    require(game_mode.get_blueprint_parent_class() == unreal.GameModeBase.static_class(), "Unexpected game mode parent")
    unreal.get_default_object(game_mode.generated_class()).set_editor_property("default_pawn_class", player.generated_class())
    compile_bp(game_mode)
    require(unreal.get_default_object(game_mode.generated_class()).get_editor_property("default_pawn_class") == player.generated_class(), "Default pawn was lost on compile")
    save(game_mode)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    require(levels.load_level("/Game/PADO/Levels/L_NewMap"), "Could not load PADO's existing map")
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    world.get_world_settings().set_editor_property("default_game_mode", game_mode.generated_class())
    actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = actor_subsystem.get_all_level_actors()
    starts = [a for a in actors if isinstance(a, unreal.PlayerStart)]
    if len(starts) == 1:
        # The inspected PADO floor covers +/-4000 cm; keep both spawn points on it.
        position = starts[0].get_actor_location() + unreal.Vector(400, 0, 0)
        second = actor_subsystem.spawn_actor_from_class(unreal.PlayerStart, position,
            unreal.Rotator(pitch=0, yaw=180, roll=0))
        require(second is not None, "Could not create the second multiplayer start")
        second.set_actor_label("PADO_PlayerStart2")
        second.set_editor_property("tags", [unreal.Name("PADO.TPS.SecondStart")])
        REPORT["created"].append(second.get_path_name())
        actors = actor_subsystem.get_all_level_actors()
    REPORT["level_actors"] = [{"name": a.get_name(), "label": a.get_actor_label(), "class": a.get_class().get_path_name(), "location": str(a.get_actor_location())} for a in actors]
    require(levels.save_current_level(), "Map save failed")
    REPORT["saved"].append("/Game/PADO/Levels/L_NewMap")
    REPORT.update({"success": True, "player": player.get_path_name(), "game_mode": game_mode.get_path_name(), "default_profile": profile.get_path_name(), "native_module": "PADO"})

try:
    main()
except Exception as error:
    REPORT["error"] = str(error)
    raise
finally:
    folder = TARGET / "Saved/TPSMigration"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "TargetSetup.json").write_text(json.dumps(REPORT, ensure_ascii=False, indent=2), encoding="utf-8")
    print("NEW_PADO_SETUP=" + json.dumps(REPORT, ensure_ascii=False))
