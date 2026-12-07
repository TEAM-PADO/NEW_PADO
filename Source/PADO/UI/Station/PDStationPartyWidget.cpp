// Copyright PADO. All Rights Reserved.
#include "UI/Station/PDStationPartyWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#if WITH_PD_STEAM_PORTRAITS
#include "SteamSharedModule.h"
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#endif

UTexture2D* UPDPartyPortraitCache::FindPortrait(const APlayerState* Player)
{
	if (!Player) return nullptr;
	const auto Id=Player->GetUniqueId().GetUniqueNetId();
	if (!Id.IsValid() || Id->GetType()!=FName(TEXT("STEAM"))) return nullptr;
	const FString Key=Id->ToString();
	if (const auto* Found=Portraits.Find(Key)) return Found->Get();
	const double Now=FPlatformTime::Seconds();
	if (NextAttempt.FindRef(Key)>Now) return nullptr;
	NextAttempt.Add(Key,Now+2.0);
#if WITH_PD_STEAM_PORTRAITS
	uint64 Number=0;
	if (!LexTryParseString(Number,*Key) || LexToString(Number)!=Key || !FSteamSharedModule::IsAvailable()
		|| !FSteamSharedModule::Get().AreSteamDllsLoaded()) return nullptr;
	ISteamFriends* Friends=SteamFriends(); ISteamUtils* Utils=SteamUtils();
	const CSteamID SteamId(Number);
	if (!Friends || !Utils || !SteamId.IsValid() || !SteamId.BIndividualAccount()) return nullptr;
	Friends->RequestUserInformation(SteamId,false);
	const int Image=Friends->GetMediumFriendAvatar(SteamId);
	uint32 Width=0,Height=0;
	if (Image<=0 || !Utils->GetImageSize(Image,&Width,&Height) || Width==0 || Height==0 || Width>256 || Height>256) return nullptr;
	TArray<uint8> Pixels; Pixels.SetNumUninitialized(Width*Height*4);
	if (!Utils->GetImageRGBA(Image,Pixels.GetData(),Pixels.Num())) return nullptr;
	auto* Texture=UTexture2D::CreateTransient(Width,Height,PF_R8G8B8A8);
	if (!Texture || !Texture->GetPlatformData()) return nullptr;
	void* Destination=Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Destination,Pixels.GetData(),Pixels.Num());
	Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
	Texture->SRGB=true; Texture->NeverStream=true; Texture->AddressX=TA_Clamp; Texture->AddressY=TA_Clamp;
	Texture->UpdateResource();
	if (Portraits.Num()>=32) Portraits.Reset();
	Portraits.Add(Key,Texture); NextAttempt.Remove(Key);
	return Texture;
#else
	return nullptr;
#endif
}

void UPDStationMemberWidget::SetMember(const FPDStationMemberView& Member)
{
	MemberPlayer=Member.PlayerState;
	Text_MemberName->SetText(Member.Name);
	Text_MemberName->SetToolTipText(Member.Name);
	if (Image_ReadyOn && Image_ReadyOff)
	{
		// 준비 여부는 오른쪽 체크·빈 동그라미가 보여 주고, 아래 줄에는 방장·나 같은 역할만 적는다.
		const bool bReady=Member.bReady && !Member.bLeaving;
		Image_ReadyOn->SetVisibility(bReady?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
		Image_ReadyOff->SetVisibility(bReady?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
		TArray<FText> Tags;
		if (Member.bLeaving) Tags.Add(NSLOCTEXT("PADO.Party","Leaving","나가는 중"));
		if (Member.bHost) Tags.Add(NSLOCTEXT("PADO.Party","HostTag","방장"));
		if (Member.bLocal) Tags.Add(NSLOCTEXT("PADO.Party","SelfTag","나"));
		Text_MemberReady->SetText(FText::Join(NSLOCTEXT("PADO.Party","TagSeparator"," · "),Tags));
		Text_MemberReady->SetVisibility(Tags.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	}
	else Text_MemberReady->SetText(Member.bLeaving ? NSLOCTEXT("PADO.Party","Leaving","나가는 중")
		: FText::Format(NSLOCTEXT("PADO.Party","MemberState","{0}{1}{2}"),
			Member.bHost ? NSLOCTEXT("PADO.Party","Host","방장 · ") : FText::GetEmpty(),
			Member.bLocal ? NSLOCTEXT("PADO.Party","Self","나 · ") : FText::GetEmpty(),
			Member.bReady ? NSLOCTEXT("PADO.Party","Ready","준비 완료") : NSLOCTEXT("PADO.Party","NotReady","준비 전")));
	RefreshPortrait();
}

void UPDStationMemberWidget::RefreshPortrait()
{
	UTexture2D* Texture=nullptr;
	if (auto* Instance=GetGameInstance()) Texture=Instance->GetSubsystem<UPDPartyPortraitCache>()->FindPortrait(MemberPlayer);
	if (auto* Material=Image_Avatar->GetDynamicMaterial())
	{
		Material->SetScalarParameterValue(TEXT("HasAvatar"),Texture?1.f:0.f);
		if (Texture) Material->SetTextureParameterValue(TEXT("Avatar"),Texture);
	}
	PortraitRetry=2.f;
}

void UPDStationMemberWidget::NativeTick(const FGeometry& Geometry,const float Delta)
{
	Super::NativeTick(Geometry,Delta);
	PortraitRetry-=Delta;
	if (PortraitRetry<=0.f) RefreshPortrait();
}

UPDStationPartyWidget::UPDStationPartyWidget(const FObjectInitializer& Initializer):Super(Initializer)
{
	bIsBackHandler=true;
}
void UPDStationPartyWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Button_Close->OnClicked().AddWeakLambda(this,[this]{DeactivateWidget();});
}
void UPDStationPartyWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Player=GetOwningLocalPlayer()) if (auto* UI=Player->GetSubsystem<UPDUISubsystem>())
	{
		Model=UI->FindStationViewModel();
		if (Model) Changed=Model->OnStationViewChanged.AddUObject(this,&ThisClass::Refresh);
	}
	Refresh();
}
void UPDStationPartyWidget::NativeDestruct()
{
	if (Model) Model->OnStationViewChanged.Remove(Changed);
	Changed.Reset(); Model=nullptr;
	Super::NativeDestruct();
}
void UPDStationPartyWidget::Refresh()
{
	if (Model) SetMembers(Model->GetMembers());
	else Text_Count->SetText(NSLOCTEXT("PADO.Party","Waiting","원정대 정보 확인 중"));
}
void UPDStationPartyWidget::SetMembers(const TArray<FPDStationMemberView>& Members)
{
	Panel_Members->ClearChildren();
	Text_Count->SetText(FText::Format(NSLOCTEXT("PADO.Party","Count","원정대 · {0}명"),FText::AsNumber(Members.Num())));
	if (!MemberRowClass) return;
	for (const auto& Member:Members)
	{
		auto* Row=CreateWidget<UPDStationMemberWidget>(this,MemberRowClass);
		Row->SetMember(Member);
		Panel_Members->AddChildToVerticalBox(Row)->SetPadding(UPDUITheme::Get()->PartyRowPadding);
	}
}
bool UPDStationPartyWidget::HandleScreenBackAction() { DeactivateWidget(); return true; }
UWidget* UPDStationPartyWidget::NativeGetDesiredFocusTarget() const { return Button_Close; }
