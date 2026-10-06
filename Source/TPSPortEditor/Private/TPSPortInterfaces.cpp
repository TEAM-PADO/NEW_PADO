#include "TPSPortLocomotionLibrary.h"

#include "TPSAnimInstance.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CastByteToEnum.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet/KismetNodeHelperLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UnrealType.h"

namespace
{
FString InterfaceReport(const TSharedRef<FJsonObject>& Report)
{
    FString Text;
    FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Text));
    return Text;
}
}

FString UTPSPortLocomotionLibrary::MigrateGASPInterfaces(UAnimBlueprint* Blueprint, const TArray<UBlueprint*>& Callers)
{
    FString OutReport;
    UClass* Native = UPDLocomotionAnimInterface::StaticClass();
    if (!IsInGameThread() || !Blueprint || Blueprint->ParentClass != UTPSAnimInstance::StaticClass()
        || !Blueprint->ParentClass->ImplementsInterface(Native) || Callers.Num() != 1)
    { OutReport = TEXT("Expected consolidated AnimBP and the reviewed Notify caller"); return OutReport; }
    const TSet<FString> Expected = {
        TEXT("/Game/PADO/GASP/Blueprints/BPI_SandboxCharacter_ABP.BPI_SandboxCharacter_ABP_C"),
        TEXT("/Game/PADO/GASP/Blueprints/Data/BPI_InteractionTransform.BPI_InteractionTransform_C")
    };
    TSet<UClass*> OldTypes;
    TArray<FTopLevelAssetPath> Interfaces;
    int32 GraphCount = 0;
    for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
    {
        if (!Interface.Interface || !Expected.Contains(Interface.Interface->GetPathName()))
        { OutReport = TEXT("Unexpected BP interface; nothing changed"); return OutReport; }
        OldTypes.Add(Interface.Interface);
        Interfaces.Add(Interface.Interface->GetClassPathName());
        GraphCount += Interface.Graphs.Num();
        for (UEdGraph* Graph : Interface.Graphs)
        {
            int32 NativeCalls = 0;
            for (UEdGraphNode* Node : Graph->Nodes)
                if (auto* Call = Cast<UK2Node_CallFunction>(Node))
                {
                    if (!Call->FunctionReference.GetMemberName().ToString().StartsWith(TEXT("TPS")))
                    { OutReport = TEXT("Interface has authored logic: ") + Graph->GetName(); return OutReport; }
                    ++NativeCalls;
                }
            if (NativeCalls != 1)
            { OutReport = TEXT("Expected one native call per reviewed interface graph"); return OutReport; }
        }
    }
    if (OldTypes.Num() != 2 || GraphCount != 10)
    { OutReport = TEXT("Already migrated or interface inventory changed"); return OutReport; }

    UBlueprint* Notify = Callers[0];
    if (!Notify || Notify->GetPathName() != TEXT("/Game/PADO/GASP/Blueprints/AnimNotifies/BP_NotifyState_EarlyTransition.BP_NotifyState_EarlyTransition"))
    { OutReport = TEXT("Unexpected Notify caller"); return OutReport; }
    const TMap<FName, FName> Names = {
        {TEXT("Set_NotifyTransition_ReTransition"), TEXT("SetNotifyTransitionReTransition")},
        {TEXT("Set_NotifyTransition_ToLoop"), TEXT("SetNotifyTransitionToLoop")},
        {TEXT("Get_Gait"), TEXT("GetGait")}
    };
    TArray<UEdGraph*> Graphs;
    Notify->GetAllGraphs(Graphs);
    TArray<UK2Node_CallFunction*> Calls;
    TArray<UK2Node_DynamicCast*> Casts;
    UK2Node_CallFunction* GaitCall = nullptr;
    UEnum* AssetGait = nullptr;
    for (UEdGraph* Graph : Graphs)
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            if (auto* Call = Cast<UK2Node_CallFunction>(Node);
                Call && OldTypes.Contains(Call->FunctionReference.GetMemberParentClass()))
            {
                const FName* Name = Names.Find(Call->FunctionReference.GetMemberName());
                if (!Name || !Native->FindFunctionByName(*Name))
                { OutReport = TEXT("Unreviewed interface call"); return OutReport; }
                if (*Name == TEXT("GetGait"))
                {
                    GaitCall = Call;
                    UEdGraphPin* Output = Call->FindPin(UEdGraphSchema_K2::PN_ReturnValue);
                    AssetGait = Output ? Cast<UEnum>(Output->PinType.PinSubCategoryObject.Get()) : nullptr;
                }
                else if (!Call->FindPin(*Name == TEXT("SetNotifyTransitionToLoop") ? TEXT("ToLoop") : TEXT("ReTransition")))
                { OutReport = TEXT("Notify value pin changed"); return OutReport; }
                Calls.Add(Call);
            }
            if (auto* CastNode = Cast<UK2Node_DynamicCast>(Node); CastNode && OldTypes.Contains(CastNode->TargetType))
                Casts.Add(CastNode);
        }
    FBPVariableDescription* Variable = nullptr;
    UK2Node_FunctionEntry* VariableOwner = nullptr;
    for (UEdGraph* Graph : Graphs)
        for (UEdGraphNode* Node : Graph->Nodes)
            if (auto* Entry = Cast<UK2Node_FunctionEntry>(Node))
                for (FBPVariableDescription& Local : Entry->LocalVariables)
                    if (Local.VarName == TEXT("ABP") && OldTypes.Contains(Cast<UClass>(Local.VarType.PinSubCategoryObject.Get())))
                    {
                        if (Variable) { OutReport = TEXT("Multiple Notify ABP locals"); return OutReport; }
                        Variable = &Local;
                        VariableOwner = Entry;
                    }
    if (Calls.Num() != 3 || Casts.Num() != 1 || !Variable || !AssetGait || !GaitCall)
    { OutReport = TEXT("Notify call/cast/type inventory changed"); return OutReport; }
    // Notify instances in clips retain their existing authoring enum/defaults. The
    // interface exposes the native enum; the explicit editor cast needs equal values.
    const UEnum* NativeGait = StaticEnum<ETPSGait>();
    for (int32 I = 0; I < 3; ++I)
        if (AssetGait->GetValueByIndex(I) != NativeGait->GetValueByIndex(I)
            || !AssetGait->GetDisplayNameTextByIndex(I).EqualTo(NativeGait->GetDisplayNameTextByIndex(I)))
        { OutReport = TEXT("Gait enum mapping changed; explicit conversion required"); return OutReport; }

    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "NativeInterfaces", "Migrate animation interfaces to C++"));
    Notify->Modify();
    VariableOwner->Modify();
    Variable->VarType.PinSubCategoryObject = Native;
    for (UEdGraph* Graph : Graphs)
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            Node->Modify();
            for (UEdGraphPin* Pin : Node->Pins)
                if (OldTypes.Contains(Cast<UClass>(Pin->PinType.PinSubCategoryObject.Get())))
                    Pin->PinType.PinSubCategoryObject = Native;
        }
    for (UK2Node_DynamicCast* CastNode : Casts)
    {
        // Preserve the old output's links while its display-name-derived name changes.
        for (UEdGraphPin* Pin : CastNode->Pins)
            if (Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Interface)
                Pin->PinName = FName(*(UEdGraphSchema_K2::PN_CastedValuePrefix + Native->GetDisplayNameText().ToString()));
        CastNode->TargetType = Native;
        CastNode->ReconstructNode();
    }
    const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
    for (UK2Node_CallFunction* Call : Calls)
    {
        const FName Name = Names.FindChecked(Call->FunctionReference.GetMemberName());
        if (UEdGraphPin* Value = Call->FindPin(Name == TEXT("SetNotifyTransitionToLoop") ? TEXT("ToLoop") : TEXT("ReTransition")))
            Value->PinName = TEXT("Value");
        TArray<UEdGraphPin*> GaitConsumers;
        if (Call == GaitCall)
        {
            UEdGraphPin* Output = Call->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue);
            GaitConsumers = Output->LinkedTo;
            Output->BreakAllPinLinks();
            Output->PinType.PinSubCategoryObject = StaticEnum<ETPSGait>();
            Output->DefaultValue = TEXT("ETPSGait::Walk");
        }
        Call->FunctionReference.SetFromField<UFunction>(Native->FindFunctionByName(Name), false);
        Call->ReconstructNode();
        if (Call == GaitCall)
        {
            UEdGraph* Graph = Call->GetGraph();
            auto* EnumCast = NewObject<UK2Node_CastByteToEnum>(Graph);
            EnumCast->Enum = AssetGait;
            // Use the engine's validation function before the enum cast. The
            // editor cast deliberately rejects a pin carrying a different enum.
            EnumCast->bSafe = false;
            Graph->AddNode(EnumCast, true, false);
            EnumCast->CreateNewGuid();
            EnumCast->NodePosX = Call->NodePosX + 200;
            EnumCast->NodePosY = Call->NodePosY;
            EnumCast->AllocateDefaultPins();
            auto* Validation = NewObject<UK2Node_CallFunction>(Graph);
            Validation->SetFromFunction(UKismetNodeHelperLibrary::StaticClass()->FindFunctionByName(TEXT("GetValidValue")));
            Graph->AddNode(Validation, true, false);
            Validation->CreateNewGuid();
            Validation->NodePosX = Call->NodePosX + 100;
            Validation->NodePosY = Call->NodePosY;
            Validation->AllocateDefaultPins();
            Schema->TrySetDefaultObject(*Validation->FindPinChecked(TEXT("Enum")), AssetGait);
            if (!Schema->TryCreateConnection(Call->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue), Validation->FindPinChecked(TEXT("EnumeratorValue")))
                || !Schema->TryCreateConnection(Validation->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue), EnumCast->FindPinChecked(TEXT("Byte"))))
            { OutReport = TEXT("Native gait conversion failed; nothing saved"); return OutReport; }
            for (UEdGraphPin* Consumer : GaitConsumers)
                if (!Schema->TryCreateConnection(EnumCast->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue), Consumer))
                { OutReport = TEXT("Gait consumer connection failed; nothing saved"); return OutReport; }
        }
    }
    for (FTopLevelAssetPath Path : Interfaces) FBlueprintEditorUtils::RemoveInterface(Blueprint, Path, false);
    for (UBlueprint* Asset : {static_cast<UBlueprint*>(Blueprint), Notify})
    {
        FCompilerResultsLog Results;
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Asset);
        FKismetEditorUtilities::CompileBlueprint(Asset, EBlueprintCompileOptions::None, &Results);
        if (Results.NumErrors || Asset->Status == BS_Error)
        { OutReport = FString::Printf(TEXT("%s: %d compile errors; nothing saved"), *Asset->GetPathName(), Results.NumErrors); return OutReport; }
        Asset->MarkPackageDirty();
    }
    auto Report = MakeShared<FJsonObject>();
    Report->SetBoolField(TEXT("success"), true);
    Report->SetNumberField(TEXT("removed_bp_interfaces"), OldTypes.Num());
    Report->SetNumberField(TEXT("removed_implementation_graphs"), GraphCount);
    Report->SetNumberField(TEXT("native_calls"), Calls.Num());
    Report->SetNumberField(TEXT("native_casts"), Casts.Num());
    Report->SetNumberField(TEXT("native_local_interface_variables"), 1);
    Report->SetStringField(TEXT("native_interface"), Native->GetPathName());
    Report->SetStringField(TEXT("gait_return_type"), NativeGait->GetPathName());
    Report->SetBoolField(TEXT("notify_authoring_enum_preserved"), true);
    OutReport = InterfaceReport(Report);
    return OutReport;
}

FString UTPSPortLocomotionLibrary::VerifyGASPInterfaceDispatch(UAnimInstance* Instance)
{
    auto Report = MakeShared<FJsonObject>();
    auto* Anim = Cast<UTPSAnimInstance>(Instance);
    if (!Anim || !Anim->GetClass()->ImplementsInterface(UPDLocomotionAnimInterface::StaticClass()))
    { Report->SetBoolField(TEXT("success"), false); return InterfaceReport(Report); }
    const FTransform Original = Anim->InteractionTransform;
    const FTransform Test(FRotator(11, 73, 5), FVector(12, 34, 56), FVector(1.2));
    IPDLocomotionAnimInterface::Execute_SetInteractionTransform(Anim, Test);
    bool Success = IPDLocomotionAnimInterface::Execute_GetInteractionTransform(Anim).Equals(Test);
    IPDLocomotionAnimInterface::Execute_SetInteractionTransform(Anim, Original);
    Success &= IPDLocomotionAnimInterface::Execute_GetInteractionTransform(Anim).Equals(Original);
    for (const auto& Pair : {TPair<FName, bool>(TEXT("NotifyTransition_Re-Transition"), false), TPair<FName, bool>(TEXT("NotifyTransition_ToLoop"), true)})
    {
        auto* Property = FindFProperty<FBoolProperty>(Anim->GetClass(), Pair.Key);
        if (!Property) { Success = false; continue; }
        const bool Before = Property->GetPropertyValue_InContainer(Anim);
        for (bool Value : {false, true})
        {
            if (Pair.Value) IPDLocomotionAnimInterface::Execute_SetNotifyTransitionToLoop(Anim, Value);
            else IPDLocomotionAnimInterface::Execute_SetNotifyTransitionReTransition(Anim, Value);
            Success &= Property->GetPropertyValue_InContainer(Anim) == Value;
        }
        Property->SetPropertyValue_InContainer(Anim, Before);
    }
    const FTransformTrajectory Trajectory = IPDLocomotionAnimInterface::Execute_GetTrajectory(Anim);
    Success &= FTransformTrajectory::StaticStruct()->CompareScriptStruct(&Trajectory, &Anim->Trajectory, PPF_None);
    const FPoseHistoryReference History = IPDLocomotionAnimInterface::Execute_GetPoseHistory(Anim);
    Success &= History.PoseHistory == Anim->TPSGetPoseHistory().PoseHistory;
    const ETPSGait Gait = IPDLocomotionAnimInterface::Execute_GetGait(Anim);
    Success &= Gait == Anim->GetGait_Implementation();
    Report->SetBoolField(TEXT("success"), Success);
    Report->SetStringField(TEXT("class"), Anim->GetClass()->GetPathName());
    Report->SetNumberField(TEXT("functions"), 7);
    Report->SetNumberField(TEXT("gait"), static_cast<uint8>(Gait));
    Report->SetBoolField(TEXT("pose_history_valid"), History.PoseHistory.IsValid());
    Report->SetNumberField(TEXT("trajectory_samples"), Trajectory.Samples.Num());
    return InterfaceReport(Report);
}

bool UTPSPortLocomotionLibrary::SetGASPInterfaceTestGait(UAnimInstance* Instance, uint8 Gait)
{
    auto* Property = Instance ? FindFProperty<FByteProperty>(Instance->GetClass(), TEXT("Gait")) : nullptr;
    if (!IsInGameThread() || !Property || !Property->Enum || Gait > static_cast<uint8>(ETPSGait::Sprint)) return false;
    const FText Label = StaticEnum<ETPSGait>()->GetDisplayNameTextByValue(Gait);
    for (int32 I = 0; I < Property->Enum->NumEnums(); ++I)
        if (Property->Enum->GetDisplayNameTextByIndex(I).EqualTo(Label))
        {
            Property->SetPropertyValue_InContainer(Instance, static_cast<uint8>(Property->Enum->GetValueByIndex(I)));
            return true;
        }
    return false;
}

bool UTPSPortLocomotionLibrary::TickGASPInterfaceTestNotify(UAnimNotifyState* Notify, USkeletalMeshComponent* Mesh, bool Active)
{
    if (!IsInGameThread() || !Notify || !Mesh) return false;
    FAnimTickRecord TickRecord;
    TickRecord.bActiveContext = Active;
    FAnimNotifyEventReference Reference;
    Reference.GatherTickRecordData(TickRecord);
    return Notify->Received_NotifyTick(Mesh, nullptr, 1.f / 60.f, Reference);
}
