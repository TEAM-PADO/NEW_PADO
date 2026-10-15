#pragma once

#include "CoreMinimal.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "PDProfileSlotTestReceiver.generated.h"

/** 실제 BlueprintAssignable 이벤트의 요청 ID·결과·중복 통지를 관찰하는 자동화 수신자입니다. */
UCLASS()
class UPDProfileSlotTestReceiver : public UObject
{
	GENERATED_BODY()

public:
	TArray<FPDProfileOperationResult> Results;
	TArray<FPDProfileSaveResult> Saves;
	TWeakObjectPtr<UPDProfileSubsystem> Profile;
	EPDProfileResultCode ReentrantCode = EPDProfileResultCode::Success;

	UFUNCTION()
	void HandleOperation(const FPDProfileOperationResult& Result)
	{
		Results.Add(Result);
		if (Profile.IsValid())
		{
			ReentrantCode = Profile->RequestQueryProfileSlots().Code;
		}
	}

	UFUNCTION()
	void HandleSave(const FPDProfileSaveResult& Result)
	{
		Saves.Add(Result);
	}
};
