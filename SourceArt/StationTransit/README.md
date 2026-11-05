# 정거장 모델 제작 원본

모델 재생성에 사용하는 Python 2개와 Blender 원본 2개를 보존한다.

- `create_transit_relay.py`, `transit_relay.blend`: 차원 이동 장치, 조작대, 작업대의 Blender 원본. Blender 5.1.2에서 생성했다.
- `../StationVista/create_vista_kit.py`, `../StationVista/vista_kit.blend`: 전망창 프레임·환기 설비와 초기 주거 모듈 원본. 현재 실험 레벨은 창 프레임과 환기 설비를 사용하고, 주거 모듈 대신 생성 이미지 원경을 사용한다.

생성 스크립트는 빈 작업용 Blender에서 실행한다. 출력은 각 원본 폴더에 생성된다.

레벨 배치·가져오기·캡처 도구, 실험 레벨, 터널 에셋, 배경 이미지, FBX·GLB·미리보기는 로컬에 보관한다. 실험 레벨은 품질 검토와 플레이 검증을 마치지 않은 상태다. 로컬 작업 기록은 `Saved/DeepStation`에 남긴다.
