#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "PDTutorialLine.generated.h"

class UInputAction;
class USoundBase;

/** 키 안내를 끝낸 것으로 보는 조건이다. */
UENUM(BlueprintType)
enum class EPDTutorialKeyCompletion : uint8
{
	/** 보여 준 키를 모두 한 번씩 눌러야 끝난다(예: W A S D). */
	AllKeys,
	/** 보여 준 키 중 하나만 눌러도 끝난다(예: 퀵슬롯 3~6). */
	AnyKey
};

/** 튜토리얼 키 안내 한 줄이다. 키는 실행 중 플레이어의 Enhanced Input 매핑에서 찾아 재설정한 키도 그대로 보여 준다. */
USTRUCT(BlueprintType)
struct PADO_API FPDTutorialKeyPrompt
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	EPDTutorialKeyCompletion Completion = EPDTutorialKeyCompletion::AllKeys;

	/** 안내할 입력 동작이다. 여러 개면 키를 모두 나란히 보여 준다(예: 퀵슬롯 1~4). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<TSoftObjectPtr<UInputAction>> Actions;

	/** 매핑에서 키를 찾지 못했을 때 보여 줄 키다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<FKey> FallbackKeys;

	/** 키 옆에 붙는 동작 설명이다(예: 달리기). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	FText Label;

	/** 창(가방·시체·지도 등)이 열리면 끝난 것으로 본다. 창이 입력을 가져가 키 눌림이 안 잡히는 안내(E로 열기, Tab)에 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	bool bCompleteWhenWindowOpens = false;

	/** 키 대신, 줄의 AdvanceItem이 등록된 퀵슬롯 키를 보여 준다(예: 붕대를 넣은 칸). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	bool bUseItemQuickslotKey = false;
};

/** 이 줄을 언제 끝내고 다음 줄로 넘어가는가. */
UENUM(BlueprintType)
enum class EPDTutorialLineAdvance : uint8
{
	/** 자막 시간이 지나면 넘어간다. */
	Timed,
	/** 창(가방 등)이 열리면 넘어간다. */
	WindowOpened,
	/** AdvanceItem이 퀵슬롯에 등록되면 넘어간다. */
	QuickslotAssigned,
	/** 열린 창이 모두 닫히면 넘어간다. */
	WindowClosed,
	/** AdvanceItem 수가 줄면(사용하면) 넘어간다. */
	ItemUsed
};

/**
 * 무전 대사 한 줄이다. 자막과 음성, 함께 띄울 키 안내를 묶는다.
 * 대사 데이터테이블(UPDUISettings::TutorialLineTable)의 행이며 행 이름이 대본 id(T01, T10a 등)다.
 * 트리거는 id만 가지므로 대본·음성을 바꿀 때 레벨을 건드리지 않는다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDTutorialLine : public FTableRowBase
{
	GENERATED_BODY()

	/** 대본 id다. 데이터테이블에서 읽을 때 행 이름으로 채운다. */
	UPROPERTY(Transient, VisibleAnywhere, BlueprintReadOnly, Category = "Tutorial")
	FName Id;

	/** 화자 이름이다. 비우면 화자 칸을 숨긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	FText Speaker;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial", meta = (MultiLine = true))
	FText Subtitle;

	/** 무전 음성이다. 있으면 2D로 재생하고 길이만큼 자막을 보여 준다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TSoftObjectPtr<USoundBase> Voice;

	/** 음성이 없을 때 자막을 보여 줄 시간(초)이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial", meta = (ClampMin = "0.5"))
	float Duration = 4.f;

	/** 앞 줄이 끝난 뒤 이 줄을 시작하기까지 기다리는 시간(초)이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial", meta = (ClampMin = "0"))
	float Delay = 0.f;

	/** 이 줄과 함께 띄울 키 안내다. 해당 키를 누르거나 PromptTimeout이 지나면 사라진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<FPDTutorialKeyPrompt> Prompts;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial", meta = (ClampMin = "1"))
	float PromptTimeout = 20.f;

	/** Timed가 아니면 자막과 키 안내를 그 일이 일어날 때까지 띄워 둔다(가방 열기 → 퀵슬롯 등록 → 닫기 → 사용). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Step")
	EPDTutorialLineAdvance Advance = EPDTutorialLineAdvance::Timed;

	/** QuickslotAssigned·ItemUsed가 보는 아이템이다. 자막의 {Slot}은 이 아이템이 든 퀵슬롯 키로 바뀐다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Step", meta = (Categories = "Item.Id"))
	FGameplayTag AdvanceItem;

	/**
	 * 일이 끝내 일어나지 않아도 이 시간(초)이 지나면 넘어간다. 뒤 대사가 막히지 않게 한다.
	 * 그 전에 플레이어가 다음 트리거 구역에 들어가 새 대사가 오면, 남은 단계는 기다리지 않고 바로 접힌다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Step", meta = (ClampMin = "1"))
	float AdvanceTimeout = 90.f;

	/** 가방 같은 창이 열려 있어도 이 줄의 자막과 키 안내를 위에 띄운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Step")
	bool bShowOverWindows = false;

	/** 이 태그를 가진 액터를 화면 목표 마커로 가리킨다. 비우면 지금 목표를 그대로 둔다. 도착하거나 목표가 문이면 열리면 지운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Objective")
	FName ObjectiveTag;

	/** 목표 마커 옆에 붙는 이름이다(예: 쪽문). 비우면 거리만 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Objective")
	FText ObjectiveLabel;

	/** 목표에 이만큼(cm) 다가가면 도착으로 본다. 목표가 부서지는 물체(창문 등)면 거리 대신 부서졌을 때 도착으로 본다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Objective", meta = (ClampMin = "50"))
	float ObjectiveArrivalRadius = 300.f;

	/** 목표에 도착하면 이어서 가리킬 다음 목표 태그다(중간 지점 → 쪽문, 창문 → 문). 비우면 거기서 끝난다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Objective")
	FName ObjectiveNextTag;

	/** 다음 목표의 이름이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Objective")
	FText ObjectiveNextLabel;

	/**
	 * 목표를 끝내면 이어서 띄울 대사 id다(예: 코어를 다 주우면 T16). 그 대사가 다음 목표를 정한다.
	 * ObjectiveTag에 해당하는 액터가 여럿이면(코어 다섯 개) 남은 것 중 가장 가까운 것을 가리키고, 모두 주우면 끝난다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial|Objective")
	FName ObjectiveDoneLine;
};
