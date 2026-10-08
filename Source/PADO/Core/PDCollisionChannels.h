#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

/**
 * 프로젝트 전용 충돌 채널이다.
 *
 * 채널 정의와 프로필별 반응은 Config/DefaultEngine.ini의
 * [/Script/Engine.CollisionProfile]에 있다. 채널 번호를 바꾸면 두 곳을 함께 고친다.
 */
namespace PDCollisionChannel
{
	/**
	 * 탄 판정 채널이다. 기본 반응이 Block이라 월드 지형은 따로 설정하지 않아도 탄을 막는다.
	 *
	 * 캐릭터 캡슐(Pawn 프로필)은 무시하고 메시(CharacterMesh, Ragdoll 프로필)는 막는다.
	 * 그래서 탄은 물리 에셋의 몸체에 닿아야 맞고, 캡슐 안이라도 몸이 없는 곳은 지나간다.
	 * 트리거·오버랩 볼륨, 보이지 않는 벽, UI, 물 표면은 막지 않는다.
	 */
	inline constexpr ECollisionChannel Weapon = ECC_GameTraceChannel1;
}
