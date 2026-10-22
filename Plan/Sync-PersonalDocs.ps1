<#
.SYNOPSIS
  이전 문서 동기화 명령의 호환 진입점입니다.
.DESCRIPTION
  공통 규칙은 기획_PM의 원본에만 두고 담당별 과거 명세 본문을 재생성하지 않습니다.
  현재 CSV와 담당 작업문서의 공통 참조 링크는 Update-NextDev.ps1이 관리합니다.
  정리 전 생성기와 원문은 PM 로컬 Docs/기획_PM/정리전_2026-10-21에 보존했습니다.
#>
[CmdletBinding()]
param([string]$PlanRoot = '', [switch]$Check)

$ErrorActionPreference = 'Stop'
if (-not $PlanRoot) { $PlanRoot = $PSScriptRoot }
$PlanRoot = (Resolve-Path -LiteralPath $PlanRoot).Path
& (Join-Path $PlanRoot 'Update-NextDev.ps1') -PlanRoot $PlanRoot -Check:$Check
