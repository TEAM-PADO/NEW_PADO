"""Invoke through Narsha in an active PIE session. Observations are saved under Saved/TPSPort."""
import json
from pathlib import Path
import unreal
import time


def capture(label):
    snapshot = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    folder = Path(unreal.Paths.project_saved_dir()).resolve() / "TPSPort"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / (label + ".json")).write_text(json.dumps(snapshot, indent=2), encoding="utf-8")
    print(json.dumps({"label": label, "worlds": [
        {"id": w["pie_instance"], "mode": w["net_mode"], "pawns": [
            {"name": p["name"], "role": p["local_role"], "local": p["locally_controlled"],
             "speed": round(p["speed"], 1), "aim": p["aiming"], "sprint": p["sprinting"],
             "action": p["animation_action"], "anim": p["anim_class"],
             "playing": p["action_montage_playing"]} for p in w["pawns"]]} for w in snapshot["worlds"]]}))
    return snapshot


def drive(seconds=6.0, aim=True, sprint=True):
    state = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    client = next(w for w in state["worlds"] if w["net_mode"] == "Client")
    ok = unreal.TPSPortTestLibrary.drive_client(client["pie_instance"], seconds,
        unreal.Vector2D(0, 1), aim, sprint, unreal.Rotator(pitch=-15, yaw=90, roll=0))
    if not ok:
        raise RuntimeError("Client input drive failed")
    print("Driving actual client PIE instance", client["pie_instance"])


def use_example_profile():
    state = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    profile = unreal.load_asset("/Game/PADO/GASP/TPS/Tests/DA_TPSExampleOnly")
    if profile is None:
        raise RuntimeError("Run SetupTPSExamples.py first")
    for world in state["worlds"]:
        if world["net_mode"] in ("ListenServer", "DedicatedServer"):
            for info in world["pawns"]:
                pawn = unreal.find_object(None, info["path"])
                if pawn is None or not pawn.set_animation_profile(profile):
                    raise RuntimeError("Could not set server profile")
    print("Example profile assigned on authority only")


def start_probe(label="Dedicated"):
    """Nonblocking PIE scenario: only live player instances are changed, never assets."""
    if getattr(unreal, "_tps_probe_handle", None) is not None:
        raise RuntimeError("A TPS probe is already running")
    state = capture(label + "_Initial")
    clients = [w for w in state["worlds"] if w["net_mode"] == "Client"]
    if len(clients) != 2:
        raise RuntimeError("Expected two actual client worlds")
    client_id = clients[0]["pie_instance"]
    use_example_profile()
    tokens = {}

    def move(seconds, aim, sprint, yaw):
        if not unreal.TPSPortTestLibrary.drive_client(client_id, seconds,
                unreal.Vector2D(0, 1), aim, sprint, unreal.Rotator(pitch=-15, yaw=yaw, roll=0)):
            raise RuntimeError("Could not drive client")

    def action(name, key):
        token = unreal.TPSPortTestLibrary.play_server_action(name, 0)
        if token == 0:
            raise RuntimeError("Server rejected example action: " + name)
        tokens[key] = token

    def cancel():
        if not unreal.TPSPortTestLibrary.cancel_server_action(tokens["upper"], 0):
            raise RuntimeError("Current action cancellation failed")

    def stale_cancel():
        if unreal.TPSPortTestLibrary.cancel_server_action(tokens["upper"], 0):
            raise RuntimeError("Stale action cancellation incorrectly succeeded")

    stages = [
        (0.1, lambda: move(2.5, True, True, 90)),
        (1.4, lambda: capture(label + "_AimAndSprint")),
        (3.5, lambda: capture(label + "_Released")),
        (3.6, lambda: move(1.3, False, True, -90)),
        (4.5, lambda: capture(label + "_Sprint")),
        (5.8, lambda: capture(label + "_SprintReleased")),
        (6.0, lambda: action("ExampleUpperBody", "upper")),
        (6.4, lambda: capture(label + "_UpperBody")),
        (6.7, cancel),
        (7.2, lambda: capture(label + "_Cancelled")),
        (7.4, lambda: action("ExampleFullBody", "full")),
        (7.5, stale_cancel),
        (7.9, lambda: capture(label + "_FullBody")),
        (40.0, lambda: capture(label + "_Final")),
    ]
    started = time.monotonic()

    def tick(_delta):
        try:
            while stages and time.monotonic() - started >= stages[0][0]:
                _, operation = stages.pop(0)
                operation()
            if stages:
                return
            print("TPS_NETWORK_PROBE_COMPLETED=" + label)
        except Exception as error:
            print("TPS_NETWORK_PROBE_FAILED=" + label + ": " + str(error))
        unreal.unregister_slate_post_tick_callback(unreal._tps_probe_handle)
        unreal._tps_probe_handle = None

    unreal._tps_probe_handle = unreal.register_slate_post_tick_callback(tick)
    print("TPS_NETWORK_PROBE_STARTED=" + label)


def start_posture_probe(label="Posture"):
    if getattr(unreal, "_tps_probe_handle", None) is not None:
        raise RuntimeError("A TPS probe is already running")
    state = capture(label + "_Initial")
    client = next(w for w in state["worlds"] if w["net_mode"] == "Client")
    client_info = next(p for p in client["pawns"] if p["locally_controlled"])
    pawn = unreal.find_object(None, client_info["path"])
    server = next(w for w in state["worlds"] if w["net_mode"] == "DedicatedServer")
    if pawn.play_animation_action("ExampleUpperBody") != 0:
        raise RuntimeError("Client bypassed server action authority")

    def pulse():
        # Editor Python sets GAllowActorScriptExecutionInEditor, which makes RPCs local.
        # Dispatch on the world's native timer instead to exercise real networking.
        if not unreal.TPSPortTestLibrary.queue_server_pulse("ExamplePulse", 0):
            raise RuntimeError("Could not queue the server pulse")

    stages = [
        (0.1, lambda: pawn.set_crouch_intent(True)),
        (0.8, lambda: capture(label + "_Crouched")),
        (1.0, lambda: pawn.set_crouch_intent(False)),
        (1.7, lambda: capture(label + "_Standing")),
        (2.0, pawn.jump),
        (2.3, lambda: capture(label + "_Jumping")),
        (2.4, pawn.stop_jumping),
        (5.0, lambda: capture(label + "_Landed")),
        (5.1, pulse),
        (7.0, lambda: capture(label + "_Pulse")),
        (20.0, lambda: capture(label + "_Final")),
    ]
    started = time.monotonic()

    def tick(_delta):
        try:
            while stages and time.monotonic() - started >= stages[0][0]:
                _, operation = stages.pop(0)
                operation()
            if stages:
                return
            print("TPS_NETWORK_PROBE_COMPLETED=" + label)
        except Exception as error:
            print("TPS_NETWORK_PROBE_FAILED=" + label + ": " + str(error))
        unreal.unregister_slate_post_tick_callback(unreal._tps_probe_handle)
        unreal._tps_probe_handle = None

    unreal._tps_probe_handle = unreal.register_slate_post_tick_callback(tick)
    print("TPS_NETWORK_PROBE_STARTED=" + label)
