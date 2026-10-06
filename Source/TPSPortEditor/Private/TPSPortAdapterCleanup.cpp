#include "TPSPortLocomotionLibrary.h"

#include "TPSAnimInstance.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimNodeFunctionRef.h"
#include "AnimGraphNode_Base.h"
#include "Chooser.h"
#include "ChooserPropertyAccess.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "Engine/Blueprint.h"
#include "Engine/MemberReference.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

namespace TPSAdapterCleanup
{
using FBindingVisitor = TFunctionRef<void(UStruct*, void*, UObject*)>;

// Walk authored value data, including Chooser's dynamically typed columns. Object
// pointers are not followed; GetObjectsWithOuter supplies each owned object once.
void VisitStruct(UStruct* Type, void* Data, UObject* Owner, FBindingVisitor Visitor);
void VisitValue(FProperty* Property, void* Data, UObject* Owner, FBindingVisitor Visitor)
{
    if (auto* Struct = CastField<FStructProperty>(Property))
    {
        if (Struct->Struct == FInstancedStruct::StaticStruct())
        {
            auto& Value = *static_cast<FInstancedStruct*>(Data);
            if (Value.IsValid()) VisitStruct(const_cast<UScriptStruct*>(Value.GetScriptStruct()), Value.GetMutableMemory(), Owner, Visitor);
        }
        else VisitStruct(Struct->Struct, Data, Owner, Visitor);
    }
    else if (auto* Array = CastField<FArrayProperty>(Property))
    {
        FScriptArrayHelper Values(Array, Data);
        for (int32 I = 0; I < Values.Num(); ++I) VisitValue(Array->Inner, Values.GetRawPtr(I), Owner, Visitor);
    }
    else if (auto* Map = CastField<FMapProperty>(Property))
    {
        FScriptMapHelper Values(Map, Data);
        for (int32 I = 0; I < Values.GetMaxIndex(); ++I)
            if (Values.IsValidIndex(I)) VisitValue(Map->ValueProp, Values.GetValuePtr(I), Owner, Visitor);
    }
}

void VisitStruct(UStruct* Type, void* Data, UObject* Owner, FBindingVisitor Visitor)
{
    Visitor(Type, Data, Owner);
    for (TFieldIterator<FProperty> It(Type); It; ++It)
        if (!It->HasAnyPropertyFlags(CPF_Transient))
            for (int32 I = 0; I < It->ArrayDim; ++I)
                VisitValue(*It, It->ContainerPtrToValuePtr<void>(Data, I), Owner, Visitor);
}

TArray<UObject*> OwnedObjects(const TArray<UObject*>& Assets)
{
    TArray<UObject*> Objects;
    for (UObject* Asset : Assets)
    {
        if (!Asset) continue;
        Objects.AddUnique(Asset);
        TArray<UObject*> Children;
        GetObjectsWithOuter(Asset, Children, true);
        for (UObject* Child : Children) Objects.AddUnique(Child);
    }
    return Objects;
}

TSet<UEdGraph*> InterfaceGraphs(UBlueprint* Blueprint)
{
    TSet<UEdGraph*> Graphs;
    for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
        for (UEdGraph* Graph : Interface.Graphs) Graphs.Add(Graph);
    return Graphs;
}

TArray<UEdGraph*> OrdinaryFunctions(UBlueprint* Blueprint)
{
    const TSet<UEdGraph*> Interfaces = InterfaceGraphs(Blueprint);
    TArray<UEdGraph*> Graphs;
    for (UEdGraph* Graph : Blueprint->FunctionGraphs)
        if (Graph && Graph->GetClass() == UEdGraph::StaticClass() && !Interfaces.Contains(Graph)) Graphs.Add(Graph);
    return Graphs;
}

bool IsOwnedReference(const FMemberReference& Reference, UAnimBlueprint* Blueprint, UObject* Owner)
{
    if (Reference.IsSelfContext()) return Owner->IsIn(Blueprint);
    const UClass* Parent = Reference.GetMemberParentClass();
    return Parent && (Parent == Blueprint->GeneratedClass || Parent == Blueprint->SkeletonGeneratedClass);
}

void Record(TArray<TSharedPtr<FJsonValue>>& Records, UObject* Owner, const TCHAR* Kind, FName Name)
{
    auto Item = MakeShared<FJsonObject>();
    Item->SetStringField(TEXT("object"), Owner->GetPathName());
    Item->SetStringField(TEXT("kind"), Kind);
    Item->SetStringField(TEXT("name"), Name.ToString());
    Records.Add(MakeShared<FJsonValueObject>(Item));
}
}

FString UTPSPortLocomotionLibrary::DescribeGASPFunctionBindings(UAnimBlueprint* Blueprint, const TArray<UObject*>& DependentAssets)
{
    using namespace TPSAdapterCleanup;
    if (!Blueprint) return TEXT("{}");
    auto Root = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> Functions, Interfaces, Bindings;
    for (UEdGraph* Graph : OrdinaryFunctions(Blueprint)) Functions.Add(MakeShared<FJsonValueString>(Graph->GetName()));
    for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
    {
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("interface"), Interface.Interface ? Interface.Interface->GetPathName() : TEXT(""));
        TArray<TSharedPtr<FJsonValue>> Graphs;
        for (UEdGraph* Graph : Interface.Graphs) Graphs.Add(MakeShared<FJsonValueString>(Graph->GetName()));
        Item->SetArrayField(TEXT("functions"), Graphs);
        Interfaces.Add(MakeShared<FJsonValueObject>(Item));
    }
    TArray<UObject*> Assets = DependentAssets;
    Assets.AddUnique(Blueprint);
    for (UObject* Object : OwnedObjects(Assets))
        VisitStruct(Object->GetClass(), Object, Object, [&](UStruct* Type, void* Data, UObject* Owner)
        {
            if (Type == FMemberReference::StaticStruct())
                Record(Bindings, Owner, TEXT("member_reference"), static_cast<FMemberReference*>(Data)->GetMemberName());
            else if (Type == FAnimNodeFunctionRef::StaticStruct())
                Record(Bindings, Owner, TEXT("anim_node_function"), static_cast<FAnimNodeFunctionRef*>(Data)->GetFunctionName());
            else if (Type == FAnimGraphNodePropertyBinding::StaticStruct())
                for (const FString& Segment : static_cast<FAnimGraphNodePropertyBinding*>(Data)->PropertyPath)
                    Record(Bindings, Owner, TEXT("property_path"), FName(*Segment));
            else if (Type->IsChildOf(FChooserPropertyBinding::StaticStruct()))
                for (FName Segment : static_cast<FChooserPropertyBinding*>(Data)->PropertyBindingChain)
                    Record(Bindings, Owner, TEXT("chooser_path"), Segment);
        });
    Root->SetArrayField(TEXT("ordinary_functions"), Functions);
    Root->SetArrayField(TEXT("interfaces"), Interfaces);
    Root->SetArrayField(TEXT("bindings"), Bindings);
    FString Result;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
    return Result;
}

bool UTPSPortLocomotionLibrary::RemoveGASPFunctionAdapters(UAnimBlueprint* Blueprint, const TArray<UObject*>& DependentAssets, FString& OutReport)
{
    using namespace TPSAdapterCleanup;
    OutReport.Reset();
    if (!IsInGameThread() || !Blueprint || Blueprint->ParentClass != UTPSAnimInstance::StaticClass())
    { OutReport = TEXT("Expected the consolidated game AnimBP on the game thread"); return false; }
    const TArray<UEdGraph*> Functions = OrdinaryFunctions(Blueprint);
    if (Functions.Num() != 56)
    { OutReport = TEXT("Expected 56 reviewed adapters; already cleaned or inventory changed"); return false; }
    const TMap<FName, FName> CallbackNames = {
        {TEXT("Update_MotionMatching"), TEXT("TPSOnUpdateMotionMatching")},
        {TEXT("Update_MotionMatching_PostSelection"), TEXT("TPSOnMotionMatchingStateUpdated")},
        {TEXT("OnUpdate_TransitionToLocomotion"), TEXT("TPSOnUpdateTransitionToLocomotion")},
        {TEXT("IsAnimationAlmostComplete"), TEXT("TPSIsCurrentAnimationAlmostComplete")}
    };
    TMap<FName, UFunction*> Replacements;
    for (UEdGraph* Graph : Functions)
    {
        UK2Node_CallFunction* Native = nullptr;
        for (UEdGraphNode* Node : Graph->Nodes)
            if (auto* Call = Cast<UK2Node_CallFunction>(Node))
            {
                if (Native) { OutReport = TEXT("Adapter has multiple calls: ") + Graph->GetName(); return false; }
                Native = Call;
            }
        if (!Native || !Native->FunctionReference.GetMemberName().ToString().StartsWith(TEXT("TPS")))
        { OutReport = TEXT("Not a reviewed native adapter: ") + Graph->GetName(); return false; }
        FName Name = Native->FunctionReference.GetMemberName();
        if (const FName* Callback = CallbackNames.Find(Graph->GetFName())) Name = *Callback;
        else if (Graph->GetName().StartsWith(TEXT("OnStateEntry_")))
            Name = FName(*Graph->GetName().Replace(TEXT("OnStateEntry_"), TEXT("TPSOnStateEntry")));
        UFunction* Target = UTPSAnimInstance::StaticClass()->FindFunctionByName(Name);
        if (!Target) { OutReport = TEXT("Missing native replacement: ") + Name.ToString(); return false; }
        Replacements.Add(Graph->GetFName(), Target);
    }
    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "RemoveAdapters", "Bind GASP directly to C++ functions"));
    TArray<UObject*> Assets = DependentAssets;
    Assets.AddUnique(Blueprint);
    TSet<UK2Node_CallFunction*> Calls;
    TSet<UObject*> ChangedAssets;
    int32 ReferencesChanged = 0;
    for (UObject* Object : OwnedObjects(Assets))
    {
        // Definitions being removed need no rewiring. Their calls are already native.
        if (Functions.Contains(Object->GetTypedOuter<UEdGraph>()) || Functions.Contains(Cast<UEdGraph>(Object))) continue;
        Object->Modify();
        bool Changed = false;
        VisitStruct(Object->GetClass(), Object, Object, [&](UStruct* Type, void* Data, UObject* Owner)
        {
            if (Type == FMemberReference::StaticStruct())
            {
                auto& Reference = *static_cast<FMemberReference*>(Data);
                if (UFunction* const* Target = Replacements.Find(Reference.GetMemberName()); Target && IsOwnedReference(Reference, Blueprint, Owner))
                {
                    Reference.SetFromField<UFunction>(*Target, Reference.IsSelfContext());
                    if (auto* Call = Cast<UK2Node_CallFunction>(Owner)) Calls.Add(Call);
                    Changed = true; ++ReferencesChanged;
                }
            }
            else if (Type == FAnimNodeFunctionRef::StaticStruct())
            {
                auto& Reference = *static_cast<FAnimNodeFunctionRef*>(Data);
                if (UFunction* const* Target = Replacements.Find(Reference.GetFunctionName()))
                { Reference.SetFromFunction(*Target); Changed = true; ++ReferencesChanged; }
            }
            else if (Type == FAnimGraphNodePropertyBinding::StaticStruct())
            {
                auto& Binding = *static_cast<FAnimGraphNodePropertyBinding*>(Data);
                bool PathChanged = false;
                for (FString& Segment : Binding.PropertyPath)
                    if (UFunction* const* Target = Replacements.Find(FName(*Segment)))
                    { Segment = (*Target)->GetName(); PathChanged = Changed = true; ++ReferencesChanged; }
                if (PathChanged) Binding.PathAsText = FText::FromString(FString::Join(Binding.PropertyPath, TEXT(".")));
            }
            else if (Type->IsChildOf(FChooserPropertyBinding::StaticStruct()))
            {
                auto& Binding = *static_cast<FChooserPropertyBinding*>(Data);
                for (FName& Segment : Binding.PropertyBindingChain)
                    if (UFunction* const* Target = Replacements.Find(Segment))
                    { Segment = (*Target)->GetFName(); Binding.CompiledBinding.Reset(); Changed = true; ++ReferencesChanged; }
            }
        });
        if (Changed)
        {
            for (UObject* Asset : Assets) if (Object == Asset || Object->IsIn(Asset)) ChangedAssets.Add(Asset);
        }
    }
    // Reconstruct only function call nodes; pose nodes and their internal graphs stay intact.
    for (UK2Node_CallFunction* Call : Calls) Call->ReconstructNode();
    Blueprint->Modify();
    for (UEdGraph* Graph : Functions) FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph, EGraphRemoveFlags::MarkTransient);
    ChangedAssets.Add(Blueprint);
    for (UObject* Asset : ChangedAssets)
    {
        if (auto* BP = Cast<UBlueprint>(Asset))
        {
            FCompilerResultsLog Results;
            FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
            FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::None, &Results);
            if (Results.NumErrors || BP->Status == BS_Error)
            { OutReport = FString::Printf(TEXT("%s: %d compile errors; no assets saved"), *BP->GetPathName(), Results.NumErrors); return false; }
        }
        else if (auto* Chooser = Cast<UChooserTable>(Asset)) Chooser->Compile(true);
        Asset->MarkPackageDirty();
    }
    auto Report = MakeShared<FJsonObject>();
    Report->SetNumberField(TEXT("removed_functions"), Functions.Num());
    Report->SetNumberField(TEXT("references_rebound"), ReferencesChanged);
    Report->SetNumberField(TEXT("remaining_interface_functions"), InterfaceGraphs(Blueprint).Num());
    TArray<TSharedPtr<FJsonValue>> Mapping, Changed;
    for (const auto& Pair : Replacements)
    {
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("blueprint"), Pair.Key.ToString());
        Item->SetStringField(TEXT("native"), Pair.Value->GetName());
        Mapping.Add(MakeShared<FJsonValueObject>(Item));
    }
    for (UObject* Asset : ChangedAssets) Changed.Add(MakeShared<FJsonValueString>(Asset->GetPathName()));
    Report->SetArrayField(TEXT("mapping"), Mapping);
    Report->SetArrayField(TEXT("changed_assets"), Changed);
    FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&OutReport));
    return true;
}
