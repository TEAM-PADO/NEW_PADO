# 데이터

갱신일: 2026-10-18. **다음 개발 범위의 콘텐츠 값(아이템·적·보스·의뢰·연구·배치량·NPC)입니다.** 담당 작업문서는 규칙과 흐름을 설명하고, 목록 값은 이 폴더의 CSV를 봅니다.

- **직접 고치지 않습니다.** 원본은 기획 PM의 엑셀(`PADO_데이터.xlsx`, 비공개)이고, `Plan/Update-NextDev.ps1`이 시트마다 이 폴더로 내보냅니다. 값이 이상하면 PM에게 알려 주세요.
- 각 CSV는 PM이 **확정** 또는 **시험값**으로 표시한 행만 담습니다. 시험값은 첫 플레이로 조정합니다. 파일별 상태는 아래 표의 "상태" 열을 봅니다.
- UTF-8(BOM). 첫 열 `Name`이 언리얼 데이터테이블 행 이름입니다. 열 이름은 행 구조체(`FTableRowBase`) 속성 이름으로 그대로 쓸 수 있게 영문입니다. 구조체를 만든 뒤 CSV를 가져오기(Reimport)하면 됩니다.
- 다른 표의 아이템은 `Items.csv`의 `Name`으로 가리킵니다. 목록은 `행이름:수량;행이름:수량`입니다. 실제 게임 안의 ID는 `ItemId` 열의 게임플레이 태그(`Item.Id.*`)입니다.
- 단위: 시간 초, 거리 m, 무게 kg, 비율은 소수(0.03 = 3%).

## 파일

| 파일 | 행 | 내용 | 상태 |
|---|---:|---|---|
| `Items.csv` | 37 | 아이템. 분류·스택·무게·가격·해금 설명·레시피·담당 NPC·획득처 | 가격·레시피 확정, 재료·소모품 무게와 스택은 시험값 |
| `Weapons.csv` | 4 | 총기 피해·산탄 수·발사 방식·간격·탄창·재장전·머리 배율 | 확정 |
| `Ammo.csv` | 8 | 탄약 규격·등급·피해 배율·관통력 | 시험값 |
| `Gear.csv` | 6 | 조끼·헬멧 방어 등급과 보호 부위, 가방 칸·무게 | 시험값 |
| `Consumables.csv` | 2 | 회복품, 수류탄 | 확정 |
| `Enemies.csv` | 5 | 주민 4종·근접 몬스터의 체력·피해·준비·간격·배치 수·방어구·관통력 | 시험값 |
| `EnemyLoot.csv` | 18 | 주민·몬스터 처치 전리품 확률·수량 | 시험값 |
| `Boss.csv` | 4 | 시작 인원별 보스 체력·보상 수와 공통 행동 값 | 확정 |
| `BossAttacks.csv` | 3 | 보스 공격 조건·범위·예고·피해·관통력·회복·재사용 | 시험값 |
| `BossRandomBundles.csv` | 6 | 보스 랜덤 묶음 후보 | 확정 |
| `Quests.csv` | 8 | 의뢰: 담당 NPC·선행·제출 재료·보상·해금·대사 초안 | 확정(대사는 초안) |
| `Research.csv` | 8 | 연구 성장 8항목 × 5단계 누적 효과 | 확정 |
| `ResearchCost.csv` | 5 | 단계별 하급 코어 비용 | 확정 |
| `Placement.csv` | 32 | 구역별 재료 1인 회수 목표와 시작 인원 1~4명 상자 배치량 | 시험값 |
| `NPCs.csv` | 3 | 캠프 NPC 역할·이름(임시)·서비스·맡는 의뢰 | 시험값 |

## 열 설명

**Items.csv**

| 열 | 뜻 |
|---|---|
| `ItemId` | 게임플레이 태그 |
| `Category` | Weapon, Ammo, Armor(조끼), Helmet, Backpack, Consumable, Material, Core, Trophy |
| `MaxStackSize` | 한 칸에 쌓는 최대 수. 장비는 1 |
| `Weight` | 개당 무게 |
| `Buyable`, `BuyPrice` | 보급상인에게 살 수 있는지와 구매가. 탄약은 발당 |
| `SellPrice` | 보급상인 매입가. 구매 가능 품목은 구매가의 50% |
| `SupplySellPrice` | 출격 보급으로 받은 분량의 매입가. `-1`은 보급 대상이 아님 |
| `Unlock` | 제작·구매가 열리는 조건(설명). 실제 해금 목록은 `Quests.csv`의 `Unlocks` |
| `CraftRecipe`, `CraftYield` | 제작 재료와 1회 생산량. 제작은 즉시·수수료 없음 |
| `ServiceNPC` | 제작 담당: Blacksmith(대장장이), CoreSpecialist(코어 전문가). 제작법이 없는 구매 품목(회복품)은 Supplier. 구매·판매는 `Buyable`인 품목 모두 보급상인 |

**Weapons.csv:** `BaseDamage`는 산탄 1개 기준, `FireMode`는 Semi(한 입력 한 발)·Auto(누르는 동안 연사), `HeadMultiplier`는 주민·몬스터·아군에게 적용하고 보스에는 적용하지 않습니다. 피해 = `BaseDamage × 탄약 DamageMultiplier × 부위 배율 × (1 + 연구 성장 총기 피해)`, 그다음 방어구 공식 `÷ 2^(방어 등급 − 관통력)`(0 이하면 그대로)을 적용합니다. 샷건은 산탄마다 따로 계산합니다.

**Ammo.csv:** `Penetration`은 관통력입니다. 일반탄 0·고급탄 1, 스나이퍼는 일반 1·고급 2입니다.

**Gear.csv:** `ArmorGrade`는 방어 등급, `ProtectedPart`는 보호 부위(Torso = 몸통, Head = 머리·얼굴)입니다. 보호 부위 밖(팔다리 등) 명중에는 방어를 적용하지 않습니다. 보스 공격·수류탄 폭발은 조끼 등급으로 계산하고, 낙하 피해에는 적용하지 않습니다.

**Consumables.csv:** `UseTime`은 회복품 사용 시간, 수류탄 투척 준비 시간입니다. 수류탄 피해는 `FullDamageRadius` 안에서 `CenterDamage`, 그 밖에서 `MaxRadius`까지 `EdgeDamage`로 선형 감소합니다. `FuseTime`은 실제 투척 순간부터 셉니다.

**Enemies.csv:** `ShotDamage`는 한 번 공격 피해(몬스터는 할퀴기), `AimTime`은 사격 준비(몬스터는 예고), `FireInterval`은 발사 간격(몬스터는 재사용), `PlacementCount`는 한 판 배치 수(참가 인원과 무관, 몬스터는 시작 대기 수), `GroupSize`는 한 지점에 함께 두는 수, `VestGrade`·`HelmetGrade`는 방어구, `Penetration`은 공격 관통력입니다. 주민 방어구는 전리품으로 떨어지지 않습니다.

**EnemyLoot.csv:** 행마다 독립 확률입니다. 한 시체에서 여러 항목이 나올 수 있습니다. 상자에 둔 필수 재료를 대신하지 않습니다.

**Boss.csv:** 레이드 시작 인원으로 행을 고릅니다. 하급 코어·조각상·랜덤 묶음은 사망 위치의 공용 전리품 하나에 함께 넣습니다. `HiddenThreshold`는 돌진을 고르는 가림 시간, `MemoryTime`은 마지막 목격 위치 기억, `ReturnAfterNoPlayers`는 활동 플레이어가 구역에 없을 때 복귀까지의 시간입니다.

**BossAttacks.csv:** `Condition`은 공격을 고르는 조건, `TelegraphTime`은 예고, `FlightTime`은 도약 비행, `Penetration`은 관통력(조끼 등급으로 계산), `DestroysBuildings`는 지정 건물 파괴 여부(연구)입니다.

**BossRandomBundles.csv:** 묶음 하나를 `Weight` 비율로 고릅니다.

**Quests.csv:** `Prerequisite`가 비면 선행 없음, `A|B`는 둘 중 하나를 끝내면 됩니다. `Unlocks`는 끝내면 제작(대장장이)과 구매(보급상인)가 함께 열리는 품목이며, `Research`는 연구 성장, `Region_Next`는 다음 지역입니다. `AutoAccept`가 True면 지역 첫 출격 때 자동 수락. `AcceptLine`·`CompleteLine`은 대사 초안입니다.

**Research.csv / ResearchCost.csv:** `Value1~5`는 그 단계까지의 누적 효과입니다. `Mode`가 Add면 고정값을 더하고, Percent면 비율(0.03 = 3%)입니다. 단계별 비용은 `ResearchCost.csv`의 `CoreCost`(하급 코어, 누적 9개로 한 항목 완성).

**Placement.csv:** `GoalPerPlayer`는 한 번의 성공 회수에 필요한 1인 목표, `Count1P~4P`는 시작 인원별 그 구역 상자 총량 `올림(1인 목표 × 1.5 × 인원)`입니다. 매 레이드 같은 기준으로 초기화합니다.

**NPCs.csv:** `Role`은 코드의 NPC 역할, `Services`는 제공 서비스(Craft·Buy·Sell·CoreCraft·Research), `Quests`는 맡는 의뢰입니다. 이름은 임시입니다.

## 태그

이미 등록된 태그는 그대로 썼습니다: `Item.Id.Weapon.Pistol`, `Item.Id.Weapon.SniperRifle`, `Item.Id.Ammo.Rifle.Basic`, `Item.Id.Ammo.Rifle.Advanced`, `Item.Id.Ammo.Sniper.Basic`, `Item.Id.Consumable.Heal`, `Item.Id.Equipment.Vest.Basic`, `Item.Id.Equipment.Backpack.Basic`, `Item.Id.Equipment.Helmet.Basic`, `Item.Caliber.Rifle`, `Item.Caliber.Sniper`. 나머지는 새로 등록합니다.

- 라이플은 `Item.Id.Weapon.AssaultRifle`을 썼습니다. 설정 파일의 `Item.Id.Weapon.AssaultRifle1`과 하나로 정리해야 합니다.
- 임시 재료 `Item.Id.Material.Common`·`Rare`는 새 재료 11종에 자동으로 대응하지 않습니다.
- 의뢰 ID(`Quest.Id.*`)는 제안 이름입니다.
