# 데이터

갱신일: 2026-10-19. **다음 개발 범위의 콘텐츠 값(아이템·적·보스·의뢰·연구·배치량·NPC)입니다.** 담당 작업문서는 규칙과 흐름을 설명하고, 목록 값은 이 폴더의 CSV를 봅니다.

- **직접 고치지 않습니다.** 원본은 기획 PM의 엑셀(`PADO_데이터.xlsx`, 비공개)이고, `Plan/Update-NextDev.ps1`이 시트마다 이 폴더로 내보냅니다. 값이 이상하면 PM에게 알려 주세요.
- 각 CSV는 PM이 **확정** 또는 **시험값**으로 표시한 행만 담습니다. 시험값은 첫 플레이로 조정합니다. 파일별 상태는 아래 표의 "상태" 열을 봅니다.
- UTF-8(BOM). 첫 열 `Name`이 언리얼 데이터테이블 행 이름입니다. 열 이름은 행 구조체 속성 이름에 대응하도록 영문으로 정리했습니다. **게임에 가져오는 구조체·변환 도구는 아직 구현·검증되지 않았습니다.** 특히 목록·태그·에셋 참조는 아래 가져오기 절차에 따라 변환해야 합니다.
- 다른 표의 아이템은 `Items.csv`의 `Name`으로 가리킵니다. 실제 게임 안의 ID는 `ItemId` 열의 게임플레이 태그(`Item.Id.*`)입니다.
- **목록 열**은 사람이 읽기 쉬운 글자 꼴입니다: 수량 목록 `행이름:수량;행이름:수량`(`CraftRecipe`, `Materials`, `Rewards`), 이름 목록 `A;B`(`Unlocks`, `Quests`, `Services`, `Zone`), 둘 중 하나 `A|B`(`Prerequisite`). 언리얼 데이터테이블 가져오기는 이 꼴을 배열로 바로 읽지 못하므로, 이 열은 문자열(`FString`)로 받아 불러올 때 나누고 검사하거나, 가져오기 도구에서 바꿉니다. 방식은 담당자가 정합니다.
- 단위: 시간 초, 거리 m, 무게 kg, 비율은 소수(0.03 = 3%).

보스 표시 이름은 **빅 원**으로 확정했습니다. 현재 `Boss.csv`에는 표시 이름 열이 없으므로 기존 숫자/ID 열을 임의 변경하지 않고 AI의 보스 정의·UI 연결(L-17)에 적용합니다. NPC 이름은 기존 초안을 유지합니다.

## 파일

**캐릭터 능력 4종 추가:** 현재 엑셀·15개 CSV에는 능력 표가 없습니다. 능력별 지속시간·쿨타임·거리·비율의 시험값 원본은 [개발 범위 5-5장](../기획_PM/15_다음_개발범위.md#5-5-캐릭터-고유-능력-4종-10-19-추가-결정)입니다. 전투 담당이 구현 능력 정의에 옮기고 UI가 같은 정의를 읽습니다. 기존 CSV에 임의로 능력 행을 섞지 않습니다.

| 파일 | 행 | 내용 | 상태 |
|---|---:|---|---|
| `Items.csv` | 40 | 아이템. 분류·스택·무게·가격·해금 설명·레시피·담당 NPC·획득처 | 가격·레시피·해금 확정. 무게·스택은 수류탄·코어·전시품만 확정, 나머지 시험값 |
| `Weapons.csv` | 4 | 총기 피해·산탄 수·발사 방식·간격·탄창·재장전·머리 배율 | 샷건 산탄 12×8·0.8초, 라이플 자동은 확정. 나머지 시험값 |
| `Ammo.csv` | 8 | 탄약 규격·등급·피해 배율·관통력 | 시험값 |
| `Gear.csv` | 9 | 조끼·헬멧 방어 등급과 보호 부위, 조끼·가방 칸·무게(1~3단계) | 시험값 |
| `Consumables.csv` | 2 | 회복품, 수류탄 | 수류탄 규칙 확정, 회복품 수치 시험값 |
| `Enemies.csv` | 5 | 주민 4종·근접 몬스터의 체력·피해·준비·간격·배치 수·방어구·관통력 | 시험값 |
| `EnemyLoot.csv` | 18 | 주민·몬스터 처치 전리품 확률·수량 | 시험값 |
| `Boss.csv` | 4 | 시작 인원별 보스 체력·보상 수와 공통 행동 값 | 체력·보상은 10-16 결정값(첫 플레이로 조정 가능), 행동 시간(깨어나기·가림·기억·복귀) 시험값 |
| `BossAttacks.csv` | 3 | 보스 공격 조건·범위·예고·피해·관통력·회복·재사용 | 시험값 |
| `BossRandomBundles.csv` | 6 | 보스 랜덤 묶음 후보 | 확정 |
| `Quests.csv` | 10 | 의뢰 9개 + 보스: 담당 NPC·선행·제출 재료·보상·해금·대사 초안 | ①~⑦·보스 확정, ⑧⑨ 시험값(10-19 추가). 대사는 초안 |
| `Research.csv` | 8 | 연구 성장 8항목 × 5단계 누적 효과 | 확정 |
| `ResearchCost.csv` | 5 | 단계별 하급 코어 비용 | 확정 |
| `Placement.csv` | 32 | 구역별 재료 1인 회수 목표와 시작 인원 1~4명 상자 배치량 | 시험값 |
| `NPCs.csv` | 3 | 캠프 NPC 역할·이름(임시)·서비스·맡는 의뢰 | 시험값 |

## 열 설명

**Items.csv**

| 열 | 뜻 |
|---|---|
| `ItemId` | 게임플레이 태그 |
| `Category` | Weapon, Ammo, Armor(조끼), Helmet, Backpack, Consumable, Material, Core, Trophy. 장비는 1·2·3단계(`_T1`~`_T3`) |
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

**Gear.csv:** `DisplayName`은 장비별 이름이며 행 이름·태그·등급과 별개입니다. 외형은 구매 번들 `MF_Military_MegaBundle`을 사용하고 메시 매핑·피팅은 전투 담당입니다. 장비 이름은 [장비 표시 이름과 에셋 적용](../기획_PM/16_다음_개발_아이템_목록.md#장비-표시-이름과-에셋-적용)의 작업명이며 9종 모두 새 메시를 요구하지 않습니다. `ArmorGrade`는 방어 등급(0~3), `ProtectedPart`는 보호 부위(Torso = 몸통, Head = 머리·얼굴)입니다. `InventorySlots`는 가방이면 기본 8칸을 대신하는 칸 수, **조끼면 가방과 따로 더하는 칸 수**(1·2·3단계 2·4·6칸, 10-19)입니다. 조끼를 잃으면 그 칸의 물품도 잃습니다. 보호 부위 밖(팔다리 등) 명중에는 방어를 적용하지 않습니다. 보스 공격·수류탄 폭발은 조끼 등급으로 계산하고, 낙하 피해에는 적용하지 않습니다.

**Consumables.csv:** `UseTime`은 회복품 사용 시간, 수류탄 투척 준비 시간입니다. 수류탄 피해는 `FullDamageRadius` 안에서 `CenterDamage`, 그 밖에서 `MaxRadius`까지 `EdgeDamage`로 선형 감소합니다. `FuseTime`은 실제 투척 순간부터 셉니다.

**Enemies.csv:** `ShotDamage`는 한 번 공격 피해(몬스터는 할퀴기), `AimTime`은 사격 준비(몬스터는 예고), `FireInterval`은 발사 간격(몬스터는 재사용), `PlacementCount`는 한 판 배치 수(참가 인원과 무관, 몬스터는 시작 대기 수), `GroupSize`는 한 지점에 함께 두는 수, `VestGrade`·`HelmetGrade`는 방어구, `Penetration`은 공격 관통력입니다. 주민 방어구는 전리품으로 떨어지지 않습니다. 10-19 후속 결정으로 주민 사격에도 실제 명중 부위와 사용하는 무기 정의의 머리 배율을 적용합니다. 이 배율을 ShotDamage에 미리 곱하지 않습니다.

**EnemyLoot.csv:** 행마다 독립 확률입니다. 한 시체에서 여러 항목이 나올 수 있습니다. 상자에 둔 필수 재료를 대신하지 않습니다.

**Boss.csv:** 레이드 시작 인원으로 행을 고릅니다. 하급 코어·조각상·랜덤 묶음은 사망 위치의 공용 전리품 하나에 함께 넣습니다. `HiddenThreshold`는 돌진을 고르는 가림 시간, `MemoryTime`은 마지막 목격 위치 기억, `ReturnAfterNoPlayers`는 활동 플레이어가 구역에 없을 때 복귀까지의 시간입니다.

**BossAttacks.csv:** `Condition`은 공격을 고르는 조건, `TelegraphTime`은 예고, `FlightTime`은 도약 비행, `Penetration`은 관통력(조끼 등급으로 계산), `DestroysBuildings`는 지정 건물 파괴 여부(연구)입니다.

**BossRandomBundles.csv:** 묶음 하나를 `Weight` 비율로 고릅니다.

**Quests.csv:** `Prerequisite`가 비면 선행 없음, `A|B`는 둘 중 하나를 끝내면 됩니다. `Unlocks`는 끝내면 제작(대장장이)과 구매(보급상인)가 함께 열리는 품목(`Items.csv` 행 이름)이며, 특별한 이름 둘이 섞입니다: `Research`는 연구 성장 서비스, `Region_Next`는 다음 지역입니다. `AutoAccept`가 True면 지역 첫 출격 때 자동 수락한다는 규칙입니다. 어느 지역·보스인지 정하는 열은 아직 없으므로, `True`와 빈 `Materials`만으로 임의의 보스 처치를 완료 처리하면 안 됩니다. `AcceptLine`·`CompleteLine`은 대사 초안입니다.

**Research.csv / ResearchCost.csv:** 연구 화면 이름은 “복제 패턴 강화”, 코어 명칭은 유지합니다. 회복량 연구는 회복품을 사용하는 사람 기준입니다. `Value1~5`는 그 단계까지의 누적 효과입니다. `Mode`가 Add면 고정값을 더하고, Percent면 비율(0.03 = 3%)입니다. 단계별 비용은 `ResearchCost.csv`의 `CoreCost`(하급 코어, 누적 9개로 한 항목 완성).

**Placement.csv:** `GoalPerPlayer`는 한 번의 성공 회수에 필요한 1인 목표, `Count1P~4P`는 시작 인원별 그 구역 상자 총량 `올림(1인 목표 × 1.5 × 인원)`입니다. 매 레이드 같은 기준으로 초기화합니다.

**NPCs.csv:** `Role`은 코드의 NPC 역할, `Services`는 제공 서비스(Craft·Buy·Sell·CoreCraft·Research), `Quests`는 맡는 의뢰입니다. 이름은 임시입니다.

## 가져오기와 검사

현재 CSV는 기획 데이터 전달 형식입니다. **권장 가져오기 방식**은 목록 열을 문자열로 받는 원본 행 → 참조·수량 검사 → 게임이 쓰는 목록·태그로 변환하는 것입니다. 실제 행 구조체와 변환 도구의 소유·형식은 코어·UI·전투·AI가 해당 표의 담당에 맞춰 합의합니다. 이 정리는 새 구현 방식의 확정을 뜻하지 않습니다.

| 표현 | 읽는 규칙 | 잘못된 입력 처리(권장) |
|---|---|---|
| `CraftRecipe`, `Materials`, `Rewards`: `행이름:수량;…` | `;`로 나누고 각 항목의 아이템 행 이름과 양의 정수 수량을 검사 | 없는 아이템·빈 항목·0 이하 수량은 가져오기 실패. 누락 재료를 생략하지 않음 |
| `Prerequisite`: 빈 값 / `A` / `A\|B` | 선행 없음 / A 완료 / A 또는 B 완료 | 없는 의뢰·도달 불가능한 선행 순환은 실패. 현재 형식에는 AND 조건이 없음 |
| `Unlocks`: `A;B` | 아이템 행 이름은 아이템 해금, `Research`는 서비스, `Region_Next`는 지역 | 이름을 아이템으로 먼저 검사한 뒤 예약 이름 두 개를 분류. 알 수 없는 이름은 실패 |
| `NPCs.Quests`, `Services`, `Enemies.Zone` | 각각 의뢰 행 이름·서비스 코드·구역 ID의 목록 | 참조 대상과 담당 NPC·구역 일치 확인 |
| `ItemId`, `QuestId` | 행 이름과 별개인 게임플레이 태그 | 태그 등록·중복 확인. 행 이름과 태그를 혼용하지 않음 |

**합의가 필요한 항목(L-22)**

- 코어·UI: `Unlocks`를 실행용 아이템·서비스·지역 목록으로 나누는 위치와 의뢰 행 구조 소유.
- 코어·UI: 보스 의뢰의 종류·자동 수락 지역·처치 대상 보스 필드. `Kind`·`AutoAcceptRegion`·`BossId` 열을 원본에 더하는 안은 **제안**이며, 아직 엑셀·CSV에 반영하지 않았습니다. 임시 하드코딩을 새 지역·보스 추가 토대로 보지 않습니다.
- UI: 의뢰 제목·설명·정렬 순서가 현재 CSV에 없습니다. 표시용 열 추가 여부를 PM·코어와 정합니다. 대사 초안을 제목 대신 사용하지 않습니다.
- 각 담당: 태그·에셋·열 타입과 위 목록 변환을 실제 언리얼에서 가져오기 시험. 원본과 CSV가 같다는 검사만으로 게임 연결·실행을 완료 표시하지 않습니다.

기획 PM은 원본을 고친 뒤 프로젝트 루트에서 다음 순서로 확인합니다. 팀원은 엑셀 원본이 없으면 공통 참조 링크만 갱신되고, 원본 대비 CSV 검사는 건너뜁니다. CSV 참조 검사는 원본 없이도 실행할 수 있습니다.

```powershell
powershell -ExecutionPolicy Bypass -File Plan\Update-NextDev.ps1
powershell -ExecutionPolicy Bypass -File Plan\Update-NextDev.ps1 -Check
powershell -ExecutionPolicy Bypass -File Plan\Test-NextDev.ps1
```

`-Check`는 원본·공통 참조 링크 일치, `Test-NextDev.ps1`은 표 사이 참조·중복 ID·선행 도달 가능성·제작 경제식·배치량 식·작업문서 파일 링크를 읽기 전용으로 확인합니다. 문서의 연결 약속·상태 표기·게임 실행 결과는 별도 검토합니다.

**2026-10-19 인수 검토:** 원본과 CSV 15개 일치. 담당 문서 5개의 공통 기준은 PM 문서 링크로 전환. 아이템 40종, 구매 가능 22종, 제작법 22개(대장장이 21·코어 1), 의뢰 10개(제출 9·보스 1), 연구 8개×5단계. 위 참조·경제식 검사도 통과했으며, PM 검토·담당자 합의와 실제 게임 검증은 남아 있습니다.

## 태그

이미 등록된 태그는 그대로 썼습니다: `Item.Id.Weapon.Pistol`, `Item.Id.Weapon.SniperRifle`, `Item.Id.Ammo.Rifle.Basic`, `Item.Id.Ammo.Rifle.Advanced`, `Item.Id.Ammo.Sniper.Basic`, `Item.Id.Consumable.Heal`, `Item.Id.Equipment.Vest.Basic`, `Item.Id.Equipment.Backpack.Basic`, `Item.Id.Equipment.Helmet.Basic`, `Item.Caliber.Rifle`, `Item.Caliber.Sniper`. 나머지는 새로 등록합니다.

- 라이플은 `Item.Id.Weapon.AssaultRifle`을 썼습니다. 설정 파일의 `Item.Id.Weapon.AssaultRifle1`과 하나로 정리해야 합니다.
- 임시 재료 `Item.Id.Material.Common`·`Rare`는 새 재료 11종에 자동으로 대응하지 않습니다.
- 3단계 장비 태그 `Item.Id.Equipment.Vest.Elite`·`Helmet.Elite`·`Backpack.Elite`는 새로 등록합니다(제안 이름).
- 의뢰 ID(`Quest.Id.*`)는 제안 이름입니다.
