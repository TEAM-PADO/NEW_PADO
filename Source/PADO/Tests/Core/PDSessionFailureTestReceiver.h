#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Struct/PDSessionOperationResult.h"
#include "PDSessionFailureTestReceiver.generated.h"

/** @brief 기존 Blueprint Delegate와 코드형 결과가 같은 요청을 통지하는지 관찰합니다. */
UCLASS()
class UPDSessionFailureTestReceiver : public UObject
{
	GENERATED_BODY()

public:
	TArray<FPDSessionOperationResult> SessionResults;
	TArray<FPDSessionOperationResult> FlowResults;
	TArray<FString> LegacyErrors;
	int32 LegacySearchResults = 0;

	UFUNCTION()
	void HandleSession(const FPDSessionOperationResult& Result) { SessionResults.Add(Result); }
	UFUNCTION()
	void HandleFlow(const FPDSessionOperationResult& Result) { FlowResults.Add(Result); }
	UFUNCTION()
	void HandleLegacyOperation(bool bSuccess, const FString& Error) { LegacyErrors.Add(Error); }
	UFUNCTION()
	void HandleLegacyFlow(const FString& Error) { LegacyErrors.Add(Error); }
	UFUNCTION()
	void HandleLegacySearch(bool bSuccess, const TArray<FPDSessionEntry>& Results) { ++LegacySearchResults; }
};
