// Copyright PADO. All Rights Reserved.

#include "NPC/PDServiceNPC.h"

#include "Character/PDCharacterBase.h"
#include "NPC/PDNPCPromptComponent.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/PDUISettings.h"
#include "Components/ArrowComponent.h"

APDServiceNPC::APDServiceNPC()
{
	Prompt->NameKey = GetRoleNameKey(EPDServiceNPCRole::Blacksmith);
	ConversationCameraAnchor = CreateDefaultSubobject<UArrowComponent>(TEXT("ConversationCameraAnchor"));
	ConversationCameraAnchor->SetupAttachment(RootComponent);
	// NPC 정면에서 바라보되 화면 오른쪽 UI를 위해 인물을 왼쪽으로 둔다.
	ConversationCameraAnchor->SetRelativeLocationAndRotation(FVector(280.f, -160.f, 45.f), FRotator(-7.f, 180.f, 0.f));
}

const USceneComponent* APDServiceNPC::GetConversationCameraAnchor() const
{
	return ConversationCameraAnchor;
}

void APDServiceNPC::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// 맵에 놓은 뒤 데이터 행을 바꿔도 이름표가 따라간다.
	RefreshNameTag();
}

void APDServiceNPC::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (GetNetMode() != NM_DedicatedServer)
	{
		// 배치된 NPC는 패키징 실행에서 OnConstruction을 다시 거치지 않는다.
		// Text()의 FindOrFullyLoad로 ST_NPC 로딩을 마친 뒤 저장된 조합 문구를 새로 만든다.
		// Prompt의 BeginPlay가 이름표 위젯에 값을 넣기 전에 끝내야 한다.
		RefreshNameTag();
	}
}

const FPDNPCData* APDServiceNPC::GetData() const
{
	return Data.DataTable && !Data.RowName.IsNone() ? Data.DataTable->FindRow<FPDNPCData>(Data.RowName, TEXT("APDServiceNPC"), false) : nullptr;
}

void APDServiceNPC::SetData(const UDataTable* Table, const FName RowName)
{
	Data.DataTable = Table;
	Data.RowName = RowName;
	RefreshNameTag();
}

EPDServiceNPCRole APDServiceNPC::GetServiceRole() const
{
	const FPDNPCData* Row = GetData();
	return Row ? Row->Role : EPDServiceNPCRole::Blacksmith;
}

const TCHAR* APDServiceNPC::GetRoleNameKey(const EPDServiceNPCRole InRole)
{
	switch (InRole)
	{
	case EPDServiceNPCRole::Supplier: return TEXT("NPC.Supplier.Name");
	case EPDServiceNPCRole::CoreSpecialist: return TEXT("NPC.CoreSpecialist.Name");
	case EPDServiceNPCRole::Blacksmith:
	default: return TEXT("NPC.Blacksmith.Name");
	}
}

FText APDServiceNPC::MakeNameTag(const FPDNPCData& InData)
{
	const FText RoleName = UPDInteractionPromptWidget::Text(GetRoleNameKey(InData.Role));
	return InData.DisplayName.IsEmpty()
		? RoleName
		: FText::Format(UPDInteractionPromptWidget::Text(TEXT("NPC.NameFormat")), InData.DisplayName, RoleName);
}

FText APDServiceNPC::GetNameTag() const
{
	const FPDNPCData* Row = GetData();
	return Row ? MakeNameTag(*Row) : UPDInteractionPromptWidget::Text(GetRoleNameKey(GetServiceRole()));
}

void APDServiceNPC::RefreshNameTag()
{
	Prompt->NameKey = GetRoleNameKey(GetServiceRole());
	const FPDNPCData* Row = GetData();
	Prompt->DisplayName = Row ? MakeNameTag(*Row) : FText::GetEmpty();
}

bool APDServiceNPC::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	if (!Context.Instigator || !Context.Instigator->IsAlive() || !UPDInventoryCommandComponent::FindForPawn(Context.Instigator))
	{
		return false;
	}
	// NPC는 공통 손 닿는 거리보다 가까이(설정값) 와야 대화할 수 있다.
	const UPDInteractionComponent* Interaction = Context.Instigator->GetInteractionComponent();
	const float Distance = Interaction ? Interaction->GetDistanceToTarget(this) : FVector::Dist(Context.Instigator->GetActorLocation(), GetActorLocation());
	return Distance <= GetDefault<UPDUISettings>()->NPCInteractDistance;
}

bool APDServiceNPC::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	// 서버에서만 불린다. 출격 준비·거리 검사는 명령 컴포넌트가 한다.
	UPDInventoryCommandComponent* Commands = Context.Instigator ? UPDInventoryCommandComponent::FindForPawn(Context.Instigator) : nullptr;
	return HasAuthority() && Commands && Commands->ServerOpenService(this);
}
