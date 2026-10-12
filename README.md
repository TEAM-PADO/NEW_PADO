# NEW_PADO

UE 5.8 기반 TPS 멀티플레이 프로젝트입니다. GASP 이동 애니메이션과 게임 로직을 기존 PADO C++ 클래스에 통합했습니다.

## 실행

1. `PADO.uproject`를 UE 5.8로 엽니다.
2. `/Game/PADO/Levels/L_NewMap`에서 Play를 누릅니다.
3. 기본 플레이어는 `BP_PADOPlayer`, AnimBP는 `ABP_PADOPlayer`, 게임 모드는 `BP_PADOGameMode`입니다.

## 파쿠르

점프 키로 고정 장애물 파쿠르를 먼저 시도하고, 불가능하면 일반 점프합니다. 설정과 담당자 접점은 [플레이어 문서](Plan/플레이어_전투/05_플레이어_전투.md#2026-10-12-gasp-고정-장애물-파쿠르-인수)를 확인하세요. 검증 맵은 `/Game/PADO/GASP/Traversal/Tests/L_PDTraversalTest`입니다.
