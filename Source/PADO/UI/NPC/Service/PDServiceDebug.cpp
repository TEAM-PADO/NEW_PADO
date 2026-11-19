// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Service/PDServiceRequestSubsystem.h"

#if !UE_BUILD_SHIPPING

#include "Engine/LocalPlayer.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "HAL/IConsoleManager.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"

namespace PDServiceDebug
{
	/** 서버 서비스 처리가 붙기 전에 NPC 창의 요청·결과 표시를 확인하는 개발용 명령입니다. */
	const TCHAR* FakeUsage = TEXT("PD.Service.Fake <Off|Silent|Success|ResultCode> [None|Inventory|Stash] [None|Pending|Saved|Failed|Retrying] [DelaySeconds]");
	const TCHAR* RequestUsage = TEXT("PD.Service.Request <Buy|Sell|Craft|CoreCraft|QuestAccept|QuestSubmit|ResearchUpgrade|SaveRetry|Retry> [TargetTag] [Quantity] [NpcId]");

	template <typename EnumType>
	bool ParseEnum(const FString& Text, EnumType& OutValue)
	{
		const int64 Value = StaticEnum<EnumType>()->GetValueByNameString(Text);
		if (Value == INDEX_NONE)
		{
			return false;
		}
		OutValue = static_cast<EnumType>(Value);
		return true;
	}

	void Fake(const TArray<FString>& Args)
	{
		UPDServiceRequestSubsystem::FFakeResponse& Fake = UPDServiceRequestSubsystem::FakeResponse;
		if (Args.IsEmpty())
		{
			UE_LOG(LogPDUI, Display, TEXT("%s (now %s)"), FakeUsage, Fake.bEnabled ? *UEnum::GetValueAsString(Fake.Code) : TEXT("Off"));
			return;
		}
		if (Args[0].Equals(TEXT("Off"), ESearchCase::IgnoreCase))
		{
			Fake = UPDServiceRequestSubsystem::FFakeResponse();
			UE_LOG(LogPDUI, Display, TEXT("PD.Service.Fake: off"));
			return;
		}
		UPDServiceRequestSubsystem::FFakeResponse Next;
		Next.bEnabled = true;
		Next.bSilent = Args[0].Equals(TEXT("Silent"), ESearchCase::IgnoreCase);
		if ((!Next.bSilent && !ParseEnum(Args[0], Next.Code))
			|| (Args.IsValidIndex(1) && !ParseEnum(Args[1], Next.Delivery))
			|| (Args.IsValidIndex(2) && !ParseEnum(Args[2], Next.SaveState)))
		{
			UE_LOG(LogPDUI, Warning, TEXT("%s"), FakeUsage);
			return;
		}
		if (Args.IsValidIndex(3))
		{
			Next.Delay = FMath::Max(FCString::Atof(*Args[3]), 0.f);
		}
		Fake = Next;
		UE_LOG(LogPDUI, Display, TEXT("PD.Service.Fake: %s, %s, %s, %.2fs"), Next.bSilent ? TEXT("Silent") : *UEnum::GetValueAsString(Next.Code),
			*UEnum::GetValueAsString(Next.Delivery), *UEnum::GetValueAsString(Next.SaveState), Next.Delay);
	}

	void Request(const TArray<FString>& Args, UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		const ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
		UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
		UPDServiceViewModel* Service = UI ? UI->FindOrCreateViewModel<UPDServiceViewModel>() : nullptr;
		if (!Service || Args.IsEmpty())
		{
			UE_LOG(LogPDUI, Display, TEXT("%s"), RequestUsage);
			return;
		}
		if (Args[0].Equals(TEXT("Retry"), ESearchCase::IgnoreCase))
		{
			const FPDServiceResult Receipt = Service->Retry();
			UE_LOG(LogPDUI, Display, TEXT("PD.Service.Request Retry: %s #%lld"), *UEnum::GetValueAsString(Receipt.Code), Receipt.RequestId);
			return;
		}
		FPDServiceRequest Request;
		if (!ParseEnum(Args[0], Request.Service))
		{
			UE_LOG(LogPDUI, Warning, TEXT("%s"), RequestUsage);
			return;
		}
		if (Args.IsValidIndex(1))
		{
			Request.TargetId = FGameplayTag::RequestGameplayTag(FName(*Args[1]), false);
		}
		Request.Quantity = Args.IsValidIndex(2) ? FMath::Max(FCString::Atoi(*Args[2]), 1) : 1;
		Request.NpcId = Args.IsValidIndex(3) ? FName(*Args[3]) : NAME_None;
		if (Controller)
		{
			if (const UPDServiceComponent* Server = Controller->FindComponentByClass<UPDServiceComponent>()) Request.ViewRevision = Server->GetRuntimeState().Revision;
		}
		const FPDServiceResult Receipt = Service->Request(Request);
		UE_LOG(LogPDUI, Display, TEXT("PD.Service.Request %s: %s #%lld"), *UEnum::GetValueAsString(Request.Service),
			*UEnum::GetValueAsString(Receipt.Code), Receipt.RequestId);
	}

	FAutoConsoleCommand FakeCommand(TEXT("PD.Service.Fake"),
		TEXT("NPC 서비스 결과를 가짜로 답합니다(개발용, 서버 처리 연결 전 확인)."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Fake));

	FAutoConsoleCommandWithWorldAndArgs RuntimeCommand(TEXT("PD.Service.Runtime"),
		TEXT("Authority-only session test state: <Money> [UnlockItemTag]. Not persisted. No client cheat RPC."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
			int64 Money = -1;
			const bool bMoneyValid = !Args.IsEmpty() && LexTryParseString(Money, *Args[0]);
			const FGameplayTag Unlock = Args.IsValidIndex(1) ? FGameplayTag::RequestGameplayTag(FName(*Args[1]), false) : FGameplayTag();
			const bool bApplied = Service && bMoneyValid && (!Args.IsValidIndex(1) || Unlock.IsValid()) && Service->SetDebugRuntimeState(Money, Unlock);
			UE_LOG(LogPDUI, Display, TEXT("PD.Service.Runtime applied=%d (session-only, not saved)"), bApplied);
		}));

	void GiveMoney(const TArray<FString>& Args, UWorld* World)
	{
		int64 Amount = 0;
		if (Args.Num() != 1 || !LexTryParseString(Amount, *Args[0]) || Amount <= 0)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Usage: PD.Service.GiveMoney <PositiveAmount>"));
			return;
		}

		APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		UPDServiceComponent* Service = Controller && Controller->IsLocalController()
			? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
		if (!Service || !Controller->HasAuthority())
		{
			UE_LOG(LogPDUI, Warning, TEXT("PD.Service.GiveMoney requires a local host with an NPC service component."));
			return;
		}

		const int64 PreviousMoney = Service->GetRuntimeState().Money;
		if (PreviousMoney > MAX_int64 - Amount || !Service->SetDebugRuntimeState(PreviousMoney + Amount))
		{
			UE_LOG(LogPDUI, Warning, TEXT("PD.Service.GiveMoney rejected. Balance remains %lld."), PreviousMoney);
			return;
		}
		UE_LOG(LogPDUI, Display, TEXT("PD.Service.GiveMoney +%lld -> %lld"), Amount, Service->GetRuntimeState().Money);
	}

	FAutoConsoleCommandWithWorldAndArgs GiveMoneyCommand(TEXT("PD.Service.GiveMoney"),
		TEXT("Adds money to the local host's runtime wallet: PD.Service.GiveMoney <PositiveAmount>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GiveMoney));

	FAutoConsoleCommandWithWorldAndArgs FakeCoreCommand(TEXT("PD.Service.FakeCore"),
		TEXT("Authority-only stand-in for core saving: <1|0>. 1 restores the current values and accepts every committed trade (저장 대기)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
			const bool bEnable = Args.IsEmpty() || Args[0] != TEXT("0");
			const bool bApplied = Service && Service->SetDebugFakeCore(bEnable);
			UE_LOG(LogPDUI, Display, TEXT("PD.Service.FakeCore %d applied=%d"), bEnable, bApplied);
		}));

	FAutoConsoleCommandWithWorldAndArgs SaveStateCommand(TEXT("PD.Service.SaveState"),
		TEXT("Authority-only fake file-save state for the newest accepted trade: <Pending|Saved|Failed>. Needs PD.Service.FakeCore 1."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
			EPDServiceFileSaveState State = EPDServiceFileSaveState::NotScheduled;
			const bool bParsed = !Args.IsEmpty() && ParseEnum(Args[0], State);
			const bool bApplied = Service && bParsed && Service->SendDebugFileSaveState(State);
			UE_LOG(LogPDUI, Display, TEXT("PD.Service.SaveState %s applied=%d"), Args.IsEmpty() ? TEXT("") : *Args[0], bApplied);
		}));

	FAutoConsoleCommandWithWorldAndArgs RequestCommand(TEXT("PD.Service.Request"),
		TEXT("첫 로컬 플레이어로 NPC 서비스 요청을 보냅니다(개발용). Retry는 시간이 지난 요청을 다시 보냅니다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Request));
}

#endif
