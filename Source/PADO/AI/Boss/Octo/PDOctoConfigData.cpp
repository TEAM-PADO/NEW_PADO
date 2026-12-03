#include "PDOctoConfigData.h"

UPDOctoConfigData* UPDOctoConfigData::MakePhase2Config(const UPDOctoConfigData& Base, UObject* Outer)
{
	UPDOctoConfigData* Config = DuplicateObject<UPDOctoConfigData>(&Base, Outer ? Outer : GetTransientPackage());
	if (!Config) return nullptr;

	// 실행 속도: 실행 구간만 빨라진다(전조·고정·조준·회복은 그대로).
	const float Speed = FMath::Max(Base.Phase2ExecutionSpeedScale, 0.01f);
	Config->MeleeSecondStrikeSeconds /= Speed;
	Config->MeleeFinisherSeconds /= Speed;
	Config->ChargeSpeed *= Speed;
	// 돌진 동작 재생 배율: 빨라진 만큼 빠르게, 커진 몸의 보폭만큼 느리게(발이 미끄러지지 않게).
	Config->ChargeRollRate *= Speed / FMath::Max(Base.Phase2GrowthScale, 0.01f);
	Config->LeapFlightSeconds /= Speed;
	Config->LeapRunUpSpeed *= Speed;
	Config->RockGrabSeconds /= Speed;
	Config->RockGrabAttachSeconds /= Speed;
	Config->RockGrabBlendSeconds /= Speed;
	Config->RockFollowSeconds /= Speed;
	// 같은 포물선 모양(꼭대기 높이)을 Speed배 빠르게 날아간다(비행 시간 1/Speed).
	Config->RockGravity *= Speed * Speed;
	Config->RockSpinDegreesPerSecond *= Speed;

	// 근접: 범위·피해. 넉백 세기는 그대로.
	const float MeleeRange = Base.Phase2MeleeRangeScale;
	Config->MeleeStartRange *= MeleeRange;
	Config->MeleeHeightTolerance *= MeleeRange;
	Config->MeleeNormalStrike.Reach *= MeleeRange;
	Config->MeleeFinisherStrike.CenterDistance *= MeleeRange;
	Config->MeleeFinisherStrike.Radius *= MeleeRange;
	Config->MeleeFinisherEdgeFXOffset *= MeleeRange;
	Config->MeleeStrikeFXScale *= MeleeRange;
	Config->MeleeFinisherCenterFXScale *= MeleeRange;
	Config->MeleeFinisherEdgeFXScale *= MeleeRange;
	Config->MeleeNormalStrike.Effect.Damage *= Base.Phase2MeleeDamageScale;
	Config->MeleeFinisherStrike.Effect.Damage *= Base.Phase2MeleeDamageScale;

	// 돌진: 판정 폭은 커진 캡슐을 따른다. 피해만 배율.
	Config->ChargeEffect.Damage *= Base.Phase2ChargeDamageScale;

	// 도약 착지: 범위·피해.
	Config->LeapStrike.Radius *= Base.Phase2LeapRangeScale;
	Config->LeapStrike.HeightTolerance *= Base.Phase2LeapRangeScale;
	Config->LeapLandFXScale *= Base.Phase2LeapRangeScale;
	Config->LeapStrike.Effect.Damage *= Base.Phase2LeapDamageScale;

	// 돌 꽂힘: 범위·피해.
	Config->RockImpact.Radius *= Base.Phase2RockRangeScale;
	Config->RockImpact.HeightTolerance *= Base.Phase2RockRangeScale;
	Config->RockImpactFX.Scale *= Base.Phase2RockRangeScale;
	Config->RockImpact.Effect.Damage *= Base.Phase2RockDamageScale;

	// 공격 FX 교체(비운 항목은 1페이즈 FX 유지).
	if (Base.Phase2MeleeStrikeFX) Config->MeleeStrikeFX = Base.Phase2MeleeStrikeFX;
	if (Base.Phase2MeleeFinisherCenterFX) Config->MeleeFinisherCenterFX = Base.Phase2MeleeFinisherCenterFX;
	if (Base.Phase2MeleeFinisherEdgeFX) Config->MeleeFinisherEdgeFX = Base.Phase2MeleeFinisherEdgeFX;
	if (Base.Phase2ChargeWallFX) Config->ChargeWallFX = Base.Phase2ChargeWallFX;
	if (Base.Phase2LeapLandFX) Config->LeapLandFX = Base.Phase2LeapLandFX;
	if (Base.Phase2LeapSlamFX) Config->LeapSlamFX.System = Base.Phase2LeapSlamFX;

	// 몸에서 나오는 FX(돌진 출발·발자국, 도약 전조·이륙·내려찍기, 돌 집기)는 커진 몸만큼 키운다.
	const float Growth = FMath::Max(Base.Phase2GrowthScale, 0.01f);
	Config->ChargeStartFX.Scale *= Growth;
	Config->ChargeFootstepFX.Scale *= Growth;
	Config->LeapTakeoffFX.Scale *= Growth;
	Config->LeapSlamFX.Scale *= Growth;
	Config->LeapWindupFX.Scale *= Growth;
	Config->RockGrabFX.Scale *= Growth;
	// 메시에 붙는 돌진 전조 FX는 메시 크기를 이미 따른다.

	// 커진 몸 기준의 감지 눈 높이.
	Config->SightEyeHeightOffset = Base.Phase2SightEyeHeightOffset;
	return Config;
}
