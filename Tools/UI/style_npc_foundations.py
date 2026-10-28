"""Apply the NPC design foundations to editable WBP/style BP assets.

Run with runpy.run_path from the editor. Does not save the level or other assets.
Logical units use the existing 1600x900 composition reference: 48 button height,
28/24/20/18 type hierarchy, 20 outer / 16 inner padding, 16 block / 8 row gap.
All brushes, typography and geometry are stored in Designer assets. Native code
only selects authored states and supplies text. Safe to run again.
"""
import os
import runpy
import unreal as u

helpers = runpy.run_path(os.path.join(os.path.dirname(__file__), 'author_npc_views.py'))
asset, get, add, text, box, button, create, finish, cls = [helpers[k] for k in
    ('asset','get','add','text','box','button','create','finish','cls')]
FOLDER = helpers['FOLDER']
FG = (.90,.92,.94,1)
MUTED = (.61,.67,.73,1)
AMBER = (.95,.54,.16,1)
GREEN = (.30,.76,.51,1)
RED = (.96,.45,.39,1)
PANEL = (.035,.043,.052,.98)
EDGE = (.30,.35,.41,1)

def color(value):
    return u.LinearColor(*value)

def tint(value):
    return u.SlateColor(specified_color=color(value))

def brush(fill, edge=EDGE, width=1.5):
    result = u.SlateBrush()
    result.draw_as = u.SlateBrushDrawType.ROUNDED_BOX
    result.tint_color = tint(fill)
    outline = result.outline_settings
    outline.color = tint(edge)
    outline.width = width
    outline.corner_radii = u.Vector4(0,0,0,0)
    outline.rounding_type = u.SlateBrushRoundingType.FIXED_RADIUS
    result.outline_settings = outline
    return result

def pad(widget, values):
    slot = widget.get_editor_property('Slot')
    if slot and hasattr(slot,'set_padding'):
        slot.set_padding(u.Margin(*values))

def font(widget, size, ink=None):
    value = widget.get_editor_property('Font')
    value.size = size
    widget.set_font(value)
    if ink:
        widget.set_color_and_opacity(tint(ink))

def ensure(bp, parent, kind, name, **kwargs):
    return get(bp,name) or add(bp,parent,kind,name,**kwargs)

def move(bp, name, parent, index=-1):
    import json
    destination=get(bp,parent)
    if index < 0 and get(bp,name).get_parent() == destination:
        index=destination.get_children_count()-1
    result = json.loads(u.CURemoteLibrary.reparent_widget(bp.get_path_name(),name,parent,index,False))
    if not result.get('success'):
        raise RuntimeError(result)

def all_widgets(bp):
    # Traverse only authored widgets, never nested instances of a shared WBP.
    roots = ('Overlay_0','HorizontalBox_0','VerticalBox_0','SizeBox_0','Border_0')
    root = next((get(bp,name) for name in roots if get(bp,name)),None)
    def walk(widget):
        yield widget
        if isinstance(widget,u.PanelWidget):
            for child in widget.get_all_children():
                yield from walk(child)
    return list(walk(root)) if root else []

def styles():
    for name in ('BP_NPCButtonStyle','BP_NPCPrimaryButtonStyle','BP_NPCTradeItemStyle'):
        bp = asset(name)
        cdo = u.get_default_object(bp.generated_class())
        primary = name == 'BP_NPCPrimaryButtonStyle'
        states = {
            'NormalBase': brush((.38,.17,.035,1),AMBER) if primary else brush((.028,.035,.043,1)),
            'NormalHovered': brush((.48,.23,.055,1),(.99,.71,.36,1),2) if primary else brush((.070,.085,.102,1),(.67,.74,.81,1),2),
            'NormalPressed': brush((.24,.10,.02,1),AMBER,2) if primary else brush((.045,.055,.067,1),(.80,.85,.90,1),2),
            'SelectedBase': brush((.13,.073,.026,1),AMBER,2),
            'SelectedHovered': brush((.19,.105,.035,1),(1,.69,.33,1),2),
            'SelectedPressed': brush((.10,.055,.02,1),AMBER,2),
            'Disabled': brush((.035,.043,.052,1),(.17,.20,.24,1),1.5),
        }
        for key,value in states.items():
            cdo.set_editor_property(key,value)
        cdo.set_editor_property('ButtonPadding',u.Margin(0,0,0,0))
        cdo.set_editor_property('MinWidth',0)
        cdo.set_editor_property('MinHeight',0 if 'TradeItem' in name else 48)
        finish(bp)
    for name in ('WBP_NPCButton','WBP_NPCPrimaryButton'):
        bp = asset(name)
        get(bp,'SizeBox_0').set_min_desired_height(48)
        font(get(bp,'Text_Label'),20,FG)
        pad(get(bp,'Text_Label'),(12,6,12,6))
        finish(bp)
    bp = asset('WBP_NPCCompactButton') or create('WBP_NPCCompactButton','SizeBox',cls('/Script/PADO.PDButtonBase'))
    get(bp,'SizeBox_0').set_min_desired_width(48)
    get(bp,'SizeBox_0').set_min_desired_height(48)
    if not get(bp,'Text_Label'):
        text(bp,'SizeBox_0','Text_Label','+',20,pad=(8,4,8,4),center=True)
    font(get(bp,'Text_Label'),20,FG)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo=u.get_default_object(bp.generated_class())
    cdo.set_editor_property('bApplyUITheme',False)
    cdo.set_editor_property('Style',asset('BP_NPCButtonStyle').generated_class())
    finish(bp)

def rows():
    bp=asset('WBP_NPCTextRow')
    for name,ink,size in [('RowText',FG,20),('RowTitle',FG,24),('RowMuted',MUTED,18),('RowNegative',RED,20),('RowPositive',GREEN,20)]:
        widget=get(bp,name) or text(bp,'VerticalBox_0',name,'항목',size)
        font(widget,size,ink)
        pad(widget,(0,0,0,8))
        widget.set_visibility(u.SlateVisibility.HIT_TEST_INVISIBLE if name=='RowText' else u.SlateVisibility.COLLAPSED)
    finish(bp)
    bp=asset('WBP_NPCListEntry')
    ensure(bp,'VerticalBox_0','HorizontalBox','EntryHeader')
    move(bp,'EntryHeader','VerticalBox_0',0)
    for name,kind,ink in [('EntryLockIcon',9,AMBER),('EntryCompleteIcon',8,GREEN)]:
        icon=ensure(bp,'EntryHeader','/Script/PADO.PDResearchIcon',name,pad=(0,0,8,0),v=u.VerticalAlignment.V_ALIGN_CENTER)
        icon.set_editor_property('Kind',kind)
        icon.set_editor_property('IconColor',color(ink))
        icon.set_visibility(u.SlateVisibility.COLLAPSED)
    move(bp,'EntryButton','EntryHeader')
    slot=get(bp,'EntryButton').get_editor_property('Slot')
    slot.set_size(u.SlateChildSize(value=1,size_rule=u.SlateSizeRule.FILL))
    pad(get(bp,'EntryHeader'),(0,0,0,8))
    font(get(bp,'EntryHint'),18,MUTED)
    pad(get(bp,'EntryHint'),(0,0,0,8))
    finish(bp)

def craft():
    bp=asset('WBP_NPCCraftView')
    for old,new,value,primary,compact in [('CraftMinus','CraftMinusButton','−',False,True),('CraftPlus','CraftPlusButton','+',False,True),('CraftMax','CraftMaxButton','최대',False,False),('CraftConfirm','CraftConfirmButton','제작',True,False)]:
        if get(bp,new):
            pad(get(bp,new),(0,0,8,0) if not primary else (0,12,0,0))
            continue
        parent='CraftDetailBody' if primary else 'CraftQuantityRow'
        old_widget=get(bp,old)
        index=-1
        if old_widget and old_widget.get_parent():
            index=old_widget.get_parent().get_child_index(old_widget)
        # The authoring API also removes UE 5.8's variable GUID. Detaching alone
        # leaves stale variable metadata, even when the old control is unused.
        if not old_widget: raise RuntimeError('Missing craft control: '+old)
        import json
        removed=json.loads(u.CURemoteLibrary.remove_widget(bp.get_path_name(),old,False))
        if not removed.get('success'): raise RuntimeError(removed)
        if not get(bp,new):
            kind='WBP_NPCCompactButton' if compact else 'WBP_NPCPrimaryButton' if primary else 'WBP_NPCButton'
            path=FOLDER+'/'+kind+'.'+kind+'_C'
            cls(path)
            widget=add(bp,parent,path,new)
            move(bp,new,parent,index)
            widget.set_button_text(value)
        pad(get(bp,new),(0,0,8,0) if not primary else (0,12,0,0))
    for name,size,ink in [('CraftName',26,FG),('CraftListTitle',24,FG),('CraftMaterialTitle',20,FG),('CraftUnlock',18,MUTED),('CraftOutput',20,FG),('CraftMaximum',18,MUTED)]:
        font(get(bp,name),size,ink)
        pad(get(bp,name),(0,0,0,8))
    get(bp,'CraftIconSize').set_height_override(96)
    # Keep the action footer visible even for long unlock conditions/materials.
    # The detail content scrolls inside a bounded, Designer-editable surface.
    if not get(bp,'CraftDetailSize'):
        detail=get(bp,'CraftDetailBody')
        detail.remove_from_parent()
        bound=box(bp,'CraftDetailPanel','CraftDetailSize',height=560)
        bound.add_child(detail)
    get(bp,'CraftDetailSize').set_height_override(560)
    ensure(bp,'CraftDetailBody','ScrollBox','CraftInfoScroll',fill=1,pad=(0,0,0,16))
    move(bp,'CraftInfoScroll','CraftDetailBody',0)
    ensure(bp,'CraftInfoScroll','VerticalBox','CraftInfo')
    for name in ('CraftName','CraftIconSize','CraftUnlock','CraftMaterialTitle','CraftMaterials','CraftOutput','CraftMaximum'):
        move(bp,name,'CraftInfo')
    get(bp,'CraftInfoScroll').set_always_show_scrollbar(False)
    get(bp,'CraftActionSpacer').set_size(u.Vector2D(1,0))
    get(bp,'CraftActionSpacer').get_editor_property('Slot').set_size(u.SlateChildSize(value=1,size_rule=u.SlateSizeRule.AUTOMATIC))
    reason=get(bp,'CraftActionReason') or text(bp,'CraftDetailBody','CraftActionReason','재료가 부족합니다',18)
    font(reason,18,RED)
    move(bp,'CraftActionReason','CraftDetailBody')
    move(bp,'CraftConfirmButton','CraftDetailBody')
    reason.set_visibility(u.SlateVisibility.COLLAPSED)
    quantity=get(bp,'CraftQuantity')
    style=quantity.get_editor_property('WidgetStyle')
    style.background_image_normal=brush((.015,.020,.027,1))
    style.background_image_hovered=brush((.045,.055,.067,1),(.67,.74,.81,1),2)
    style.background_image_focused=brush((.045,.055,.067,1),AMBER,2)
    style.background_image_read_only=brush((.035,.043,.052,1),(.17,.20,.24,1))
    style.padding=u.Margin(8,6,8,6)
    text_style=style.text_style
    text_font=text_style.font
    text_font.size=20
    text_style.font=text_font
    text_style.color_and_opacity=tint(FG)
    style.text_style=text_style
    style.foreground_color=tint(FG)
    quantity.set_editor_property('WidgetStyle',style)
    get(bp,'CraftQuantitySize').set_height_override(48)
    finish(bp)

def research():
    bp=asset('WBP_NPCResearchStage')
    get(bp,'SizeBox_0').set_width_override(48)
    get(bp,'SizeBox_0').set_height_override(48)
    for state,edge,fill in [('Locked',(.23,.28,.34,1),(.025,.032,.04,1)),('Available',(.58,.65,.73,1),(.055,.067,.082,1)),('Complete',GREEN,(.035,.085,.063,1)),('Selected',AMBER,(.13,.073,.026,1)),('Hovered',(.78,.84,.9,1),(.09,.11,.135,1))]:
        outline=ensure(bp,'StageStates','Border','Stage'+state)
        outline.set_brush_color(color(edge))
        outline.set_padding(u.Margin(2,2,2,2))
        body=ensure(bp,'Stage'+state,'Border','Stage'+state+'Fill')
        body.set_brush_color(color(fill))
        body.set_padding(u.Margin(11,11,11,11))
        overlay=get(bp,'Stage'+state+'Glyphs')
        check=get(bp,'Stage'+state+'Check')
        if not overlay:
            if check: check.remove_from_parent()
            overlay=add(bp,'Stage'+state+'Fill','Overlay','Stage'+state+'Glyphs')
            if check: overlay.add_child(check)
        check=get(bp,'Stage'+state+'Check') or add(bp,overlay.get_name(),'/Script/PADO.PDResearchIcon','Stage'+state+'Check')
        check.set_editor_property('Kind',8)
        check.set_editor_property('IconColor',color(GREEN))
        check.set_visibility(u.SlateVisibility.HIDDEN)
        lock=ensure(bp,overlay.get_name(),'/Script/PADO.PDResearchIcon','Stage'+state+'Lock')
        lock.set_editor_property('Kind',9)
        lock.set_editor_property('IconColor',color(AMBER if state=='Selected' else MUTED))
        lock.set_visibility(u.SlateVisibility.HIT_TEST_INVISIBLE if state=='Locked' else u.SlateVisibility.HIDDEN)
    finish(bp)
    bp=asset('WBP_NPCResearchView')
    for name,ink in [('ResearchShortage',RED),('ResearchCompleted',GREEN)]:
        widget=get(bp,name) or text(bp,'ResearchDetail',name,'',18)
        font(widget,18,ink)
        move(bp,name,'ResearchDetail')
        widget.set_visibility(u.SlateVisibility.COLLAPSED)
    for name in ('ResearchPurchase','ResearchRefund','ResearchCancel'):
        move(bp,name,'ResearchDetail')
    get(bp,'ResearchTrackPanel').get_editor_property('Slot').set_size(u.SlateChildSize(value=2.4,size_rule=u.SlateSizeRule.FILL))
    finish(bp)

def foundations():
    sizes={'ShopNameText':28,'QuestTitle':26,'ResearchTitle':26,'SelectedName':26,
           'GreetingText':24,'InventoryTitle':24,'ShopTitle':24,'BagTitle':24,'StashTitle':24,
           'ResearchEffect':24,'ItemName':18,'ItemPrice':16,'CloseHint':18,
           'ResearchRefund':18,'ResearchReason':18,'TrackName':16,'TrackProgress':16,
           'CraftUnlock':18,'CraftMaximum':18,'CraftActionReason':18,'ResearchShortage':18,'ResearchCompleted':18}
    muted={'CreditsText','InventoryHint','CloseHint','ResearchStage','ResearchRefund','ResearchReason','QuestPrerequisites','QuestAutomatic','ItemPrice','LegacySource','LegacyRule','LegacyOnce'}
    special={'MarkerText':AMBER,'CraftActionReason':RED,'ResearchShortage':RED,'ResearchCompleted':GREEN,'QuestNotice':RED,'CraftUnlock':MUTED}
    sections={'CraftName','QuestTitle','ResearchTitle','SelectedName','InventoryTitle','ShopTitle','BagTitle','StashTitle'}
    for path in u.EditorAssetLibrary.list_assets(FOLDER,recursive=False,include_folder=False):
        bp=u.load_asset(path)
        if not isinstance(bp,u.WidgetBlueprint): continue
        for widget in all_widgets(bp):
            name=widget.get_name()
            if widget.get_class().get_name()=='PDNPCPanel':
                widget.set_editor_property('Background',brush(PANEL,EDGE,1.5))
                widget.set_padding(u.Margin(20,20,20,20) if name=='Border_Window' else u.Margin(16,16,16,16))
            if isinstance(widget,u.TextBlock) and not name.startswith(('Row','Entry')) and name!='Text_Label':
                size=sizes.get(name,18 if name in muted else 20)
                if name in ('CraftName','CraftListTitle'): size=26 if name=='CraftName' else 24
                font(widget,size,special.get(name,MUTED if name in muted else FG))
                slot=widget.get_editor_property('Slot')
                if isinstance(slot,u.VerticalBoxSlot):
                    spacing=slot.get_editor_property('Padding')
                    if spacing.bottom in (4,6,10) or name in sections:
                        slot.set_padding(u.Margin(spacing.left,spacing.top,spacing.right,16 if name in sections else 8))
            if isinstance(widget,u.CommonButtonBase) and not isinstance(widget,u.PDResearchStageButton):
                # Fixed tab/button row spacing is authored, never set during Render().
                slot=widget.get_editor_property('Slot')
                if isinstance(slot,u.HorizontalBoxSlot):
                    old=slot.get_editor_property('Padding')
                    slot.set_padding(u.Margin(old.left,old.top,8 if old.right else 0,old.bottom))
        for name,spacing in {'Header':(0,0,0,16),'ServiceTabs':(0,0,0,16),'ServiceSwitcher':(0,0,0,16),
                             'InventoryHost':(0,0,16,0),'TradeDetail':(0,0,16,0),'Shop':(0,0,0,0),
                             'DialogButtons':(0,16,0,0),'StatusRow':(0,0,0,8),'SaveRow':(0,0,0,8),
                             'QuestListHost':(0,0,16,0),'CraftListPanel':(0,0,16,0),
                             'ResearchTrackPanel':(0,0,16,0),'ResearchEffect':(0,24,0,24)}.items():
            if get(bp,name): pad(get(bp,name),spacing)
        # Compact cards deliberately keep less padding than service detail panels.
        if bp.get_name()=='WBP_NPCTradeItem':
            # The shared button draws the card boundary and its interaction
            # states. An opaque inner panel would cover the hover/selection.
            empty=u.SlateBrush()
            empty.draw_as=u.SlateBrushDrawType.NO_DRAW_TYPE
            get(bp,'ItemPanel').set_editor_property('Background',empty)
            get(bp,'ItemPanel').set_padding(u.Margin(8,8,8,8))
            get(bp,'SizeBox_0').set_min_desired_height(144)
        finish(bp)

def run():
    if u.get_editor_subsystem(u.LevelEditorSubsystem).is_in_play_in_editor():
        raise RuntimeError('Wait for play mode to end before authoring UI assets.')
    styles()
    rows()
    craft()
    research()
    foundations()
    print('NPC DESIGN FOUNDATIONS COMPLETE')

if __name__=='<run_path>' or __name__=='__main__':
    run()
