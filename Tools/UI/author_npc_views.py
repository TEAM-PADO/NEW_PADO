"""One-time NPC Designer asset authoring. Run in the Unreal Editor Python console.

Existing assets are preserved. Runtime code only fills the named controls below.
Only assets created/changed by this script are saved; the open level is untouched.
"""
import json
import unreal as u

FOLDER = '/Game/PADO/UI/NPC'
FG = u.LinearColor(.88, .9, .92, 1)
MUTED = u.LinearColor(.53, .57, .62, 1)
AMBER = u.LinearColor(.9, .52, .17, 1)
DIRTY = []

def cls(path):
    return u.load_class(None, path)

def asset(name):
    return u.load_asset(FOLDER + '/' + name)

def create(name, root='VerticalBox', parent=None):
    existing = asset(name)
    if existing:
        return None
    settings = u.get_default_object(cls('/Script/UMGEditor.UMGEditorProjectSettings'))
    old = settings.get_editor_property('DefaultRootWidget')
    selector = settings.get_editor_property('bUseWidgetTemplateSelector')
    try:
        settings.set_editor_property('DefaultRootWidget', getattr(u, root))
        settings.set_editor_property('bUseWidgetTemplateSelector', False)
        factory = u.WidgetBlueprintFactory()
        factory.set_editor_property('ParentClass', parent or u.UserWidget)
        bp = u.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, u.WidgetBlueprint, factory)
    finally:
        settings.set_editor_property('DefaultRootWidget', old)
        settings.set_editor_property('bUseWidgetTemplateSelector', selector)
    DIRTY.append(bp)
    return bp

def tree(bp):
    return u.find_object(bp, 'WidgetTree')

def get(bp, name):
    return u.find_object(tree(bp), name)

def root(kind):
    return kind + '_0'

def add(bp, parent, kind, name, fill=None, pad=None, h=None, v=None):
    path = bp.get_path_name()
    result = json.loads(u.CURemoteLibrary.add_widget_to_parent(path, parent, kind, name, -1, '{}', False))
    if not result.get('success'):
        raise RuntimeError(result)
    obj = get(bp, name)
    slot = obj.get_editor_property('Slot')
    if fill is not None:
        slot.set_size(u.SlateChildSize(value=fill, size_rule=u.SlateSizeRule.FILL))
    if pad is not None and hasattr(slot, 'set_padding'):
        slot.set_padding(u.Margin(*pad))
    if h is not None:
        slot.set_horizontal_alignment(h)
    if v is not None:
        slot.set_vertical_alignment(v)
    return obj

def text(bp, parent, name, value='', size=18, muted=False, fill=None, pad=(0,0,0,6), center=False):
    obj = add(bp, parent, '/Script/CommonUI.CommonTextBlock', name, fill=fill, pad=pad)
    obj.set_text(value)
    font = obj.get_editor_property('Font')
    font.size = size
    obj.set_font(font)
    obj.set_color_and_opacity(u.SlateColor(specified_color=MUTED if muted else FG))
    obj.set_auto_wrap_text(True)
    if center:
        obj.set_editor_property('Justification',u.TextJustify.CENTER)
    return obj

def box(bp, parent, name, w=None, height=None, fill=None, pad=None, h=None):
    obj = add(bp, parent, 'SizeBox', name, fill=fill, pad=pad, h=h)
    if w is not None:
        obj.set_width_override(w)
    if height is not None:
        obj.set_height_override(height)
    return obj

def button(bp, parent, name, value, primary=False, fill=None, pad=(0,0,8,0)):
    kind = FOLDER + '/WBP_NPC' + ('PrimaryButton' if primary else 'Button') + '.WBP_NPC' + ('PrimaryButton' if primary else 'Button') + '_C'
    cls(kind)
    obj = add(bp, parent, kind, name, fill=fill, pad=pad)
    obj.set_button_text(value)
    return obj

def panel(bp, parent, name, fill=None, pad=None):
    return add(bp, parent, '/Script/PADO.PDNPCPanel', name, fill=fill, pad=pad)

def finish(bp):
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    if 'BS_ERROR' in str(bp.get_editor_property('Status')):
        raise RuntimeError('Compile failed: ' + bp.get_name())
    if hasattr(u,'PDNPCDesignerLibrary'):
        u.PDNPCDesignerLibrary.prepare_npc_asset_for_save(bp)
    if not u.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False):
        raise RuntimeError('Save failed: ' + bp.get_path_name())
    print('AUTHORED', bp.get_name())

def buttons():
    for primary in (False, True):
        name = 'WBP_NPCPrimaryButton' if primary else 'WBP_NPCButton'
        bp = create(name, 'SizeBox', cls('/Script/PADO.PDButtonBase'))
        if not bp:
            continue
        get(bp, root('SizeBox')).set_min_desired_height(44)
        label = text(bp, root('SizeBox'), 'Text_Label', '확인' if primary else '선택', size=18, pad=(14,8,14,8), center=True)
        u.BlueprintEditorLibrary.compile_blueprint(bp)
        cdo = u.get_default_object(bp.generated_class())
        try: cdo.set_editor_property('bApplyUITheme', False)
        except Exception: pass  # Reapplied by configure() after native reflection reload.
        cdo.set_editor_property('Style', cls('/Script/PADO.PDNPCPrimaryButtonStyle' if primary else '/Script/PADO.PDNPCButtonStyle'))
        finish(bp)

def rows():
    bp = create('WBP_NPCTextRow')
    if bp:
        text(bp, root('VerticalBox'), 'RowText', '항목 · 수량', muted=True)
        finish(bp)
    bp = create('WBP_NPCListEntry')
    if bp:
        button(bp, root('VerticalBox'), 'EntryButton', '목록 항목', fill=None, pad=(0,0,0,4))
        text(bp, root('VerticalBox'), 'EntryHint', '해금 조건', size=15, muted=True)
        finish(bp)

def shell():
    bp = create('WBP_NPCShell', 'Overlay')
    if not bp:
        return
    r = root('Overlay')
    shade = add(bp, r, 'Image', 'Image_Dim', h=u.HorizontalAlignment.H_ALIGN_FILL, v=u.VerticalAlignment.V_ALIGN_FILL)
    shade.set_color_and_opacity(u.LinearColor(0,0,0,.25))
    add(bp, r, 'ScaleBox', 'ScreenScale', pad=(32,24,32,24), h=u.HorizontalAlignment.H_ALIGN_FILL, v=u.VerticalAlignment.V_ALIGN_FILL)
    box(bp, 'ScreenScale', 'CompositionReference', 1600, 900)
    add(bp, 'CompositionReference', 'CanvasPanel', 'CompositionCanvas')
    screen = box(bp, 'CompositionCanvas', 'ScreenSize', 960, 880)
    screen_slot = screen.get_editor_property('Slot')
    screen_slot.set_anchors(u.Anchors(minimum=u.Vector2D(1,.5),maximum=u.Vector2D(1,.5)))
    screen_slot.set_alignment(u.Vector2D(1,.5))
    screen_slot.set_position(u.Vector2D(0,0))
    screen_slot.set_auto_size(True)
    panel(bp, 'ScreenSize', 'Border_Window')
    add(bp, 'Border_Window', 'VerticalBox', 'Body')
    add(bp, 'Body', 'HorizontalBox', 'Header', pad=(0,0,0,14))
    add(bp, 'Header', 'VerticalBox', 'Identity', fill=1)
    text(bp, 'Identity', 'ShopNameText', 'NPC', size=28)
    text(bp, 'Header', 'CreditsText', '보유 크레딧', size=16, pad=(12,0,12,0))
    button(bp, 'Header', 'CloseButton', '닫기', pad=(0,0,0,0))
    add(bp, 'Body', 'HorizontalBox', 'ServiceTabs', pad=(0,0,0,12))
    for name in ('PreviousTabHint','NextTabHint'):
        hint = add(bp, 'ServiceTabs', '/Script/PADO.PDInputKeyWidget', name, pad=(0,0,8,0), v=u.VerticalAlignment.V_ALIGN_CENTER)
        hint.set_editor_property('IconHeight', 28)
        if name == 'PreviousTabHint':
            for key,label in [('Trade','거래'),('Craft','제작'),('Quest','의뢰'),('CoreCraft','코어 제작'),('Upgrade','연구')]:
                button(bp, 'ServiceTabs', 'Tab_' + key, label)
    add(bp, 'Body', 'WidgetSwitcher', 'ServiceSwitcher', fill=1, pad=(0,0,0,12))
    add(bp, 'ServiceSwitcher', 'HorizontalBox', 'TradeColumns')
    box(bp, 'TradeColumns', 'InventoryHost', fill=1, pad=(0,0,12,0))
    add(bp, 'InventoryHost', 'VerticalBox', 'InventoryFallback')
    text(bp, 'InventoryFallback', 'InventoryTitle', '인벤토리')
    text(bp, 'InventoryFallback', 'InventoryHint', '판매할 아이템을 선택하세요.', muted=True)
    add(bp, 'InventoryFallback', 'ScrollBox', 'InventoryScroll', fill=1)
    add(bp, 'InventoryScroll', 'UniformGridPanel', 'InventoryGrid')
    add(bp, 'TradeColumns', 'VerticalBox', 'TradeDetail', fill=1, pad=(12,0,12,0))
    add(bp, 'TradeDetail', 'HorizontalBox', 'ModeTabs', pad=(0,0,0,12))
    button(bp, 'ModeTabs', 'BuyTab', '구매', fill=1)
    button(bp, 'ModeTabs', 'SellTab', '판매', fill=1, pad=(0,0,0,0))
    add(bp, 'TradeDetail', 'VerticalBox', 'DetailTop', fill=1)
    add(bp, 'DetailTop', 'WidgetSwitcher', 'TradeSwitcher')
    box(bp, 'TradeSwitcher', 'SelectedIconSize', height=150)
    add(bp, 'SelectedIconSize', 'ScaleBox', 'SelectedIconScale')
    add(bp, 'SelectedIconScale', 'Image', 'SelectedImage')
    box(bp, 'TradeSwitcher', 'SaleSlotsHost')
    scroll = add(bp, 'SaleSlotsHost', 'ScrollBox', 'SaleSlotsScroll')
    scroll.set_always_show_scrollbar(True)
    # The existing inventory grid WBP remains the owner of inventory tile presentation.
    # Grid is supplied from inventory settings at runtime into this authored scroll host.
    text(bp, 'DetailTop', 'SelectedName', '아이템 선택', size=24)
    box(bp, 'DetailTop', 'ItemDescriptionHost', height=128, pad=(0,0,0,6))
    add(bp, 'ItemDescriptionHost', 'ScrollBox', 'ItemDescriptionScroll')
    text(bp, 'ItemDescriptionScroll', 'SelectedDescription', '아이템 설명', muted=True)
    text(bp, 'TradeDetail', 'QuantityLabel', '구매 수량', muted=True)
    add(bp, 'TradeDetail', 'HorizontalBox', 'TradeQuantityRow', pad=(0,0,0,8))
    button(bp, 'TradeQuantityRow', 'MinusButton', '−')
    text(bp, 'TradeQuantityRow', 'QuantityText', '1', fill=1, center=True, pad=(12,0,12,0))
    button(bp, 'TradeQuantityRow', 'PlusButton', '+', pad=(0,0,0,0))
    text(bp, 'TradeDetail', 'TotalText', '합계')
    add(bp, 'TradeDetail', 'HorizontalBox', 'TradeActions')
    button(bp, 'TradeActions', 'ConfirmButton', '구매 확정', primary=True, fill=1)
    button(bp, 'TradeActions', 'ResetButton', '초기화', fill=1, pad=(0,0,0,0))
    add(bp, 'TradeColumns', 'VerticalBox', 'Shop', fill=1, pad=(12,0,0,0))
    text(bp, 'Shop', 'ShopTitle', '판매 목록')
    add(bp, 'Shop', 'HorizontalBox', 'ShopTabs', pad=(0,0,0,8))
    for key,label in [('Weapon','무기'),('Ammo','탄약'),('Gear','장비'),('Consumable','소모품')]:
        button(bp, 'ShopTabs', 'ShopTab_' + key, label, fill=1, pad=(0,0,4,0))
    text(bp, 'Shop', 'ShopEmptyText', '이 분류에 판매 품목이 없습니다.', muted=True)
    add(bp, 'Shop', 'ScrollBox', 'OfferScroll', fill=1)
    add(bp, 'OfferScroll', 'UniformGridPanel', 'OfferGrid').set_slot_padding(u.Margin(4,4,4,4))
    box(bp, 'ServiceSwitcher', 'QuestHost')
    add(bp, 'QuestHost', 'VerticalBox', 'QuestFallback')
    text(bp, 'QuestFallback', 'QuestFallbackTitle', '의뢰', size=24)
    text(bp, 'QuestFallback', 'QuestFallbackHint', '연결된 의뢰가 없습니다.', muted=True)
    add(bp, 'ServiceSwitcher', 'ScrollBox', 'RecipeScroll')
    add(bp, 'RecipeScroll', 'VerticalBox', 'PendingPage')
    add(bp, 'ServiceSwitcher', 'VerticalBox', 'DialogPage')
    text(bp, 'DialogPage', 'GreetingText', '무슨 일로 왔지?', size=22)
    text(bp, 'DialogPage', 'DialogLockText', '출격 준비 중에는 서비스를 이용할 수 없습니다.', muted=True)
    add(bp, 'DialogPage', 'Spacer', 'DialogSpace', fill=1)
    add(bp, 'DialogPage', 'HorizontalBox', 'DialogButtons', pad=(0,12,0,0))
    for key,label in [('Trade','거래'),('Craft','제작'),('Quest','의뢰'),('CoreCraft','코어 제작'),('Upgrade','연구'),('Close','닫기')]:
        button(bp, 'DialogButtons', 'Dialog_' + key, label)
    for prefix in ('Status','Save'):
        add(bp, 'Body', 'HorizontalBox', prefix + 'Row', pad=(0,0,0,6))
        text(bp, prefix + 'Row', 'StatusLabel' if prefix == 'Status' else 'SaveLabel', '', muted=True, fill=1)
        button(bp, prefix + 'Row', 'RetryButton' if prefix == 'Status' else 'SaveRetryButton', '다시 시도' if prefix == 'Status' else '저장 다시 시도', pad=(0,0,0,0))
    text(bp, 'Body', 'CloseHint', 'Tab 닫기 · Esc 대화로', size=15, muted=True)
    # Collapsed size templates make each mode's dimensions editable in the Designer.
    for name,w,height in [('DialogSize',680,420),('ServiceSize',960,880),('TradeSize',1560,850)]:
        box(bp, r, name, w, height).set_visibility(u.SlateVisibility.COLLAPSED)
    finish(bp)

def quest():
    bp = create('WBP_NPCQuestView', 'HorizontalBox')
    if not bp:
        return
    box(bp, root('HorizontalBox'), 'QuestListHost', 340, pad=(0,0,20,0))
    panel(bp, 'QuestListHost', 'QuestListPanel')
    add(bp, 'QuestListPanel', 'ScrollBox', 'QuestListScroll')
    add(bp, 'QuestListScroll', 'VerticalBox', 'QuestList')
    panel(bp, root('HorizontalBox'), 'QuestDetailPanel', fill=1)
    add(bp, 'QuestDetailPanel', 'VerticalBox', 'QuestDetail')
    text(bp, 'QuestDetail', 'QuestTitle', '의뢰 제목', size=26)
    text(bp, 'QuestDetail', 'QuestDialogue', '의뢰 대사')
    text(bp, 'QuestDetail', 'QuestAutomatic', '자동 진행 의뢰', muted=True)
    text(bp, 'QuestDetail', 'QuestPrerequisites', '선행 조건', muted=True)
    add(bp, 'QuestDetail', 'VerticalBox', 'QuestMaterials')
    add(bp, 'QuestDetail', 'VerticalBox', 'QuestRewards')
    text(bp, 'QuestDetail', 'QuestNotice', '', muted=True)
    add(bp, 'QuestDetail', 'Spacer', 'QuestActionSpace', fill=1)
    button(bp, 'QuestDetail', 'QuestAction', '수락', primary=True, pad=(0,12,0,0))
    finish(bp)

def research():
    bp = create('WBP_NPCResearchView')
    if bp:
        text(bp, root('VerticalBox'), 'ResearchNotice', '연구 이용 조건', muted=True)
        add(bp, root('VerticalBox'), 'HorizontalBox', 'ResearchColumns', fill=1)
        panel(bp, 'ResearchColumns', 'ResearchTrackPanel', fill=3, pad=(0,0,20,0))
        add(bp, 'ResearchTrackPanel', 'HorizontalBox', 'ResearchTracks')
        panel(bp, 'ResearchColumns', 'ResearchDetailPanel', fill=1)
        add(bp, 'ResearchDetailPanel', 'VerticalBox', 'ResearchDetail')
        text(bp, 'ResearchDetail', 'ResearchTitle', '연구 이름', size=26)
        text(bp, 'ResearchDetail', 'ResearchStage', '현재 단계 → 선택 단계', muted=True)
        text(bp, 'ResearchDetail', 'ResearchEffect', '현재 효과 → 선택 효과', size=24, pad=(0,36,0,36))
        text(bp, 'ResearchDetail', 'ResearchCost', '필요 재료')
        text(bp, 'ResearchDetail', 'ResearchReason', '', size=16, muted=True)
        add(bp, 'ResearchDetail', 'Spacer', 'ResearchActionSpace', fill=1)
        button(bp, 'ResearchDetail', 'ResearchPurchase', '연구', primary=True, pad=(0,0,0,12))
        text(bp, 'ResearchDetail', 'ResearchRefund', '연구는 되돌릴 수 없습니다.', size=15, muted=True)
        button(bp, 'ResearchDetail', 'ResearchCancel', '취소', pad=(0,0,0,0))
        finish(bp)
    bp = create('WBP_NPCResearchTrack', 'Overlay')
    if bp:
        background = add(bp, root('Overlay'), 'Border', 'TrackSelection', h=u.HorizontalAlignment.H_ALIGN_FILL, v=u.VerticalAlignment.V_ALIGN_FILL)
        background.set_brush_color(u.LinearColor(.1,.12,.15,1))
        background.set_visibility(u.SlateVisibility.COLLAPSED)
        add(bp, root('Overlay'), 'VerticalBox', 'TrackBody', pad=(6,20,6,20))
        box(bp, 'TrackBody', 'TrackIconSize', 32, 32, h=u.HorizontalAlignment.H_ALIGN_CENTER)
        add(bp, 'TrackIconSize', '/Script/PADO.PDResearchIcon', 'TrackIcon')
        box(bp, 'TrackBody', 'TrackNameSize', height=64, pad=(0,16,0,0))
        text(bp, 'TrackNameSize', 'TrackName', '연구 항목', size=15, pad=None, center=True)
        text(bp, 'TrackBody', 'TrackProgress', '0 / 5', size=16, muted=True, center=True)
        add(bp, 'TrackBody', 'VerticalBox', 'TrackStages', pad=(0,14,0,0))
        finish(bp)
    bp = create('WBP_NPCResearchStage', 'SizeBox', cls('/Script/PADO.PDResearchStageButton'))
    if bp:
        get(bp, root('SizeBox')).set_width_override(44)
        get(bp, root('SizeBox')).set_height_override(44)
        add(bp, root('SizeBox'), 'WidgetSwitcher', 'StageStates')
        for state,color in [('Locked',(.22,.25,.29,1)),('Available',(.53,.57,.62,1)),('Complete',(.24,.62,.42,1)),('Selected',(.9,.52,.17,1))]:
            outline = add(bp, 'StageStates', 'Border', 'Stage' + state)
            outline.set_brush_color(u.LinearColor(*color))
            outline.set_padding(u.Margin(2,2,2,2))
            fill = add(bp, 'Stage' + state, 'Border', 'Stage' + state + 'Fill')
            fill.set_brush_color(u.LinearColor(.035,.045,.055,1))
            fill.set_padding(u.Margin(10,10,10,10))
            check = add(bp, 'Stage' + state + 'Fill', '/Script/PADO.PDResearchIcon', 'Stage' + state + 'Check')
            try: check.set_editor_property('Kind',8)
            except Exception: pass
        finish(bp)
    bp = create('WBP_NPCResearchStageRow')
    if bp:
        box(bp, root('VerticalBox'), 'StageConnectorSize', 1, 24, h=u.HorizontalAlignment.H_ALIGN_CENTER)
        add(bp, 'StageConnectorSize', 'Border', 'StageConnector').set_brush_color(u.LinearColor(.22,.25,.29,1))
        path = FOLDER + '/WBP_NPCResearchStage.WBP_NPCResearchStage_C'
        cls(path)
        add(bp, root('VerticalBox'), path, 'StageNode', h=u.HorizontalAlignment.H_ALIGN_CENTER)
        finish(bp)

def trade_item():
    bp = create('WBP_NPCTradeItem', 'SizeBox', cls('/Script/PADO.PDTradeItemButton'))
    if not bp:
        return
    get(bp, root('SizeBox')).set_min_desired_width(100)
    get(bp, root('SizeBox')).set_min_desired_height(132)
    panel(bp, root('SizeBox'), 'ItemPanel')
    add(bp, 'ItemPanel', 'VerticalBox', 'ItemBody')
    box(bp, 'ItemBody', 'IconSize', 60,60,h=u.HorizontalAlignment.H_ALIGN_CENTER)
    add(bp, 'IconSize', 'ScaleBox', 'ItemIconScale')
    add(bp, 'ItemIconScale', 'Image', 'ItemImage')
    text(bp, 'ItemBody', 'ItemName', '아이템', size=16, pad=(0,6,0,4))
    text(bp, 'ItemBody', 'ItemPrice', '가격 · 수량', size=14, muted=True)
    box(bp, 'ItemBody', 'SelectionLineSize', height=3, pad=(0,6,0,0))
    add(bp, 'SelectionLineSize', 'Border', 'SelectionLine').set_brush_color(AMBER)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = u.get_default_object(bp.generated_class())
    try: cdo.set_editor_property('bApplyUITheme',False)
    except Exception: pass
    cdo.set_editor_property('Style',cls('/Script/PADO.PDNPCButtonStyle'))
    finish(bp)

def craft_buttons():
    bp = asset('WBP_NPCCraftView')
    probe = get(bp, 'MigrationProbe')
    if probe:
        probe.remove_from_parent()
    for name in ('CraftMinus','CraftPlus','CraftMax','CraftConfirm','CraftMinusButton','CraftPlusButton','CraftMaxButton','CraftConfirmButton'):
        if get(bp,name): get(bp,name).set_editor_property('bApplyUITheme',False)
    finish(bp)

def extra_views():
    bp = create('WBP_NPCInventoryView')
    if bp:
        box(bp,root('VerticalBox'),'TradeInventoryArea')
        scroll = add(bp,'TradeInventoryArea','ScrollBox','TradeInventoryScroll')
        scroll.set_always_show_scrollbar(True)
        panel(bp,'TradeInventoryScroll','BagFrame')
        add(bp,'BagFrame','VerticalBox','BagBody')
        text(bp,'BagBody','BagTitle','가방',pad=(0,0,0,10))
        add(bp,'BagBody','VerticalBox','TradeInventoryBody')
        panel(bp,root('VerticalBox'),'StashFrame',fill=1,pad=(0,10,0,0))
        add(bp,'StashFrame','VerticalBox','TradeStashBody')
        text(bp,'TradeStashBody','StashTitle','창고',pad=(0,0,0,10))
        box(bp,'TradeStashBody','StashTabsHost',pad=(0,0,0,4))
        scroll = add(bp,'TradeStashBody','ScrollBox','TradeStashScroll',fill=1)
        scroll.set_always_show_scrollbar(True)
        finish(bp)
    bp = create('WBP_NPCPrompt', 'Border')
    if bp:
        get(bp,root('Border')).set_padding(u.Margin(8,6,8,6))
        get(bp,root('Border')).set_brush_color(u.LinearColor(.035,.045,.055,.9))
        add(bp,root('Border'),'VerticalBox','PromptBody')
        marker = text(bp,'PromptBody','MarkerText','!',size=28,center=True)
        marker.set_color_and_opacity(u.SlateColor(specified_color=AMBER))
        marker.set_visibility(u.SlateVisibility.COLLAPSED)
        text(bp,'PromptBody','NameText','NPC',size=20,center=True)
        row = add(bp,'PromptBody','HorizontalBox','PromptRow',h=u.HorizontalAlignment.H_ALIGN_CENTER)
        key = add(bp,'PromptRow','/Script/PADO.PDInputKeyWidget','PromptKey',v=u.VerticalAlignment.V_ALIGN_CENTER)
        key.set_editor_property('IconHeight',28)
        text(bp,'PromptRow','ActionText','대화',size=20,pad=(10,0,4,0))
        row.set_visibility(u.SlateVisibility.COLLAPSED)
        finish(bp)
    bp = create('WBP_NPCLegacyQuestView')
    if bp:
        text(bp,root('VerticalBox'),'LegacyTitle','의뢰',size=26)
        text(bp,root('VerticalBox'),'LegacyTest','테스트 화면',muted=True)
        add(bp,root('VerticalBox'),'HorizontalBox','LegacyTop',fill=1)
        panel(bp,'LegacyTop','LegacyPicturePanel',fill=.85,pad=(0,0,24,0))
        add(bp,'LegacyPicturePanel','VerticalBox','LegacyPicture')
        add(bp,'LegacyPicture','ScaleBox','LegacyImageScale',fill=1)
        add(bp,'LegacyImageScale','Image','LegacyImage')
        text(bp,'LegacyPicture','LegacyPlaceholder','이미지 준비 중',muted=True)
        add(bp,'LegacyTop','VerticalBox','LegacyDetail',fill=1)
        for name,value in [('LegacyQuestTitle','의뢰 제목'),('LegacyState','상태'),('LegacyDescription','의뢰 설명'),('LegacyGoal','목표'),('LegacySource','재료 위치'),('LegacyRule','재료 사용 규칙'),('LegacyOnce','1회 진행')]:
            text(bp,'LegacyDetail',name,value,size=24 if name=='LegacyQuestTitle' else 18,muted=name in ('LegacyState','LegacySource','LegacyRule','LegacyOnce'))
        add(bp,root('VerticalBox'),'HorizontalBox','LegacyBottom',pad=(0,16,0,0))
        add(bp,'LegacyBottom','VerticalBox','LegacyRewards',fill=1)
        text(bp,'LegacyRewards','LegacyRewardTitle','보상')
        text(bp,'LegacyRewards','LegacyReward','보상 항목')
        text(bp,'LegacyRewards','LegacyWarehouse','창고 보상',muted=True)
        button(bp,'LegacyBottom','LegacyAction','수락',primary=True)
        text(bp,root('VerticalBox'),'LegacyStatus','',muted=True)
        finish(bp)

def run(phase):
    globals()[phase]()

def configure():
    for primary in (False,True):
        name = 'BP_NPCPrimaryButtonStyle' if primary else 'BP_NPCButtonStyle'
        if not asset(name):
            factory = u.BlueprintFactory()
            factory.set_editor_property('ParentClass',cls('/Script/PADO.PDNPCPrimaryButtonStyle' if primary else '/Script/PADO.PDNPCButtonStyle'))
            style = u.AssetToolsHelpers.get_asset_tools().create_asset(name,FOLDER,u.Blueprint,factory)
            u.BlueprintEditorLibrary.compile_blueprint(style)
            u.EditorAssetLibrary.save_loaded_asset(style,only_if_is_dirty=False)
    for name in ('WBP_NPCButton','WBP_NPCPrimaryButton','WBP_NPCTradeItem'):
        bp = asset(name)
        u.get_default_object(bp.generated_class()).set_editor_property('bApplyUITheme',False)
        style = 'BP_NPCPrimaryButtonStyle' if name == 'WBP_NPCPrimaryButton' else 'BP_NPCButtonStyle'
        u.get_default_object(bp.generated_class()).set_editor_property('Style',cls(FOLDER + '/' + style + '.' + style + '_C'))
        finish(bp)
    bp = asset('WBP_NPCResearchStage')
    for state in ('Locked','Available','Complete','Selected'):
        get(bp,'Stage' + state + 'Check').set_editor_property('Kind',8)
    finish(bp)

def finish_layouts():
    # CommonButtonBase has a stock Slate button when Style is unset. Its neutral
    # style must be transparent because the stage states are drawn by the WBP.
    name = 'BP_NPCResearchButtonStyle'
    bp = asset(name)
    if not bp:
        factory = u.BlueprintFactory()
        factory.set_editor_property('ParentClass',u.CommonButtonStyle)
        bp = u.AssetToolsHelpers.get_asset_tools().create_asset(name,FOLDER,u.Blueprint,factory)
        u.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = u.get_default_object(bp.generated_class())
    brush = u.SlateBrush()
    brush.draw_as = u.SlateBrushDrawType.NO_DRAW_TYPE
    for field in ('NormalBase','NormalHovered','NormalPressed','SelectedBase','SelectedHovered','SelectedPressed','Disabled'):
        cdo.set_editor_property(field,brush)
    cdo.set_editor_property('ButtonPadding',u.Margin(0))
    cdo.set_editor_property('MinWidth',0)
    cdo.set_editor_property('MinHeight',0)
    u.EditorAssetLibrary.save_loaded_asset(bp,only_if_is_dirty=False)
    stage = asset('WBP_NPCResearchStage')
    u.get_default_object(stage.generated_class()).set_editor_property('Style',bp.generated_class())
    for state in ('Locked','Available','Complete','Selected'):
        get(stage,'Stage' + state).set_padding(u.Margin(2,2,2,2))
        get(stage,'Stage' + state + 'Fill').set_padding(u.Margin(10,10,10,10))
        get(stage,'Stage' + state + 'Check').set_editor_property('IconColor',u.LinearColor(.24,.62,.42,1))
    finish(stage)
    shell = asset('WBP_NPCShell')
    screen_slot = get(shell,'ScreenSize').get_editor_property('Slot')
    if hasattr(screen_slot,'set_horizontal_alignment'):
        screen_slot.set_horizontal_alignment(u.HorizontalAlignment.H_ALIGN_RIGHT)
    table = FOLDER.rsplit('/',1)[0] + '/Localization/ST_NPCTrade.ST_NPCTrade'
    captions = {'ShopEmptyText':'Shop.TabEmpty','ShopTitle':'Shop.Items','InventoryTitle':'Inventory.Title',
                'InventoryHint':'Inventory.SellHint','QuestFallbackTitle':'Tab.Quest','QuestFallbackHint':'Quest.Pending',
                'CloseButton':'Button.Close','Dialog_Close':'Button.Close','BuyTab':'Tab.Buy','SellTab':'Tab.Sell',
                'MinusButton':'Quantity.Minus','PlusButton':'Quantity.Plus','ResetButton':'Button.Reset'}
    for tab in ('Trade','Craft','Quest','CoreCraft','Upgrade'):
        captions['Tab_' + tab] = 'Tab.' + tab
        captions['Dialog_' + tab] = 'Tab.' + tab
    for tab in ('Weapon','Ammo','Gear','Consumable'):
        captions['ShopTab_' + tab] = 'Shop.Tab.' + tab
    u.load_asset(table)
    for name,key in captions.items():
        control = get(shell,name)
        value = u.TextLibrary.text_from_string_table(table,key)
        if hasattr(control,'set_button_text'): control.set_button_text(value)
        else: control.set_text(value)
    finish(shell)
    craft_buttons()
    bp = asset('WBP_NPCTextRow')
    get(bp,'RowText').set_color_and_opacity(u.SlateColor(specified_color=FG))
    if not get(bp,'RowTitle'):
        text(bp,root('VerticalBox'),'RowTitle','제목',size=26).set_visibility(u.SlateVisibility.COLLAPSED)
        text(bp,root('VerticalBox'),'RowMuted','항목',muted=True).set_visibility(u.SlateVisibility.COLLAPSED)
    finish(bp)
    legacy = asset('WBP_NPCQuest')
    cdo = u.get_default_object(legacy.generated_class())
    cdo.set_editor_property('LayoutClass',cls(FOLDER + '/WBP_NPCLegacyQuestView.WBP_NPCLegacyQuestView_C'))
    cdo.set_editor_property('bApplyUITheme',False)
    finish(legacy)
    bp = asset('WBP_NPCTrade')
    cdo = u.get_default_object(bp.generated_class())
    for field,name in [('ShellViewClass','Shell'),('QuestViewClass','QuestView'),('ResearchViewClass','ResearchView'),('ResearchTrackClass','ResearchTrack'),('ResearchStageRowClass','ResearchStageRow'),('ListEntryClass','ListEntry'),('TextRowClass','TextRow'),('TradeItemClass','TradeItem'),('CraftViewClass','CraftView')]:
        cdo.set_editor_property(field,cls(FOLDER + '/WBP_NPC' + name + '.WBP_NPC' + name + '_C'))
    cdo.set_editor_property('bApplyUITheme',False)
    finish(bp)

def finish_trade_cards():
    name = 'BP_NPCTradeItemStyle'
    style = asset(name)
    if not style:
        factory = u.BlueprintFactory()
        factory.set_editor_property('ParentClass',cls('/Script/PADO.PDNPCButtonStyle'))
        style = u.AssetToolsHelpers.get_asset_tools().create_asset(name,FOLDER,u.Blueprint,factory)
        u.BlueprintEditorLibrary.compile_blueprint(style)
    u.get_default_object(style.generated_class()).set_editor_property('ButtonPadding',u.Margin(0))
    finish(style)
    bp = asset('WBP_NPCTradeItem')
    u.get_default_object(bp.generated_class()).set_editor_property('Style',style.generated_class())
    get(bp,'ItemPanel').set_padding(u.Margin(8,8,8,8))
    for name in ('ItemName','ItemPrice'):
        get(bp,name).set_auto_wrap_text(False)
        get(bp,name).set_editor_property('TextOverflowPolicy',u.TextOverflowPolicy.ELLIPSIS)
    finish(bp)
