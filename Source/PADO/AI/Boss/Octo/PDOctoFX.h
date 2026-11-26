// 포함 기능
// - 옥토 FX 생성 공용 함수(연출 전용). 나이아가라는 나이아가라로, Cascade(파티클 시스템)는 원본 그대로 띄운다.
// - 한 번 띄우는 FX는 풀에서 가져와 끝나면 자동으로 돌려주고, 붙이는 FX는 컴포넌트를 돌려줘 호출자가 끈다.
// - 근처 로컬 플레이어 카메라 흔들림(거리 감쇠, 플레이어 설정 배율).
// - 효과음 재생(공통 3D 감쇠·사운드 클래스 적용).
// - 데디케이티드 서버에서는 띄우지 않는다.
#pragma once

#include "CoreMinimal.h"

class UFXSystemAsset;
class UFXSystemComponent;
class USceneComponent;
struct FPDOctoCameraShake;
struct FPDOctoSound;
class USoundAttenuation;
class USoundClass;

namespace PDOctoFX
{
	/** 월드 위치에 한 번 띄운다. System이 비었거나 다른 종류면 아무것도 하지 않는다. */
	void SpawnAtLocation(const UObject* WorldContext, UFXSystemAsset* System, const FVector& Location, const FRotator& Rotation, float Scale);
	/** Parent(의 Socket)에 붙여 띄운다. 띄우지 않았으면 nullptr. 끌 때는 Deactivate를 부른다. */
	UFXSystemComponent* SpawnAttached(UFXSystemAsset* System, USceneComponent* Parent, FName Socket, float Scale);
	/** 이 기기의 로컬 플레이어 카메라를 Epicenter와의 거리에 따라 흔든다(플레이어 설정 배율 적용). Shake가 비었으면 아무것도 하지 않는다. */
	void PlayCameraShake(const UObject* WorldContext, const FPDOctoCameraShake& Shake, const FVector& Epicenter);
	/** Sounds를 Location에서 한꺼번에 재생한다(겹쳐 쌓는 소리). Attenuation·SoundClass는 모든 소리에 적용한다(비우면 소리 에셋 설정). AttachTo가 있으면 따라 움직인다. */
	void PlaySounds(const UObject* WorldContext, const TArray<FPDOctoSound>& Sounds, const FVector& Location,
		USoundAttenuation* Attenuation, USoundClass* SoundClass, USceneComponent* AttachTo = nullptr);
}
