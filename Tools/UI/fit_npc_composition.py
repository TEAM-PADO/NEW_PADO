"""Apply NPC screen proportions in the WBP Designer, without touching the map.

The fixed 1600x900 composition surface keeps the same scale when switching from
a compact dialogue to a service screen. Run inside the editor Python console.
"""
from pathlib import Path
exec(compile((Path(__file__).parent/'author_npc_views.py').read_text(encoding='utf-8-sig'),'author_npc_views.py','exec'))

def fit_npc_composition():
    bp = asset('WBP_NPCShell')
    if not get(bp,'CompositionReference'):
        box(bp,root('Overlay'),'CompositionReference',1600,900)
        add(bp,'CompositionReference','CanvasPanel','CompositionCanvas')
        for child,parent in [('ScreenSize','CompositionCanvas'),('CompositionReference','ScreenScale')]:
            result=json.loads(u.CURemoteLibrary.reparent_widget(bp.get_path_name(),child,parent,-1,False))
            if not result.get('success'):
                raise RuntimeError(result)
    screen = get(bp,'ScreenSize')
    slot = screen.get_editor_property('Slot')
    slot.set_anchors(u.Anchors(minimum=u.Vector2D(1,.5),maximum=u.Vector2D(1,.5)))
    slot.set_alignment(u.Vector2D(1,.5))
    slot.set_position(u.Vector2D(0,0))
    slot.set_auto_size(True)
    for name,width,height in [('DialogSize',680,420),('ServiceSize',960,880),('TradeSize',1560,850),('ScreenSize',960,880)]:
        get(bp,name).set_width_override(width)
        get(bp,name).set_height_override(height)
    finish(bp)

fit_npc_composition()
