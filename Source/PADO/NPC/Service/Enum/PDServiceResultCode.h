// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceResultCode.generated.h"

/**
 * 서비스 요청의 결과 코드입니다(L-02 `RejectReason`, 공통 문서 A-3 거절 사유). UI는 이 코드로 분기하고 Error 문자열은
 * 진단에만 사용합니다. 요청 접수(Pending)와 실제 완료(Success)를 구분합니다. 끝의 세 코드는 클라이언트가 직접 만듭니다.
 */
UENUM(BlueprintType)
enum class EPDServiceResultCode : uint8
{
	/** 서버가 요청을 처리했습니다. 차감과 지급을 한 번에 확정했습니다. */
	Success,
	/** 요청만 접수했습니다. 같은 RequestId의 완료 통지를 기다려야 합니다. */
	Pending,
	/** 캠프가 아닌 곳에서 요청했습니다. */
	NotInCamp,
	/** 출격 준비 완료 중이라 서비스를 이용할 수 없습니다. 준비를 취소해야 합니다. */
	ReadyLocked,
	/** 아직 해금되지 않은 물품·서비스입니다. */
	Locked,
	/** 먼저 끝내야 할 의뢰가 있습니다. */
	PrerequisiteMissing,
	/** 재화가 부족합니다. */
	NotEnoughMoney,
	/** 재료·제출품·코어가 부족합니다. 부족분은 Missing에 담습니다. */
	NotEnoughItems,
	/** 결과물을 인벤토리와 창고 어디에도 다 넣을 수 없습니다. 아무것도 바꾸지 않았습니다. */
	NoSpace,
	/** 이미 완료한 의뢰입니다. */
	AlreadyCompleted,
	/** 수락하지 않은 의뢰를 제출했습니다. */
	NotAccepted,
	/** 연구 항목이 이미 최고 단계입니다. */
	MaxLevel,
	/** 상점에서 팔지 않는 물품입니다(재료·코어·코어 조각). */
	NotForSale,
	/** 팔 수 없는 물품입니다(사격장 전용 등). */
	NotSellable,
	/** 요청한 물품이 내 인벤토리·창고에 없습니다. */
	NotOwned,
	/** 화면이 본 개정 번호(ViewRevision)가 오래됐습니다. 최신 상태를 다시 그려야 합니다. */
	StaleRevision,
	/** 정의에 없는 대상이거나 수량이 잘못됐습니다. */
	InvalidRequest,
	/** 이미 처리한 RequestId입니다. 처음 결과를 그대로 다시 보냅니다. 화면은 표시를 바꾸지 않습니다. */
	Duplicate,
	/** (클라이언트) 앞선 요청의 결과를 기다리는 중이라 접수하지 않았습니다. */
	Busy,
	/** (클라이언트) 요청을 보낼 서버 연결(IPDServiceTransport)이 없습니다. */
	NoConnection,
	/** (클라이언트) 정한 시간 안에 결과가 오지 않았습니다. 같은 RequestId로 다시 보낼 수 있습니다. */
	TimedOut
};

/** Shared quest rejection category. Also carried by FPDServiceResult for remote-owner notifications. */
UENUM(BlueprintType)
enum class EPDQuestBlockReason : uint8
{
	None, UnknownQuest, AlreadyCompleted, AutomaticQuest, NotAccepted, InventoryLoading,
	InvalidDefinition, MissingMaterials, ObjectivesIncomplete, RewardSpace,
	NotInStation, ReadyLocked, ProfileLoading, ProgressLoading, VendorUnavailable
};
