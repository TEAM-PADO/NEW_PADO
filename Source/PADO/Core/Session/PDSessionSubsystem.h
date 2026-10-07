#pragma once

#include "CoreMinimal.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "Core/Session/Struct/PDSessionSettings.h"
#include "PDSessionSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDSessionOperationComplete, bool, bSuccess, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDSessionJoinComplete, bool, bSuccess, const FString&, ConnectString);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDSessionSearchComplete, bool, bSuccess, const TArray<FPDSessionEntry>&, Sessions);

/**
 * Owns PADO's asynchronous OnlineSubsystem session operations.
 *
 * This subsystem does not perform map travel or approve station and raid rules.
 * UPDGameFlowSubsystem and server GameModes consume its completion events.
 */
UCLASS()
class PADO_API UPDSessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Creates an advertised PADO listen-server session. Passwords are not OSS session settings. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void CreateSession(const FPDSessionSettings& Settings);

	/** Finds advertised PADO sessions, including password-protected rooms, for the supplied product identifier. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void FindSessions(const FString& ProductId, int32 MaxResults = 50);

	/** Joins one of the entries supplied by OnFindComplete. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void JoinSession(const FBlueprintSessionResult& SessionResult);

	/** Destroys the local named game session. Call only after game-flow save completion. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void DestroySession();

	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	bool IsOperationInProgress() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	bool IsCurrentSessionFull() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	bool HasActiveSession() const;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionOperationComplete OnCreateComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionJoinComplete OnJoinComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionOperationComplete OnDestroyComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionSearchComplete OnFindComplete;

private:
	enum class EOperation : uint8
	{
		None,
		Creating,
		Joining,
		Destroying,
		Finding
	};

	IOnlineSessionPtr SessionInterface;
	TSharedPtr<FOnlineSessionSearch> ActiveSearch;
	FPDSessionSettings PendingCreateSettings;
	FBlueprintSessionResult PendingJoinResult;
	FString PendingSearchProductId;
	bool bCreateAfterDestroy = false;
	bool bJoinAfterDestroy = false;
	EOperation Operation = EOperation::None;
	FDelegateHandle CreateHandle;
	FDelegateHandle JoinHandle;
	FDelegateHandle DestroyHandle;
	FDelegateHandle FindHandle;

	void BeginCreate(const FPDSessionSettings& Settings);
	void FailCreate(const FString& Error);
	void FailJoin(const FString& Error);
	ULocalPlayer* GetLocalPlayer() const;
	void HandleCreateComplete(FName SessionName, bool bSuccess);
	void HandleJoinComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result);
	void HandleDestroyComplete(FName SessionName, bool bSuccess);
	void HandleFindComplete(bool bSuccess);
};
