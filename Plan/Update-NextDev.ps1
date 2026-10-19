<#
.SYNOPSIS
  다음 개발 문서를 갱신합니다.
  1) Docs/PADO_데이터.xlsx(대표님 원본)가 있으면 시트마다 Plan/데이터/<시트>.csv로 내보냅니다.
  2) 기획_PM/19_다음_개발_공통.md의 공통 장을 담당별 00_다음_개발_작업문서.md에 복사합니다.

.DESCRIPTION
  - 내보내지 않는 것: 이름이 '#'으로 시작하는 시트·열, '안내' 시트, Name이 '#'으로 시작하는 행, #상태가 '제외'인 행.
  - CSV는 UTF-8(BOM). 첫 열 Name이 언리얼 데이터테이블 행 이름입니다.
  - 엑셀 원본이 없는 사람(팀원)이 실행하면 2)만 합니다.
  - -Check: 파일을 바꾸지 않고 다른 곳만 알려 줍니다. 다르면 종료 코드 1.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File Plan\Update-NextDev.ps1
  powershell -ExecutionPolicy Bypass -File Plan\Update-NextDev.ps1 -Check
#>
[CmdletBinding()]
param([string]$PlanRoot = '', [string]$Workbook = '', [switch]$Check)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

if (-not $PlanRoot) { $PlanRoot = $PSScriptRoot }
$PlanRoot = (Resolve-Path $PlanRoot).Path
if (-not $Workbook) { $Workbook = Join-Path (Split-Path $PlanRoot -Parent) 'Docs/PADO_데이터.xlsx' }

$utf8Bom = New-Object System.Text.UTF8Encoding($true)
$utf8 = New-Object System.Text.UTF8Encoding($false)
$inv = [System.Globalization.CultureInfo]::InvariantCulture
$script:changed = 0

function Write-IfChanged([string]$Path, [string]$Text, [System.Text.Encoding]$Enc) {
    $old = $null
    if (Test-Path -LiteralPath $Path) { $old = [IO.File]::ReadAllText($Path) }
    if ($old -eq $Text) { Write-Host "같음    $Path"; return }
    $script:changed++
    if ($Check) { Write-Host "다름    $Path"; return }
    $dir = Split-Path $Path -Parent
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir | Out-Null }
    [IO.File]::WriteAllText($Path, $Text, $Enc)
    Write-Host "갱신    $Path"
}

# ---------------------------------------------------------------- 1) 엑셀 → CSV
function Get-ColIndex([string]$Ref) {
    $letters = ($Ref -replace '\d', '').ToUpperInvariant()
    $n = 0
    foreach ($ch in $letters.ToCharArray()) { $n = $n * 26 + ([int]$ch - 64) }
    return $n
}

function Read-Entry($Zip, [string]$Name) {
    $e = $Zip.GetEntry($Name)
    if (-not $e) { return $null }
    $sr = New-Object IO.StreamReader($e.Open(), $utf8)
    try { [xml]$x = $sr.ReadToEnd() } finally { $sr.Close() }
    return $x
}

function Get-InnerText($Node) {
    if ($null -eq $Node) { return '' }
    $sb = New-Object Text.StringBuilder
    foreach ($t in $Node.GetElementsByTagName('t')) { [void]$sb.Append($t.InnerText) }
    return $sb.ToString()
}

function Format-Number([string]$Raw) {
    $d = [double]::Parse($Raw, $inv)
    $r = [math]::Round($d, 9)
    if ($r -eq [math]::Floor($r) -and [math]::Abs($r) -lt 1e15) { return ([int64]$r).ToString($inv) }
    return $r.ToString('0.#########', $inv)
}

function ConvertTo-CsvField([string]$V) {
    if ($V -match '[",\r\n]') { return '"' + ($V -replace '"', '""') + '"' }
    return $V
}

function Export-Workbook([string]$Path, [string]$OutDir) {
    $zip = [IO.Compression.ZipFile]::OpenRead($Path)
    try {
        $wbx = Read-Entry $zip 'xl/workbook.xml'
        $rels = Read-Entry $zip 'xl/_rels/workbook.xml.rels'
        $ssx = Read-Entry $zip 'xl/sharedStrings.xml'
        $shared = @()
        if ($ssx) { foreach ($si in $ssx.sst.si) { $shared += (Get-InnerText $si) } }
        $target = @{}
        foreach ($r in $rels.Relationships.Relationship) { $target[$r.Id] = $r.Target }
        $written = @()
        foreach ($s in $wbx.workbook.sheets.sheet) {
            $name = $s.name
            if ($name.StartsWith('#') -or $name -eq '안내') { continue }
            $rid = $s.GetAttribute('id', 'http://schemas.openxmlformats.org/officeDocument/2006/relationships')
            $t = $target[$rid] -replace '^/?xl/', ''
            $sx = Read-Entry $zip ('xl/' + $t)
            $grid = @{}; $maxRow = 0
            foreach ($row in $sx.worksheet.sheetData.row) {
                $ri = [int]$row.r; if ($ri -gt $maxRow) { $maxRow = $ri }
                foreach ($c in $row.c) {
                    $ci = Get-ColIndex $c.r
                    $type = $c.GetAttribute('t')
                    $v = ''
                    if ($type -eq 's') { $v = $shared[[int]$c.v] }
                    elseif ($type -eq 'inlineStr') { $v = Get-InnerText $c.is }
                    elseif ($type -eq 'b') { $v = $(if ($c.v -eq '1') { 'True' } else { 'False' }) }
                    elseif ($type -eq 'str' -or $type -eq 'e') { $v = [string]$c.v }
                    elseif ($c.v -ne $null -and [string]$c.v -ne '') { $v = Format-Number ([string]$c.v) }
                    $grid["$ri,$ci"] = $v
                }
            }
            # 머리글: A1부터 빈칸 전까지
            $cols = @(); $ci = 1
            while ($grid.ContainsKey("1,$ci") -and $grid["1,$ci"] -ne '') { $cols += , @($ci, $grid["1,$ci"]); $ci++ }
            $statusCol = ($cols | Where-Object { $_[1] -eq '#상태' } | Select-Object -First 1)
            $keep = @($cols | Where-Object { -not $_[1].StartsWith('#') })
            $lines = New-Object Collections.Generic.List[string]
            $lines.Add((($keep | ForEach-Object { ConvertTo-CsvField $_[1] }) -join ','))
            $count = 0
            for ($r = 2; $r -le $maxRow; $r++) {
                $key = $grid["$r,1"]
                if (-not $key -or $key.StartsWith('#')) { continue }
                if ($statusCol -and $grid["$r,$($statusCol[0])"] -eq '제외') { continue }
                $vals = $keep | ForEach-Object { $x = $grid["$r,$($_[0])"]; if ($null -eq $x) { '' } else { ConvertTo-CsvField $x } }
                $lines.Add(($vals -join ','))
                $count++
            }
            if ($count -eq 0) { Write-Host "건너뜀  $name (내보낼 행 없음)"; continue }
            $text = ($lines -join "`n") + "`n"
            Write-IfChanged (Join-Path $OutDir "$name.csv") $text $utf8Bom
            $written += "$name.csv"
            Write-Host ("        {0}: {1}행" -f $name, $count)
        }
        foreach ($f in Get-ChildItem -LiteralPath $OutDir -Filter '*.csv' -ErrorAction SilentlyContinue) {
            if ($written -notcontains $f.Name) { Write-Host "남은 파일(원본에 없음, 직접 지우세요) $($f.FullName)" }
        }
    } finally { $zip.Dispose() }
}

$dataDir = Join-Path $PlanRoot '데이터'
if (Test-Path -LiteralPath $Workbook) {
    Write-Host "데이터 내보내기: $Workbook"
    Export-Workbook $Workbook $dataDir
} else {
    Write-Host "엑셀 원본이 없어 데이터 내보내기는 건너뜁니다 ($Workbook)"
}

# ---------------------------------------------------------------- 2) 공통 장 복사
$startMark = '<!-- 공통장:시작 (기획_PM/19_다음_개발_공통.md에서 자동 복사. 여기서 고치지 마세요) -->'
$endMark = '<!-- 공통장:끝 -->'
$commonPath = Join-Path $PlanRoot '기획_PM/19_다음_개발_공통.md'
if (-not (Test-Path -LiteralPath $commonPath)) { Write-Host "공통 장 원본이 없어 복사를 건너뜁니다 ($commonPath)"; $roles = @() } else {
$common = [IO.File]::ReadAllText($commonPath).Replace("`r`n", "`n")
$i = $common.IndexOf('<!-- 공통장:시작')
$j = $common.IndexOf($endMark)
if ($i -lt 0 -or $j -lt 0) { throw "공통 장 표시가 없습니다: $commonPath" }
$i = $common.IndexOf("`n", $i) + 1
$body = $common.Substring($i, $j - $i).Trim("`n")
$roles = @('네트워크_코어', 'UI_클라이언트_시스템', '플레이어_전투', 'AI_프로그래머', '레벨디자이너')
foreach ($role in $roles) {
    $doc = Join-Path $PlanRoot "$role/00_다음_개발_작업문서.md"
    if (-not (Test-Path -LiteralPath $doc)) { Write-Host "없음    $doc"; continue }
    $raw = [IO.File]::ReadAllText($doc)
    $crlf = $raw.Contains("`r`n")
    $t = $raw.Replace("`r`n", "`n")
    $a = $t.IndexOf('<!-- 공통장:시작'); $b = $t.IndexOf($endMark)
    if ($a -lt 0 -or $b -lt 0) { Write-Host "표시 없음 $doc"; continue }
    $new = $t.Substring(0, $a) + $startMark + "`n" + $body + "`n" + $t.Substring($b)
    if ($crlf) { $new = $new.Replace("`n", "`r`n") }
    Write-IfChanged $doc $new $utf8
}
}

if ($Check) {
    if ($script:changed -gt 0) { Write-Host "확인: $($script:changed)개가 원본과 다릅니다."; exit 1 }
    Write-Host '확인: 모두 원본과 같습니다.'
} else {
    Write-Host "완료: $($script:changed)개 갱신."
}
