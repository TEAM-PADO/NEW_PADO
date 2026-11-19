#include "UI/PDUIAudioTuning.h"
#include "UI/PDUISettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "FileHelpers.h"
#include "ScopedTransaction.h"
#include "ToolMenus.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace
{
	const FName TabId(TEXT("PADO.UI.AudioTuning"));
	FDelegateHandle MenusHandle;
	struct FSoundRow
	{
		explicit FSoundRow(USoundWave* Sound):Wave(Sound),SavedVolume(Sound->Volume),SavedPitch(Sound->Pitch){}
		TStrongObjectPtr<USoundWave> Wave;
		float SavedVolume, SavedPitch;
		// A closed/reopened tab must still be able to save an already dirty wave.
		bool Changed() const {return Wave->Volume!=SavedVolume || Wave->Pitch!=SavedPitch || Wave->GetPackage()->IsDirty();}
	};
	class SPDUIAudioTuning final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPDUIAudioTuning){} SLATE_END_ARGS()
		void Construct(const FArguments&)
		{
			for(USoundWave* Wave:PDUIAudioTuning::CollectWaves()) Rows.Add(MakeShared<FSoundRow>(Wave));
			ChildSlot[SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("PIE 실행 중에는 로컬 게임의 UI 믹스로 재생합니다. PIE가 없으면 에디터 미리 듣기를 사용합니다. 음량·피치는 원본 SoundWave 값이며 실제 UI 동작에도 다음 재생부터 적용됩니다.")))]
				+SVerticalBox::Slot().AutoHeight().Padding(8,0)[SNew(STextBlock).Text_Lambda([]{auto* World=PDUIAudioTuning::FindPreviewWorld();return FText::FromString(World?TEXT("출력: PIE 로컬 게임 · 게임 설정의 마스터/UI 음량 적용"):TEXT("출력: 에디터 미리 듣기 · 게임 믹스 확인은 PIE 실행 후 재생"));})]
				+SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[SNew(SSearchBox).OnTextChanged_Lambda([this](const FText& Text){Filter=Text.ToString();RebuildRows();})]
					+SHorizontalBox::Slot().AutoWidth().Padding(8,0)[SNew(SCheckBox).OnCheckStateChanged_Lambda([this](ECheckBoxState State){bRepeat=State==ECheckBoxState::Checked;})[SNew(STextBlock).Text(FText::FromString(TEXT("반복 재생")))]]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("정지"))).OnClicked_Lambda([this]{Stop();return FReply::Handled();})]]
				+SVerticalBox::Slot().AutoHeight().Padding(8,0)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(TEXT("전체 음량 × ")))]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(80)[SNew(SSpinBox<float>).MinValue(0).MaxValue(4).Value_Lambda([this]{return VolumeFactor;}).OnValueChanged_Lambda([this](float V){VolumeFactor=V;})]]
					+SHorizontalBox::Slot().AutoWidth().Padding(8,0).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(TEXT("전체 피치 × ")))]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(80)[SNew(SSpinBox<float>).MinValue(.125f).MaxValue(4).Value_Lambda([this]{return PitchFactor;}).OnValueChanged_Lambda([this](float V){PitchFactor=V;})]]
					+SHorizontalBox::Slot().AutoWidth().Padding(8,0)[SNew(SButton).Text(FText::FromString(TEXT("전체에 배율 적용"))).ToolTipText(FText::FromString(TEXT("검색 여부와 관계없이 모든 UI 사운드의 현재 값에 곱합니다. Ctrl+Z로 한 번에 취소할 수 있습니다."))).OnClicked_Lambda([this]{ApplyAll();return FReply::Handled();})]]
				+SVerticalBox::Slot().FillHeight(1).Padding(8)[SAssignNew(List,SScrollBox)]
				+SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("변경 사운드 저장"))).IsEnabled_Lambda([this]{return HasChanges();}).OnClicked_Lambda([this]{Save();return FReply::Handled();})]
					+SHorizontalBox::Slot().AutoWidth().Padding(8,0)[SNew(SButton).Text(FText::FromString(TEXT("전체 되돌리기"))).OnClicked_Lambda([this]{RevertAll();return FReply::Handled();})]
					+SHorizontalBox::Slot().FillWidth(1).Padding(8,0)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]{return FText::FromString(Status.IsEmpty()?TEXT("닫아도 미저장 편집은 남습니다. 되돌리기는 패널을 열었을 때 또는 이 패널에서 최근 저장한 값으로 복원합니다."):Status);})]]]];
			RebuildRows();
			RegisterActiveTimer(.1f,FWidgetActiveTimerDelegate::CreateSP(this,&SPDUIAudioTuning::UpdatePreview));
			EndPIEHandle=FEditorDelegates::EndPIE.AddLambda([this](bool){Stop();});
		}
		virtual ~SPDUIAudioTuning() override {FEditorDelegates::EndPIE.Remove(EndPIEHandle);Stop();Transaction.Reset();}
	private:
		TArray<TSharedPtr<FSoundRow>> Rows;
		TSharedPtr<SScrollBox> List;
		TWeakObjectPtr<UAudioComponent> Playing;
		TWeakObjectPtr<USoundWave> Current;
		TUniquePtr<FScopedTransaction> Transaction;
		TSet<USoundWave*> TransactionWaves;
		FDelegateHandle EndPIEHandle;
		FString Filter,Status;
		float VolumeFactor=1,PitchFactor=1;
		bool bRepeat=false;
		double NextPlay=0;
		bool HasChanges() const {for(const auto& Row:Rows)if(Row->Changed())return true;return false;}
		void EndEdit(){Transaction.Reset();TransactionWaves.Reset();}
		void BeginEdit(USoundWave& Wave)
		{
			if(!Transaction)Transaction=MakeUnique<FScopedTransaction>(FText::FromString(TEXT("UI 사운드 튜닝")));
			if(!TransactionWaves.Contains(&Wave)){Wave.Modify();TransactionWaves.Add(&Wave);}
		}
		void Change(const TSharedPtr<FSoundRow>& Row,float Value,bool bPitch)
		{
			if((bPitch?Row->Wave->Pitch:Row->Wave->Volume)==Value)return;
			BeginEdit(*Row->Wave);
			PDUIAudioTuning::SetLevels(*Row->Wave,bPitch?Row->Wave->Volume:Value,bPitch?Value:Row->Wave->Pitch);
			if(Current==Row->Wave.Get() && Playing.IsValid() && Playing->GetSound()==Row->Wave.Get() && Playing->IsPlaying())Play(Row->Wave.Get());
		}
		void RebuildRows()
		{
			if(!List)return;
			List->ClearChildren();
			for(const auto& Row:Rows)
			{
				if(!Row->Wave->GetName().Contains(Filter))continue;
				List->AddSlot().Padding(0,4)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text_Lambda([Row]{return FText::FromString(Row->Wave->GetName()+(Row->Changed()?TEXT(" *"):TEXT("")));}).ToolTipText(FText::FromString(Row->Wave->GetPathName()))]
					+SHorizontalBox::Slot().AutoWidth().Padding(4,0)[SNew(SButton).Text(FText::FromString(TEXT("재생"))).OnClicked_Lambda([this,Row]{EndEdit();Play(Row->Wave.Get());return FReply::Handled();})]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(TEXT("음량 ")))]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(95)[SNew(SSpinBox<float>).MinValue(0).MaxValue(TOptional<float>()).MaxSliderValue(2).Delta(.01f).Value_Lambda([Row]{return Row->Wave->Volume;}).OnValueChanged_Lambda([this,Row](float V){Change(Row,V,false);}).OnValueCommitted_Lambda([this](float,ETextCommit::Type){EndEdit();}).OnEndSliderMovement_Lambda([this](float){EndEdit();})]]
					+SHorizontalBox::Slot().AutoWidth().Padding(8,0).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(TEXT("피치 ")))]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(95)[SNew(SSpinBox<float>).MinValue(.125f).MaxValue(4).Delta(.01f).Value_Lambda([Row]{return Row->Wave->Pitch;}).OnValueChanged_Lambda([this,Row](float V){Change(Row,V,true);}).OnValueCommitted_Lambda([this](float,ETextCommit::Type){EndEdit();}).OnEndSliderMovement_Lambda([this](float){EndEdit();})]]
					+SHorizontalBox::Slot().AutoWidth().Padding(8,0)[SNew(SButton).Text(FText::FromString(TEXT("되돌리기"))).OnClicked_Lambda([this,Row]{EndEdit();Change(Row,Row->SavedVolume,false);Change(Row,Row->SavedPitch,true);EndEdit();return FReply::Handled();})]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("에셋"))).OnClicked_Lambda([Row]{GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Row->Wave.Get());return FReply::Handled();})]];
			}
		}
		void Stop(){if(Playing.IsValid() && Playing->GetSound()==Current.Get())Playing->Stop();Current.Reset();Playing.Reset();}
		void Play(USoundWave* Wave)
		{
			if(Playing.IsValid())Playing->Stop();
			Current=Wave;
			Playing=PDUIAudioTuning::PlayPreview(*Wave);
			NextPlay=FPlatformTime::Seconds()+FMath::Max(.15f,Wave->Duration/FMath::Max(.125f,Wave->Pitch))+.2;
		}
		EActiveTimerReturnType UpdatePreview(double,float)
		{
			if(bRepeat && Current.IsValid() && FPlatformTime::Seconds()>=NextPlay && (!Playing.IsValid() || !Playing->IsPlaying()))Play(Current.Get());
			return EActiveTimerReturnType::Continue;
		}
		void ApplyAll(){EndEdit();for(const auto& Row:Rows){const float V=Row->Wave->Volume*VolumeFactor,P=FMath::Clamp(Row->Wave->Pitch*PitchFactor,.125f,4.f);if(V==Row->Wave->Volume && P==Row->Wave->Pitch)continue;BeginEdit(*Row->Wave);PDUIAudioTuning::SetLevels(*Row->Wave,V,P);}EndEdit();if(Current.IsValid())Play(Current.Get());}
		void RevertAll(){EndEdit();for(const auto& Row:Rows)if(Row->Changed()){BeginEdit(*Row->Wave);PDUIAudioTuning::SetLevels(*Row->Wave,Row->SavedVolume,Row->SavedPitch);}EndEdit();if(Current.IsValid())Play(Current.Get());Status=TEXT("음량·피치를 기준 값으로 복원했습니다. 다른 에셋 속성은 변경하지 않았습니다.");}
		void Save()
		{
			EndEdit();TArray<USoundWave*> Changed;
			for(const auto& Row:Rows)if(Row->Changed())Changed.Add(Row->Wave.Get());
			if(PDUIAudioTuning::SaveWaves(Changed))
			{for(const auto& Row:Rows){Row->SavedVolume=Row->Wave->Volume;Row->SavedPitch=Row->Wave->Pitch;}Status=TEXT("변경한 사운드 에셋을 저장했습니다. 이후 게임과 재진입에서도 같은 값을 사용합니다.");}
			else Status=TEXT("저장하지 못한 에셋이 있습니다. 출력 로그를 확인하세요. 편집 값은 유지됩니다.");
		}
	};
}

TArray<USoundWave*> PDUIAudioTuning::CollectWaves()
{
	TArray<USoundWave*> Result;
	for(const auto& Pair:GetDefault<UPDUISettings>()->FeedbackSounds)if(auto* Wave=Cast<USoundWave>(Pair.Value.LoadSynchronous()))Result.AddUnique(Wave);
	// Click/hover and quest notices use the same SoundWave assets through authored styles/WBPs.
	TArray<FAssetData> Assets;
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByPath(TEXT("/Game/PADO/Audio/UI"),Assets,true);
	for(const auto& Asset:Assets)if(Asset.AssetClassPath==USoundWave::StaticClass()->GetClassPathName())if(auto* Wave=Cast<USoundWave>(Asset.GetAsset()))Result.AddUnique(Wave);
	Result.Sort([](const USoundWave& A,const USoundWave& B){return A.GetName()<B.GetName();});
	return Result;
}

bool PDUIAudioTuning::SetLevels(USoundWave& Wave,float Volume,float Pitch)
{
	if(!FMath::IsFinite(Volume) || !FMath::IsFinite(Pitch))return false;
	Volume=FMath::Max(0.f,Volume);Pitch=FMath::Clamp(Pitch,.125f,4.f);
	for(const auto& Pair:{TPair<FName,float>(TEXT("Volume"),Volume),TPair<FName,float>(TEXT("Pitch"),Pitch)})
	{
		auto* Property=FindFProperty<FFloatProperty>(USoundWave::StaticClass(),Pair.Key);
		if(Property->GetPropertyValue_InContainer(&Wave)==Pair.Value)continue;
		Property->SetPropertyValue_InContainer(&Wave,Pair.Value);
		FPropertyChangedEvent Event(Property,EPropertyChangeType::ValueSet);Wave.PostEditChangeProperty(Event);Wave.MarkPackageDirty();
	}
	return true;
}

UWorld* PDUIAudioTuning::FindPreviewWorld()
{
	if(GEngine)for(const FWorldContext& Context:GEngine->GetWorldContexts())
		if(Context.WorldType==EWorldType::PIE && Context.World() && Context.World()->GetNetMode()!=NM_DedicatedServer)
			if(const auto* PC=Context.World()->GetFirstPlayerController();PC && PC->IsLocalController())return Context.World();
	return nullptr;
}

bool PDUIAudioTuning::SaveWaves(const TArray<USoundWave*>& Waves)
{
	TArray<UPackage*> Packages;
	for(auto* Wave:Waves)if(IsValid(Wave) && !Wave->HasAnyFlags(RF_Transient))Packages.AddUnique(Wave->GetPackage());
	return UEditorLoadingAndSavingUtils::SavePackages(Packages,true);
}
UAudioComponent* PDUIAudioTuning::PlayPreview(USoundWave& Wave)
{
	if(auto* World=FindPreviewWorld())return UGameplayStatics::SpawnSound2D(World,&Wave);
	return GEditor?GEditor->PlayPreviewSound(&Wave):nullptr;
}
TSharedRef<SWidget> PDUIAudioTuning::CreatePanel(){return SNew(SPDUIAudioTuning);}
void PDUIAudioTuning::Open(){FGlobalTabmanager::Get()->TryInvokeTab(TabId);}
void PDUIAudioTuning::Register()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId,FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&){return SNew(SDockTab).TabRole(ETabRole::NomadTab)[CreatePanel()];})).SetDisplayName(FText::FromString(TEXT("PADO UI 사운드 튜닝"))).SetMenuType(ETabSpawnerMenuType::Hidden);
	MenusHandle=UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]
	{
		FToolMenuOwnerScoped Owner(TabId);
		auto& Section=UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"))->FindOrAddSection(TEXT("PADO"));
		Section.AddMenuEntry(TEXT("PADOUIAudioTuning"),FText::FromString(TEXT("PADO UI 사운드 튜닝")),FText::FromString(TEXT("UI 사운드 청음 및 SoundWave 음량·피치 저장")),FSlateIcon(),FUIAction(FExecuteAction::CreateStatic(&PDUIAudioTuning::Open)));
	}));
}
void PDUIAudioTuning::Unregister()
{
	UToolMenus::UnRegisterStartupCallback(MenusHandle);
	if(const auto Tab=FGlobalTabmanager::Get()->FindExistingLiveTab(TabId))Tab->RequestCloseTab();
	UToolMenus::UnregisterOwner(TabId);FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
}
