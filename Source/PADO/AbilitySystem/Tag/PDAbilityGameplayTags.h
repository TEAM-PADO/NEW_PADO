#pragma once

#include "NativeGameplayTags.h"

// 행동의 어느 순간인가. 대상 종류는 ActionTargeting과 Fragment Scope가 정한다.
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_ActionHook_OnStart);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_ActionHook_OnExecuteStart);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_ActionHook_OnExecute);
/** Fire Action 한 발의 판정 선마다다. 산탄 무기의 트레이서·탄착 연출을 둔다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_ActionHook_OnTrace);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_ActionHook_OnFirstHit);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_ActionHook_OnComplete);

PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_GameplayEvent_AbilitySource_Trigger);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_GameplayEvent_Action_Execute);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Ability_Action);

/** 시간 행동 Ability다(회복품 사용 등). 인벤토리 열기·줍기가 이 태그로 취소한다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Ability_Action_Timed);

/**
 * 손을 쓸 수 없는 상태다. 붙어 있으면 Action 활성화, 재장전, 드롭, 줍기를
 * 거부한다. 무기를 든 동안 활성인 Fire Action은 끝내지 않는다. 탈것 좌석처럼
 * 이 상태를 만드는 쪽이 ASC에 루즈 태그로 붙이고 뗀다.
 */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_HandsBlocked);

/** 빈사 상태다. 체력이 0이 됐지만 아직 죽지 않았다. 손을 쓸 수 없다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_Downed);

/** 사망 상태다. 피해를 더 받지 않는다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_Dead);

/**
 * 시간 행동(재장전, 회복품 사용 등)이 진행 중이다. 시간 행동 GE가 진행 시간 동안 준다.
 * 붙어 있으면 다른 시간 행동을 시작하지 않는다. 진행 막대가 이 GE의 남은 시간을 읽는다.
 */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_TimedAction);

/**
 * Single Action이 시작했지만 아직 실행 시점(몽타주 알림·입력 해제)에 이르지 않았다. 투척 준비 등.
 * 행동이 ASC에 루즈 태그로 붙이고, 실행하거나 끝나면 뗀다. 소유 클라이언트에서도 붙어 UI가 읽는다.
 */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_Action_Preparing);

/**
 * 조준이 필요한 Single Action(수류탄 투척)이 진행 중이다. 캐릭터는 이 태그가 있는 동안 조준 입력이 풀려도
 * 견착을 유지하고, 행동이 끝나 태그가 떨어지면 그때의 입력 상태를 따른다. 행동이 루즈 태그로 붙이고 뗀다.
 */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_Action_AimHeld);

/** 공용 Action 쿨다운 GE가 지속시간을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Cooldown_Duration);

/** 이동 속도 배율 GE가 배율을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_MoveSpeed_Multiplier);
/** 비조준 이동 속도 배율 GE가 배율을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_MoveSpeed_UnaimedMultiplier);
/** 지속시간이 있는 효과 GE가 지속시간을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Effect_Duration);

/** 피해 GE가 피해량을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Damage);
/** Existing ammo/hit multiplier also scales additive equipment attack power. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Damage_Multiplier);
/** 피해 GE가 공격의 관통력을 받는 SetByCaller 태그다. 없으면 0이다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Damage_Penetration);
/** 피해 GE가 공격이 정한 맞은 사람의 카메라 흔들림 세기를 받는 SetByCaller 태그다. 1이 셰이크 애셋 원래 세기이고, 없으면 흔들지 않는다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Damage_HitShake);

/** 피해 Spec의 Asset 태그다. 머리·얼굴 명중이면 헬멧 등급, 없으면 조끼 등급으로 계산한다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Damage_Part_Head);
/** 피해 Spec의 Asset 태그다. 붙어 있으면 방어 등급을 적용하지 않는다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Damage_IgnoreArmor);
/** 피해 Spec의 Asset 태그다. 투사체 폭발 피해다. 명중 결과에서 폭발을 구분하는 데 쓴다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Damage_Type_Explosion);

/** 회복 GE가 회복량을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Heal);

/** 시간 행동 GE가 진행 시간을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_TimedAction_Duration);

/** 사용자 값 규칙(UPDUserValueRules)의 값 이름이다. 값을 쓰는 부품이 자기 값을 이 이름으로 묻는다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Value_HealAmount);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Value_UseTime);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Value_ReloadTime);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Value_GunDamageScale);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Value_RunNoiseRadius);

/** 연구 GE(UPDGE_ResearchStats)가 연구 항목별 값을 받는 SetByCaller 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Research_MaxHealth);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Research_HealAmount);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Research_HealTime);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Research_GunDamage);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Research_ReloadTime);
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Data_Research_RunNoise);
