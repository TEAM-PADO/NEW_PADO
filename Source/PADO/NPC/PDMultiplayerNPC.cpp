// Copyright PADO. All Rights Reserved.

#include "NPC/PDMultiplayerNPC.h"

#include "Character/PDCharacterBase.h"
#include "CommonActivatableWidget.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/PlayerController.h"
#include "UI/FrontEnd/PDMultiplayerWidget.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace PDMultiplayerNPC
{
	const TCHAR* const MeshPath = TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin");
	constexpr float CapsuleRadius = 34.f;
	constexpr float CapsuleHalfHeight = 88.f;
}

APDMultiplayerNPC::APDMultiplayerNPC()
{
	PrimaryActorTick.bCanEverTick = false;

	Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
	Body->InitCapsuleSize(PDMultiplayerNPC::CapsuleRadius, PDMultiplayerNPC::CapsuleHalfHeight);
	// 플레이어가 통과하지 않고, 상호작용 Sweep(Visibility)에도 걸리게 막는다.
	Body->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	RootComponent = Body;

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Body);
	Mesh->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -PDMultiplayerNPC::CapsuleHalfHeight), FRotator(0.f, -90.f, 0.f));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(PDMultiplayerNPC::MeshPath);
	if (MeshAsset.Succeeded())
	{
		Mesh->SetSkeletalMesh(MeshAsset.Object);
	}
}

bool APDMultiplayerNPC::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return Context.Instigator != nullptr;
}

bool APDMultiplayerNPC::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	APlayerController* PlayerController = Context.Instigator ? Cast<APlayerController>(Context.Instigator->GetController()) : nullptr;
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		// 서버에서 원격 클라이언트의 화면은 열 수 없다. 거점은 혼자 쓰므로 이 경우는 무시한다.
		UE_LOG(LogPDUI, Log, TEXT("%s: multiplayer screen opens only for the local player."), *GetName());
		return false;
	}

	ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();
	UPDUISubsystem* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const UPDPrimaryLayoutWidget* Layout = UI ? UI->GetPrimaryLayout() : nullptr;
	if (!Layout)
	{
		return false;
	}
	// 다른 창이 열려 있으면 그 창을 먼저 닫게 둔다. 같은 창이 겹쳐 열리지 않는다.
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Modal })
	{
		const UCommonActivatableWidgetContainerBase* Stack = Layout->GetLayerStack(Layer);
		if (Stack && Stack->GetActiveWidget())
		{
			return false;
		}
	}
	TSubclassOf<UCommonActivatableWidget> Class = ScreenClass.LoadSynchronous();
	if (!Class)
	{
		Class = GetDefault<UPDUISettings>()->MultiplayerClass.LoadSynchronous();
	}
	if (!Class)
	{
		Class = UPDMultiplayerWidget::StaticClass();
	}
	return UI->PushWidgetToLayer(EPDUILayer::Menu, Class) != nullptr;
}
