// Copyright PADO. All Rights Reserved.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "HAL/IConsoleManager.h"
#include "PADO/Inventory/PDInventoryComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDInventoryDebug, Log, All);

namespace PDInventoryDebug
{
	/** 호스트(서버) 첫 플레이어의 가방에 아이템을 만든다. UI·거래 시험용이다. */
	void GiveItem(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.IsEmpty())
		{
			UE_LOG(LogPDInventoryDebug, Warning, TEXT("Usage: PD.Inventory.Give <ItemTag> [Quantity] [stash]"));
			return;
		}
		const FGameplayTag ItemId = FGameplayTag::RequestGameplayTag(FName(*Args[0]), false);
		const int32 Quantity = Args.IsValidIndex(1) ? FMath::Max(FCString::Atoi(*Args[1]), 1) : 1;
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		UPDInventoryComponent* Inventory = Controller ? UPDInventoryComponent::FindForPawn(Controller->GetPawn()) : nullptr;
		if (!ItemId.IsValid() || !Inventory || !Inventory->GetOwner()->HasAuthority())
		{
			UE_LOG(LogPDInventoryDebug, Warning, TEXT("PD.Inventory.Give: needs a valid item tag and the host's own body (tag=%s)."), *Args[0]);
			return;
		}
		// 세 번째 인자가 stash면 개인 창고에 만든다.
		const bool bStash = Args.IsValidIndex(2) && Args[2].Equals(TEXT("stash"), ESearchCase::IgnoreCase);
		const EPDItemContainerResult Result = bStash ? Inventory->ServerCreateInStash(ItemId, Quantity) : Inventory->ServerCreateItem(ItemId, Quantity);
		UE_LOG(LogPDInventoryDebug, Display, TEXT("PD.Inventory.Give %s x%d%s -> %s"), *ItemId.ToString(), Quantity, bStash ? TEXT(" (stash)") : TEXT(""),
			*UEnum::GetValueAsString(Result));
	}

	FAutoConsoleCommandWithWorldAndArgs GiveCommand(
		TEXT("PD.Inventory.Give"),
		TEXT("호스트 가방(또는 창고)에 아이템을 만든다(개발용): PD.Inventory.Give <ItemTag> [Quantity] [stash]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GiveItem));
}

#endif
