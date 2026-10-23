#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Struct/PDSessionOperationResult.h"
#include "PDSessionFailureTestReceiver.generated.h"

/** @brief 코드형 결과와 유지 중인 일반 흐름 실패 이벤트의 통지를 관찰합니다. */
UCLASS()
class UPDSessionFailureTestReceiver : public UObject
{
	GENERATED_BODY()

public:
	TArray<FPDSessionOperationResult> SessionResults;
	TArray<FPDSessionOperationResult> FlowResults;
	TArray<FString> LegacyErrors;

	UFUNCTION()
	void HandleSession(const FPDSessionOperationResult& Result) { SessionResults.Add(Result); }
	UFUNCTION()
	void HandleFlow(const FPDSessionOperationResult& Result) { FlowResults.Add(Result); }
	UFUNCTION()
	void HandleLegacyFlow(const FString& Error) { LegacyErrors.Add(Error); }
};
