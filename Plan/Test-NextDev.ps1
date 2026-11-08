<#
.SYNOPSIS
  다음 개발 CSV의 참조·수량·경제식과 작업문서의 로컬 링크를 읽기 전용으로 검사합니다.
  원본 동기화 검사는 Update-NextDev.ps1 -Check를 별도로 실행합니다.
#>
[CmdletBinding()]
param([string]$PlanRoot = '')

$ErrorActionPreference = 'Stop'
if (-not $PlanRoot) { $PlanRoot = $PSScriptRoot }
$PlanRoot = (Resolve-Path -LiteralPath $PlanRoot).Path
$script:issues = [Collections.Generic.List[string]]::new()
$tables = @{}
function Assert-Data([bool]$Condition, [string]$Message) {
    if (-not $Condition) { $script:issues.Add($Message) }
}
foreach ($file in Get-ChildItem -LiteralPath (Join-Path $PlanRoot '데이터') -Filter '*.csv') {
    $rows = @(Import-Csv -LiteralPath $file.FullName -Encoding UTF8)
    $tables[$file.BaseName] = $rows
    $names = @{}
    foreach ($row in $rows) {
        Assert-Data ([bool]$row.Name) "$($file.Name): 빈 Name"
        Assert-Data (-not $names.ContainsKey($row.Name)) "$($file.Name): 중복 Name $($row.Name)"
        $names[$row.Name] = $true
    }
}
foreach ($name in @('Items','Weapons','Ammo','Gear','Consumables','Enemies','EnemyLoot','Boss','BossAttacks','BossRandomBundles','Quests','Research','ResearchCost','Placement','NPCs')) {
    if (-not $tables.ContainsKey($name)) { throw "필수 CSV 없음: $name" }
}
$items = @{}; foreach ($row in $tables.Items) { $items[$row.Name] = $row }
$quests = @{}; foreach ($row in $tables.Quests) { $quests[$row.Name] = $row }
$enemies = @{}; foreach ($row in $tables.Enemies) { $enemies[$row.Name] = $row }
$roles = @($tables.NPCs | ForEach-Object { $_.Role })

function Read-ItemCounts([string]$Value, [string]$Context) {
    foreach ($token in @($Value -split ';' | Where-Object { $_ })) {
        if ($token -notmatch '^([^:;]+):([1-9][0-9]*)$') {
            Assert-Data $false "${Context}: 수량 형식 오류 $token"
            continue
        }
        $key = $Matches[1]; $count = [int]$Matches[2]
        Assert-Data ($items.ContainsKey($key)) "${Context}: 아이템 없음 $key"
        if ($items.ContainsKey($key)) { [pscustomobject]@{ Item = $key; Count = $count } }
    }
}
$itemIds = @{}
foreach ($row in $tables.Items) {
    Assert-Data (-not $itemIds.ContainsKey($row.ItemId)) "Items: 중복 ItemId $($row.ItemId)"
    $itemIds[$row.ItemId] = $true
    $recipe = @(Read-ItemCounts $row.CraftRecipe "$($row.Name).CraftRecipe")
    $zeroSellPriceItem = $row.Name -in @('Weapon_Pistol', 'Ammo_Pistol_Basic')
    if ($zeroSellPriceItem) {
        Assert-Data ([decimal]$row.SellPrice -eq 0) "$($row.Name): 획득 경로와 관계없이 판매가 0이어야 함"
    }
    if ($row.Buyable -eq 'True') {
        if (-not $zeroSellPriceItem) {
            Assert-Data ([decimal]$row.SellPrice -ge 0 -and [decimal]$row.SellPrice -le [decimal]$row.BuyPrice / 2) "$($row.Name): 판매가가 구매가의 50% 초과 또는 음수"
        }
        if ($recipe.Count) {
            $cost = [decimal]0
            foreach ($part in $recipe) { $cost += [decimal]$items[$part.Item].SellPrice * $part.Count }
            Assert-Data ($cost -le [decimal]$row.BuyPrice * [int]$row.CraftYield / 2) "$($row.Name): 제작 재료 매입가 합이 생산량 구매가의 50% 초과"
            Assert-Data ([decimal]$row.SellPrice * [int]$row.CraftYield -le $cost) "$($row.Name): 완제품 판매가 합이 제작 재료 매입가 합 초과"
        }
    }
}
foreach ($table in @('Weapons','Ammo','Gear','Consumables')) {
    foreach ($row in $tables[$table]) {
        Assert-Data ($itemIds.ContainsKey($row.ItemId)) "${table}: ItemId 없음 $($row.ItemId)"
    }
}
function Get-PrerequisiteReferences([string]$Expression) {
    foreach ($token in @($Expression -split '[|&]' | Where-Object { $_ })) {
        ($token -split ':', 2)[0]
    }
}
$questIds = @{}
$regionConfig = Join-Path (Split-Path $PlanRoot -Parent) 'Config/DefaultGame.ini'
$knownRegions = @([regex]::Matches([IO.File]::ReadAllText($regionConfig), 'RegionId="([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
$objectiveTypes = @('Submit','Visit','Extract','VisitAndExtract','KillBoss')
$questColumns = @('Title','RegionId','DisplayOrder','ObjectiveType','ObjectiveTargets','ObjectiveCount','SameRaid','PersistOnFailure','RewardMoney','GoalUnlockRegions','AllowPriorCompletion','AutoAccept')
foreach ($column in $questColumns) {
    Assert-Data ($tables.Quests.Count -gt 0 -and $tables.Quests[0].PSObject.Properties.Name -contains $column) "Quests: 필수 열 없음 $column"
}
$questDisplayOrders = @{}
foreach ($row in $tables.Quests) {
    Assert-Data ([bool]$row.QuestId -and -not $questIds.ContainsKey($row.QuestId)) "Quests: 빈/중복 QuestId $($row.QuestId)"
    if ($row.QuestId) { $questIds[$row.QuestId] = $true }
    $null = @(Read-ItemCounts $row.Materials "$($row.Name).Materials")
    $null = @(Read-ItemCounts $row.Rewards "$($row.Name).Rewards")
    Assert-Data ($roles -contains $row.NPC) "$($row.Name): NPC 역할 없음 $($row.NPC)"
    if ($row.Prerequisite) {
        Assert-Data ($row.Prerequisite -cmatch '^[A-Za-z_][A-Za-z0-9_]*(?::(?:Accepted|Completed|GoalCompleted))?(?:[|&][A-Za-z_][A-Za-z0-9_]*(?::(?:Accepted|Completed|GoalCompleted))?)*$') "$($row.Name): 선행 조건 문법 오류 $($row.Prerequisite)"
    }
    foreach ($key in @(Get-PrerequisiteReferences $row.Prerequisite)) {
        Assert-Data ($quests.ContainsKey($key)) "$($row.Name): 선행 의뢰 없음 $key"
    }
    foreach ($key in @($row.Unlocks -split ';' | Where-Object { $_ })) {
        Assert-Data ($items.ContainsKey($key) -or $key -eq 'Research' -or $knownRegions -contains $key) "$($row.Name): 해금 대상 없음 $key"
    }
    Assert-Data ([bool]$row.Title) "$($row.Name): 의뢰 제목 없음"
    Assert-Data ($knownRegions -contains $row.RegionId) "$($row.Name): 지역 없음 $($row.RegionId)"
    Assert-Data ($row.AutoAccept -ceq 'False') "$($row.Name): 모든 의뢰는 NPC 직접 수락이어야 함"
    Assert-Data ($objectiveTypes -contains $row.ObjectiveType) "$($row.Name): 목표 종류 오류 $($row.ObjectiveType)"
    Assert-Data ($row.RewardMoney -cmatch '^(0|[1-9][0-9]*)$') "$($row.Name): 재화 보상 오류"
    Assert-Data ($row.DisplayOrder -cmatch '^[1-9][0-9]*$') "$($row.Name): 표시 순서 오류"
    $displayKey = "$($row.RegionId)/$($row.DisplayOrder)"
    Assert-Data (-not $questDisplayOrders.ContainsKey($displayKey)) "$($row.Name): 지역별 표시 순서 중복 $displayKey"
    $questDisplayOrders[$displayKey] = $true
    foreach ($column in @('SameRaid','PersistOnFailure','AllowPriorCompletion')) {
        Assert-Data ($row.$column -cin @('True','False')) "$($row.Name): $column 불리언 오류"
    }
    if ($row.ObjectiveType -eq 'Submit') {
        Assert-Data ([bool]$row.Materials -and -not $row.ObjectiveTargets -and $row.ObjectiveCount -ceq '0') "$($row.Name): 제출 목표 형식 오류"
        Assert-Data ($row.SameRaid -ceq 'False' -and $row.PersistOnFailure -ceq 'False') "$($row.Name): 제출 목표는 현재 재고로 검사해야 함"
    } else {
        Assert-Data (-not $row.Materials -and $row.ObjectiveCount -cmatch '^[1-9][0-9]*$') "$($row.Name): 현장 목표 수량·재료 형식 오류"
        Assert-Data ($row.ObjectiveTargets -cmatch '^[A-Za-z_][A-Za-z0-9_]*(?:\|[A-Za-z_][A-Za-z0-9_]*)*(?:;[A-Za-z_][A-Za-z0-9_]*(?:\|[A-Za-z_][A-Za-z0-9_]*)*)*$') "$($row.Name): 목표 대상 AND/OR 형식 오류"
    }
    if ($row.ObjectiveType -in @('Extract','VisitAndExtract')) {
        Assert-Data ($row.SameRaid -ceq 'True' -and $row.PersistOnFailure -ceq 'False') "$($row.Name): 탐색·탈출은 같은 레이드에서 확정해야 함"
    }
    if ($row.ObjectiveType -eq 'Extract') {
        Assert-Data ($row.ObjectiveTargets -ceq $row.RegionId) "$($row.Name): 탈출 목표 지역 불일치"
    }
    if ($row.ObjectiveType -in @('Visit','KillBoss')) {
        Assert-Data ($row.PersistOnFailure -ceq 'True') "$($row.Name): 확인된 조사·처치 기록은 보존해야 함"
    }
    if ($row.AllowPriorCompletion -ceq 'True') {
        Assert-Data ($row.ObjectiveType -eq 'KillBoss') "$($row.Name): 선행 기록 반영은 보스 처치에만 허용"
    }
    foreach ($key in @($row.GoalUnlockRegions -split ';' | Where-Object { $_ })) {
        Assert-Data ($knownRegions -contains $key) "$($row.Name): 목표 확정 해금 지역 없음 $key"
    }
}
# '&'를 먼저 묶고 각 AND 묶음을 '|'로 선택합니다. 괄호는 지원하지 않습니다.
function Test-Prerequisite([string]$Expression, [hashtable]$Completed, [hashtable]$Accepted = @{}, [hashtable]$GoalCompleted = @{}) {
    if (-not $Expression) { return $true }
    foreach ($group in ($Expression -split '\|')) {
        $all = $true
        foreach ($token in ($group -split '&')) {
            $parts = $token -split ':', 2
            $key = $parts[0]
            $state = if ($parts.Count -eq 2) { $parts[1] } else { 'Completed' }
            # 완료 이력도 수락 이력을 충족합니다. 수락만으로 완료 조건을 충족하지는 않습니다.
            $satisfied = $Completed.ContainsKey($key)
            if ($state -ceq 'Accepted') { $satisfied = $satisfied -or $Accepted.ContainsKey($key) }
            elseif ($state -ceq 'GoalCompleted') { $satisfied = $satisfied -or $GoalCompleted.ContainsKey($key) }
            elseif ($state -cne 'Completed') { $satisfied = $false }
            if (-not $satisfied) { $all = $false; break }
        }
        if ($all) { return $true }
    }
    return $false
}
# 목표 확정과 수락 이력은 후속 의뢰를 여는 서로 다른 상태입니다.
Assert-Data (-not (Test-Prerequisite 'Goal:GoalCompleted' @{} @{ Goal = $true })) '목표 확정 선행이 수락 이력만으로 충족됨'
Assert-Data (Test-Prerequisite 'Goal:GoalCompleted' @{} @{} @{ Goal = $true }) '목표 확정 이력으로 선행을 충족하지 못함'
Assert-Data (Test-Prerequisite 'Goal:GoalCompleted' @{ Goal = $true }) '보상 완료 이력이 목표 확정 선행을 충족하지 못함'
# OR 우회 경로가 있어도 모든 선행 간선의 순환/자기 참조를 거절합니다.
$script:questVisit = @{}
function Visit-Quest([string]$Key) {
    if ($script:questVisit[$Key] -eq 1) { Assert-Data $false "$Key : 선행 순환"; return }
    if ($script:questVisit[$Key] -eq 2) { return }
    $script:questVisit[$Key] = 1
    foreach ($parent in @(Get-PrerequisiteReferences $quests[$Key].Prerequisite)) {
        if ($quests.ContainsKey($parent)) { Visit-Quest $parent }
    }
    $script:questVisit[$Key] = 2
}
foreach ($key in $quests.Keys) { Visit-Quest $key }
# AND/OR 선행을 실제로 충족하면서 모든 의뢰에 도달 가능한지 검사합니다.
$reachable = @{}
do {
    $before = $reachable.Count
    foreach ($row in $tables.Quests) {
        # 구조적 도달성 검사: 도달한 의뢰는 수락/완료 가능하다고 보고 다음 조건을 검사합니다.
        if (Test-Prerequisite $row.Prerequisite $reachable $reachable $reachable) {
            $reachable[$row.Name] = $true
        }
    }
} while ($reachable.Count -gt $before)
foreach ($row in $tables.Quests) { Assert-Data ($reachable.ContainsKey($row.Name)) "$($row.Name): 선행 조건으로 도달 불가" }
$assigned = @{}
foreach ($row in $tables.NPCs) {
    foreach ($key in @($row.Quests -split ';' | Where-Object { $_ })) {
        Assert-Data ($quests.ContainsKey($key) -and $quests[$key].NPC -eq $row.Role) "$($row.Name): 의뢰 담당 불일치 $key"
        Assert-Data (-not $assigned.ContainsKey($key)) "$key 의뢰가 NPC 목록에 중복 등록됨"
        $assigned[$key] = $true
    }
}
foreach ($row in $tables.Quests) { Assert-Data ($assigned.ContainsKey($row.Name)) "$($row.Name): NPC 목록에 없음" }
foreach ($row in $tables.EnemyLoot) {
    Assert-Data ($enemies.ContainsKey($row.Enemy)) "$($row.Name): 적 없음 $($row.Enemy)"
    Assert-Data ($items.ContainsKey($row.Item)) "$($row.Name): 아이템 없음 $($row.Item)"
    Assert-Data ([decimal]$row.Chance -ge 0 -and [decimal]$row.Chance -le 1) "$($row.Name): 확률 범위 오류"
    Assert-Data ([int]$row.MinCount -gt 0 -and [int]$row.MaxCount -ge [int]$row.MinCount) "$($row.Name): 전리품 수량 범위 오류"
}
foreach ($row in $tables.BossRandomBundles) {
    Assert-Data ($items.ContainsKey($row.Item)) "$($row.Name): 아이템 없음 $($row.Item)"
}
foreach ($row in $tables.Placement) {
    Assert-Data ($items.ContainsKey($row.Item)) "$($row.Name): 아이템 없음 $($row.Item)"
    foreach ($n in 1..4) {
        Assert-Data ([int]$row."Count$($n)P" -eq [math]::Ceiling([decimal]$row.GoalPerPlayer * 1.5 * $n)) "$($row.Name): Count$($n)P 배치량 식 불일치"
    }
}
$docs = @((Join-Path $PlanRoot 'README.md'), (Join-Path $PlanRoot '데이터/README.md'),
    (Join-Path $PlanRoot '기획_PM/15_다음_개발범위.md'), (Join-Path $PlanRoot '기획_PM/19_다음_개발_공통.md'))
$docs += @(Get-ChildItem -LiteralPath $PlanRoot -Directory | ForEach-Object {
    $p = Join-Path $_.FullName '00_다음_개발_작업문서.md'
    if (Test-Path -LiteralPath $p) { $p }
})
foreach ($doc in $docs) {
    foreach ($match in [regex]::Matches([IO.File]::ReadAllText($doc), '(?<!!)\[[^\]]*\]\(([^\r\n]+?)\)')) {
        $target = $match.Groups[1].Value
        if ($target -match '^(https?:|#)') { continue }
        $target = ($target -split '#', 2)[0]
        Assert-Data (Test-Path -LiteralPath (Join-Path (Split-Path $doc -Parent) $target)) "${doc}: 링크 대상 없음 $target"
    }
}
if ($script:issues.Count) {
    $script:issues | ForEach-Object { Write-Host "오류: $_" }
    Write-Host "실패: $($script:issues.Count)건"
    exit 1
}
Write-Host "통과: CSV $($tables.Count)개, 아이템 $($items.Count)종, 의뢰 $($quests.Count)개, 문서 $($docs.Count)개. 참조·수량·경제식·선행 조건·파일 링크 검사."
