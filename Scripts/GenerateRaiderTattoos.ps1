# 약탈자 잡몹 얼굴 문신 마스크 6종을 만든다(메타휴먼 표준 얼굴 UV 기준, 2048x2048 PNG, 흰색=문신).
# 사용: powershell -NoProfile -File Scripts\GenerateRaiderTattoos.ps1 [-Preview <얼굴 배치도 png>]
# - 출력: SourceArt\Raider\Tattoo\T_RaiderTattoo_0N_Mask.png (언리얼에 가져와 얼굴 재질 인스턴스의 문신 마스크로 쓴다)
# - 좌표는 1024 기준 얼굴 배치(눈 385/640,388 · 코 512,320~515 · 입 512,600 · 턱 512,740 · 이마 512,230)로 잡고 2배로 그린다.
# - 무늬는 새로 만든 것(특정 영화·게임 캐릭터의 무늬를 따라 하지 않음).
# - 가장자리는 1024로 그린 뒤 2048로 키워 부드럽게, 칠이 벗겨진 느낌은 무작위 점으로 덜어 낸다(시드 고정 → 매번 같은 결과).
param([string]$Preview = "")
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $PSScriptRoot
$outDir = Join-Path $root "SourceArt\Raider\Tattoo"
New-Item -ItemType Directory -Force $outDir | Out-Null

function New-Canvas { $b = New-Object Drawing.Bitmap 1024, 1024; $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'; $g.Clear([Drawing.Color]::Black); return @($b, $g) }
function Pen([float]$w) { $p = New-Object Drawing.Pen ([Drawing.Color]::White), $w; $p.StartCap = 'Round'; $p.EndCap = 'Round'; $p.LineJoin = 'Round'; return $p }
$white = [Drawing.Brushes]::White
function Pt([float]$x, [float]$y) { New-Object Drawing.PointF $x, $y }

function Wear($g, [int]$seed, [int]$count) {
    $r = New-Object Random $seed
    for ($i = 0; $i -lt $count; $i++) {
        $x = $r.Next(140, 884); $y = $r.Next(120, 820); $s = $r.Next(2, 7)
        $a = $r.Next(90, 220)
        $brush = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb($a, 0, 0, 0))
        $g.FillEllipse($brush, $x, $y, $s, $s); $brush.Dispose()
    }
}

function Save-Mask($bitmap, [string]$name) {
    $big = New-Object Drawing.Bitmap 2048, 2048
    $g2 = [Drawing.Graphics]::FromImage($big); $g2.InterpolationMode = 'HighQualityBicubic'
    $g2.DrawImage($bitmap, 0, 0, 2048, 2048); $g2.Dispose()
    $path = Join-Path $outDir "$name.png"
    $big.Save($path, [Drawing.Imaging.ImageFormat]::Png); $big.Dispose()
    return $path
}

$designs = @()

# 1 녹물 줄: 이마에서 두 눈을 지나 볼까지 내려오는 굵은 세로줄 2개 + 이마 가운데 짧은 줄
$c = New-Canvas; $g = $c[1]
$g.DrawLine((Pen 30), (Pt 385 190), (Pt 375 610)); $g.DrawLine((Pen 30), (Pt 640 190), (Pt 650 610)); $g.DrawLine((Pen 22), (Pt 512 175), (Pt 512 285))
Wear $g 11 900; $designs += ,@($c[0], "T_RaiderTattoo_01_Mask", "녹물 줄")

# 2 눈 띠: 두 눈을 가로지르는 거친 가로 띠
$c = New-Canvas; $g = $c[1]
$band = New-Object Drawing.Drawing2D.GraphicsPath
$band.AddPolygon(@((Pt 250 360), (Pt 330 335), (Pt 512 345), (Pt 700 333), (Pt 778 362), (Pt 770 425), (Pt 690 440), (Pt 512 428), (Pt 335 442), (Pt 256 420)))
$g.FillPath($white, $band)
Wear $g 22 1100; $designs += ,@($c[0], "T_RaiderTattoo_02_Mask", "눈 띠")

# 3 이마 표식: 이마의 원+세로선+짧은 가로선 2개, 눈 밑 광대를 따라 점선
$c = New-Canvas; $g = $c[1]
$g.DrawEllipse((Pen 16), 457, 175, 110, 110); $g.DrawLine((Pen 14), (Pt 512 160), (Pt 512 300)); $g.DrawLine((Pen 12), (Pt 470 230), (Pt 490 230)); $g.DrawLine((Pen 12), (Pt 534 230), (Pt 554 230))
foreach ($i in 0..5) { $g.FillEllipse($white, 300 + $i * 22, 470 + $i * 3, 13, 13); $g.FillEllipse($white, 711 - $i * 22, 470 + $i * 3, 13, 13) }
Wear $g 33 700; $designs += ,@($c[0], "T_RaiderTattoo_03_Mask", "이마 표식")

# 4 턱 화살: 턱 가운데에서 양쪽 턱선으로 이어지는 V자 겹줄
$c = New-Canvas; $g = $c[1]
foreach ($k in 0..2) { $y = 690 + $k * 32; $g.DrawLines((Pen 16), @((Pt (300 + $k * 20) ($y - 70)), (Pt 512 $y), (Pt (724 - $k * 20) ($y - 70)))) }
Wear $g 44 800; $designs += ,@($c[0], "T_RaiderTattoo_04_Mask", "턱 화살")

# 5 반쪽 얼굴: 얼굴 한쪽(이미지 왼쪽)을 거친 경계로 칠함, 눈·입 주변은 비움
$c = New-Canvas; $g = $c[1]
$half = New-Object Drawing.Drawing2D.GraphicsPath
$half.AddPolygon(@((Pt 512 170), (Pt 380 160), (Pt 250 230), (Pt 185 380), (Pt 200 560), (Pt 300 720), (Pt 430 790), (Pt 505 795), (Pt 520 700), (Pt 498 600), (Pt 515 470), (Pt 500 330)))
$g.FillPath($white, $half)
$black = [Drawing.Brushes]::Black
$g.FillEllipse($black, 335, 362, 100, 50); $g.FillEllipse($black, 430, 572, 90, 55)
Wear $g 55 1400; $designs += ,@($c[0], "T_RaiderTattoo_05_Mask", "반쪽 얼굴")

# 6 할퀸 자국: 한쪽 이마에서 눈을 지나 볼까지 내려가는 사선 3줄(끝이 가늘어짐, 입은 피함)
$c = New-Canvas; $g = $c[1]
foreach ($k in 0..2) {
    $dx = $k * 46
    $slash = New-Object Drawing.Drawing2D.GraphicsPath
    $slash.AddPolygon(@((Pt (690 + $dx) 180), (Pt (712 + $dx) 188), (Pt (500 + $dx) 545), (Pt (490 + $dx) 538)))
    $g.FillPath($white, $slash)
}
Wear $g 66 900; $designs += ,@($c[0], "T_RaiderTattoo_06_Mask", "할퀸 자국")

$saved = foreach ($d in $designs) { Save-Mask $d[0] $d[1] }
$saved | ForEach-Object { "saved $_" }

# 미리보기: 얼굴 배치도 위에 6종을 녹물색으로 겹친 3x2 장표
if ($Preview -and (Test-Path $Preview)) {
    $base = [Drawing.Image]::FromFile($Preview)
    $tile = 512; $sheet = New-Object Drawing.Bitmap ($tile * 3), ($tile * 2 + 40)
    $gs = [Drawing.Graphics]::FromImage($sheet); $gs.Clear([Drawing.Color]::FromArgb(30, 30, 30)); $gs.InterpolationMode = 'HighQualityBicubic'
    $font = New-Object Drawing.Font "Malgun Gothic", 16
    for ($i = 0; $i -lt $designs.Count; $i++) {
        $x = ($i % 3) * $tile; $y = [Math]::Floor($i / 3) * ($tile + 20)
        $gs.DrawImage($base, $x, $y, $tile, $tile)
        $m = $designs[$i][0]
        $tint = New-Object Drawing.Bitmap $tile, $tile
        for ($py = 0; $py -lt $tile; $py++) { for ($px = 0; $px -lt $tile; $px++) {
            $v = $m.GetPixel([int]($px * 2), [int]($py * 2)).R
            if ($v -gt 8) { $tint.SetPixel($px, $py, [Drawing.Color]::FromArgb([Math]::Min(230, $v), 150, 45, 20)) }
        } }
        $gs.DrawImage($tint, $x, $y); $tint.Dispose()
        $gs.DrawString(("{0}. {1}" -f ($i + 1), $designs[$i][2]), $font, [Drawing.Brushes]::White, $x + 8, $y + $tile - 30)
    }
    $out = Join-Path $outDir "RaiderTattoo_Preview.png"; $sheet.Save($out); "preview $out"
    $base.Dispose(); $sheet.Dispose()
}
foreach ($d in $designs) { $d[0].Dispose() }
