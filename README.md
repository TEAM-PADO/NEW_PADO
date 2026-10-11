# NEW_PADO

UE 5.8 기반 TPS 멀티플레이 프로젝트입니다. GASP 이동 애니메이션과 게임 로직을 기존 PADO C++ 클래스에 통합했습니다.

## 실행

1. `PADO.uproject`를 UE 5.8로 엽니다.
2. `/Game/PADO/Levels/L_NewMap`에서 Play를 누릅니다.
3. 기본 플레이어는 `BP_PADOPlayer`, AnimBP는 `ABP_PADOPlayer`, 게임 모드는 `BP_PADOGameMode`입니다.

## 문서

- [플레이어 API·애니메이션 확장과 에디터 사용 가이드](Docs/TPS_Player_Guide.md)
- [GASP C++ 이식 범위·상속 구조·검증 결과](Docs/GASP_CPP_Migration.md)
- [ABP에 남은 기능과 인터페이스 확인표](Docs/GASP_BP_Remaining.md)
- [빈사·소생 입력, ABP 상태와 UI 연결](Docs/Player_Downed_Revive.md)

상세 문서는 `Docs`에, 자동 생성한 검증 결과와 원본 백업은 `Saved/TPSMigration`에 보관합니다.
