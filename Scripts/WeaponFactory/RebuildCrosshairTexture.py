# 배율 조준경 십자선 텍스처 T_PD_Crosshair를 선명하게 다시 만든다(정조준 §11 후속, 2026-11-30).
# 에디터(PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/RebuildCrosshairTexture.py"
# - 256px → 1024px, 가는 선을 조금 굵게(판 대비 약 0.6%)·불투명하게, 바깥 굵은 선 판 대비 약 1.4%, 가운데 빨간 점(반지름 약 1.8%).
# - 압축 없음(UserInterface2D)·밉맵 없음·UI 텍스처 그룹: 일반 압축(DXT)과 밉맵이 가는 선을 뭉개 흐리게 보였다.
# - 같은 경로에 덮어쓴다(재질 M_PD_Crosshair·판 SM_PD_CrosshairQuad는 그대로).
import unreal as u, struct, zlib, os
D = "/Game/PADO/Item/Sight"; CT = D + "/T_PD_Crosshair"
eal = u.EditorAssetLibrary; at = u.AssetToolsHelpers.get_asset_tools()
N = 1024; c = N / 2.0
THIN = 3.2      # 가는 선 반폭(px)
THICK = 7.0     # 바깥 굵은 선 반폭(px)
DOT = 18.0      # 가운데 점 반지름(px)
GAP = 36.0      # 점 주변 비움 반지름(px)
OUTER = N * 0.48; THICK_FROM = N * 0.27
rows = bytearray()
for y in range(N):
    rows.append(0)
    for x in range(N):
        dx, dy = abs(x + 0.5 - c), abs(y + 0.5 - c); r = (dx * dx + dy * dy) ** 0.5
        px = (0, 0, 0, 0)
        if r < DOT:
            a = 255 if r < DOT - 1.0 else int(255 * (DOT - r))            # 점 가장자리 1px 부드럽게
            px = (255, 20, 20, a)
        elif r > GAP and r < OUTER:
            along = max(dx, dy)
            half = THICK if along > THICK_FROM else THIN
            d = dy if dx > dy else dx                                         # 선 중심에서의 거리
            if d < half + 1.0:
                a = 255 if d < half else int(255 * (half + 1.0 - d))          # 선 가장자리 1px 부드럽게
                px = (5, 5, 5, a)
        rows += bytes(px)
ch = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) + ch(b"IDAT", zlib.compress(bytes(rows), 6)) + ch(b"IEND", b"")
tmp = os.path.join(u.Paths.project_saved_dir(), "WFIcon", "T_PD_Crosshair.png").replace("\\", "/"); os.makedirs(os.path.dirname(tmp), exist_ok=True); open(tmp, "wb").write(png)
task = u.AssetImportTask(); task.filename = tmp; task.destination_path = D; task.destination_name = "T_PD_Crosshair"; task.automated = True; task.replace_existing = True
at.import_asset_tasks([task])
t = u.load_asset(CT)
t.set_editor_property("compression_settings", u.TextureCompressionSettings.TC_EDITOR_ICON)
t.set_editor_property("mip_gen_settings", u.TextureMipGenSettings.TMGS_NO_MIPMAPS)
t.set_editor_property("lod_group", u.TextureGroup.TEXTUREGROUP_UI)
eal.save_loaded_asset(t, False)
u.log("[Crosshair] %s %dx%d comp %s mips %s" % (CT, t.blueprint_get_size_x(), t.blueprint_get_size_y(), t.get_editor_property("compression_settings"), t.get_editor_property("mip_gen_settings")))
