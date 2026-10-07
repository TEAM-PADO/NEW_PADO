#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "TPSCharacterBase.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "UObject/Package.h"

namespace PDCharacterTestUtils
{
	/**
	 * 플레이어의 ASC를 가진 PlayerState를 만든다.
	 *
	 * 액터 초기화를 거치지 않은 World에서는 스폰해도 InitializeComponent가
	 * 돌지 않는다. 그러면 ASC가 PlayerState의 Attribute Set을 수집하지 못하므로,
	 * 실제 스폰과 같은 상태가 되도록 한 번 부른다.
	 */
	inline APDPlayerState* SpawnPlayerState(UWorld* World)
	{
		APDPlayerState* PlayerState =
			World ? World->SpawnActor<APDPlayerState>() : nullptr;
		if (PlayerState && !World->AreActorsInitialized())
		{
			PlayerState->InitializeComponents();
		}
		return PlayerState;
	}

	/**
	 * PlayerState를 연결한 플레이어 캐릭터를 만든다.
	 *
	 * 실제 게임처럼 ASC는 PlayerState가 소유하고 캐릭터는 아바타가 된다.
	 * 컨트롤러는 붙이지 않는다. 빙의 경계를 거치는 연결은
	 * PADO.Character.AbilitySystem 테스트가 따로 검증한다.
	 */
	inline ATPSCharacterBase* SpawnPlayerCharacter(
		UWorld* World,
		const FVector& Location = FVector::ZeroVector,
		const FRotator& Rotation = FRotator::ZeroRotator)
	{
		if (!World)
		{
			return nullptr;
		}

		ATPSCharacterBase* Character =
			World->SpawnActor<ATPSCharacterBase>(Location, Rotation);
		APDPlayerState* PlayerState = SpawnPlayerState(World);
		if (!Character || !PlayerState)
		{
			return nullptr;
		}

		Character->SetPlayerState(PlayerState);
		Character->InitializeAbilitySystem(
			PlayerState->GetPDAbilitySystemComponent(),
			PlayerState);
		return Character;
	}

	/**
	 * 몸의 인벤토리가 이 정의들로 만든 카탈로그를 쓰게 한다. 플레이어가 주운 무기는 장착칸을
	 * 거치는데, 테스트 World에는 게임 인스턴스가 없어 카탈로그를 직접 줘야 한다.
	 */
	inline bool GiveItemCatalog(ATPSCharacterBase* Character, const TArray<UPDItemDefinition*>& Definitions)
	{
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Character);
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>(GetTransientPackage());
		FString Error;
		if (!Inventory || !Catalog->Initialize(Definitions, Error))
		{
			return false;
		}
		Inventory->SetCatalogOverride(Catalog);
		return true;
	}

	/**
	 * 손 소켓을 가진 메시를 붙여 아이템을 들 수 있게 한다. 테스트 캐릭터에는
	 * 스켈레탈 메시 소켓이 없으므로 정적 메시 소켓으로 대신한다.
	 */
	inline bool ConfigureHolderSocket(ATPSCharacterBase* Holder)
	{
		if (!Holder)
		{
			return false;
		}

		UStaticMesh* HandMeshAsset = NewObject<UStaticMesh>(Holder);
		UStaticMeshSocket* HandSocket = NewObject<UStaticMeshSocket>(HandMeshAsset);
		HandSocket->SocketName = TEXT("HandItem");
		HandMeshAsset->Sockets.Add(HandSocket);

		UStaticMeshComponent* HandMesh = NewObject<UStaticMeshComponent>(Holder);
		HandMesh->SetupAttachment(Holder->GetRootComponent());
		HandMesh->SetStaticMesh(HandMeshAsset);
		HandMesh->RegisterComponent();
		return Holder->GetHeldItemComponent()->ConfigureAttachment(
			HandMesh,
			TEXT("HandItem"));
	}
}

#endif
