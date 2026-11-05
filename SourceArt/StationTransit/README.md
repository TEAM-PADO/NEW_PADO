# 정거장 제작 원본 — 작업 중단 체크포인트

2026-11-05 사용자 요청으로 미술 작업을 중단하고 제작 원본만 보존했다. 실험 레벨, 터널 에셋, Unreal에 가져온 메시와 재질, 배경 이미지와 생성된 FBX·GLB·리뷰 이미지는 로컬에 남긴다. 완성된 레벨 배포 묶음이 아니다.

## 보존한 원본

- `create_transit_relay.py`, `transit_relay.blend`: 차원 이동 장치, 조작대, 작업대의 Blender 원본. Blender 5.1.2에서 생성했다.
- `../StationVista/create_vista_kit.py`, `../StationVista/vista_kit.blend`: 전망창 프레임·환기 설비와 초기 주거 모듈 원본. 현재 실험 레벨은 창 프레임과 환기 설비를 사용하고, 주거 모듈 대신 생성 이미지 원경을 사용한다.
- `station_base.py`, `finish_interior.py`, `dress_environment.py`, `dress_npcs.py`: 별도 정거장 레벨의 배치·재질·NPC 외형 실험을 재현하는 Unreal Python 원본.
- `import_interior_assets.py`, `../StationVista/import_vista_kit.py`: 생성한 파일의 Unreal 가져오기 원본.
- `review_station.py`: 실제 Unreal 화면을 캡처하는 점검 도구.

Blender 생성 스크립트는 빈 작업용 Blender에서 실행한다. 출력은 각 원본 폴더에 생성된다. Unreal 배치 스크립트는 기존 프로젝트 자산과 로컬 `UndergroundTunnel` 에셋이 필요하다. 가져오기 스크립트에는 로컬 FBX 및 배경 PNG가 필요하며, 이 저장소의 원본만으로 실험 레벨을 곧바로 열 수 있는 상태는 아니다.

## 로컬 체크포인트

레벨은 `/Game/PADO/Levels/Station/DeepStation/L_Station_Deep`에 저장했다. 기본 정거장 설정은 이 실험 레벨로 변경하지 않았다. 마지막 배치에는 서비스 NPC 3명, 네 출발 위치, 기존 출격 준비 기능을 재사용하는 조작대, 별도 사격 통로가 있다. NPC 외형은 프로젝트의 기존 MetaHuman을 재사용했다.

월드는 침략 추적을 피하려고 깊은 지하에 숨은 정거장이다. 창 아래를 불투명 난간과 설비 지붕으로 가리고, 원경에는 많은 인류가 사는 도시를 이미지로 보여준다. 이 이미지는 생성한 배경이며 실제 플레이 공간으로 취급하지 않는다.

실사 품질 검토와 플레이 검증은 미완료다. 조명·재질 크기·공간 밀도는 추가 검토가 필요하다. 이동 장치의 활성화 효과, 연구 전용 소품, 기능성 사격 표적과 피격 반응도 남아 있다. 플레이 테스트는 중단 요청 이후 실행하지 않았다. Blender GLB의 새 가져오기 구조 검사와 여섯 방향 렌더는 통과했지만, 이를 게임 내 품질·성능·충돌 검증으로 간주하지 않는다.

로컬 점검 자료는 `Saved/DeepStation`에 있으며 Git에 포함하지 않는다. 사용한 터널 자산의 참조 목록은 `Saved/DeepStation/commit_dependencies.json`, 선별 결과는 `station_commit_selection.json`에 남겼다. 원본 에셋 전체 약 5.5GB 중 현재 참조하는 신규 런타임 파일도 약 2.2GB이므로 사용자가 공유 범위를 다시 정하기 전까지 로컬에 보존한다.
