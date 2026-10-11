# NEW_PADO

UE 5.8 기반 TPS 멀티플레이 프로젝트입니다. GASP 이동 애니메이션과 게임 로직을 기존 PADO C++ 클래스에 통합했습니다.

## 실행

1. `PADO.uproject`를 UE 5.8로 엽니다.
2. `/Game/PADO/Levels/L_NewMap`에서 Play를 누릅니다.
3. 기본 플레이어는 `BP_PADOPlayer`, AnimBP는 `ABP_PADOPlayer`, 게임 모드는 `BP_PADOGameMode`입니다.

## 탄약 피해 설정

사격 피해는 기존 무기 UseAction의 `Data.Damage`에 장전 탄약의 `Ammo` Trait에 있는
`DamageMultiplier`를 곱합니다. 기본탄은 1배, 소총 고급탄은 2배로 설정했습니다.
탄약 Item Definition의 `Traits → Ammo → DamageMultiplier`에서 조절할 수 있으며,
실제 장전 탄종을 기준으로 서버가 적용합니다.

머리 명중은 무기 Item Definition의 `UseAction → HeadshotBones`에 지정한 뼈와
정확히 일치할 때 적용합니다. 기본 뼈는 `head`, `HeadshotDamageMultiplier` 기본값은 2.5배입니다.
최종 피해는 `무기 Data.Damage × 탄약 DamageMultiplier × 명중 부위 배율`이며,
몸통이나 명중 뼈가 없는 경우의 부위 배율은 1입니다. 머리 뼈 목록을 비우면 헤드샷을 끕니다.

## 탄 퍼짐 설정

무기 Item Definition의 `UseAction → ActionTargeting (Aim Line Trace Targeting) → Trace|Spread`에서
견착·조준 퍼짐 반각과 이동 배율을 조절합니다. 시험값은 `ShoulderedSpreadHalfAngle = 1.5°`,
`AimingSpreadHalfAngle = 0.35°`, `MovingSpreadMultiplier = 2`, `MovementSpeedThreshold = 10cm/s`입니다.
반각은 조준 방향에서 벗어날 수 있는 최대 각도이며, 수평 속도가 기준을 넘으면 배율을 곱합니다.
두 반각을 0으로 설정하면 퍼짐을 끕니다. 발마다 뽑은 방향으로 명중과 탄착점을 계산하고,
기존 발 기록을 전달하므로 서버 피해 처리와 다른 플레이어의 트레이서도 같은 탄착점을 씁니다.

## 문서

- [플레이어 API·애니메이션 확장과 에디터 사용 가이드](Docs/TPS_Player_Guide.md)
- [GASP C++ 이식 범위·상속 구조·검증 결과](Docs/GASP_CPP_Migration.md)
- [ABP에 남은 기능과 인터페이스 확인표](Docs/GASP_BP_Remaining.md)
- [빈사·소생 입력, ABP 상태와 UI 연결](Docs/Player_Downed_Revive.md)

상세 문서는 `Docs`에, 자동 생성한 검증 결과와 원본 백업은 `Saved/TPSMigration`에 보관합니다.
