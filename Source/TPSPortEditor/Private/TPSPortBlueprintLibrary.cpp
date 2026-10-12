#include "TPSPortBlueprintLibrary.h"

#include "TPSAnimationTypes.h"
#include "TPSCharacterBase.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNodeUtils.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_Select.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogTPSPortEditor, Log, All);

namespace TPSPortEditor
{
static const FName AdapterFunctionName(TEXT("Get_PropertiesForAnimation"));
static const FString GeneratedNodeMarker(TEXT("TPSPortEditor generated animation adapter"));

/** UDS members carry GUID suffixes. Match authored field names, never a particular GUID. */
bool MatchesField(const FName Candidate, const TCHAR* FieldName)
{
    const FString Name = Candidate.ToString();
    return Name.Equals(FieldName, ESearchCase::CaseSensitive)
        || Name.StartsWith(FString(FieldName) + TEXT("_"), ESearchCase::CaseSensitive);
}

FProperty* FindField(UStruct* Struct, const TCHAR* FieldName)
{
    FProperty* Match = nullptr;
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
    {
        if (MatchesField(It->GetFName(), FieldName))
        {
            // Ambiguous names must not silently select a different property.
            if (Match)
            {
                return nullptr;
            }
            Match = *It;
        }
    }
    return Match;
}

UEdGraphPin* FindFieldPin(UEdGraphNode* Node, const TCHAR* FieldName, EEdGraphPinDirection Direction)
{
    UEdGraphPin* Match = nullptr;
    for (UEdGraphPin* Pin : Node->Pins)
    {
        if (Pin && !Pin->bOrphanedPin && Pin->Direction == Direction && MatchesField(Pin->PinName, FieldName))
        {
            if (Match)
            {
                return nullptr;
            }
            Match = Pin;
        }
    }
    return Match;
}

UEdGraphPin* FindStructPin(UEdGraphNode* Node, UScriptStruct* Struct, EEdGraphPinDirection Direction)
{
    for (UEdGraphPin* Pin : Node->Pins)
    {
        if (Pin && !Pin->bOrphanedPin && Pin->Direction == Direction
            && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct
            && Pin->PinType.PinSubCategoryObject == Struct)
        {
            return Pin;
        }
    }
    return nullptr;
}

FString NormalizeEnumLabel(FString Label)
{
    Label.ReplaceInline(TEXT(" "), TEXT(""));
    Label.ReplaceInline(TEXT("_"), TEXT(""));
    return Label.ToLower();
}

bool FindEnumEntry(UEnum* Enum, const TCHAR* Label, FString& OutEntry)
{
    if (!Enum)
    {
        return false;
    }
    const FString Expected = NormalizeEnumLabel(Label);
    for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
    {
        if (Enum->HasMetaData(TEXT("Hidden"), Index))
        {
            continue;
        }
        if (NormalizeEnumLabel(Enum->GetDisplayNameTextByIndex(Index).ToString()) == Expected
            || NormalizeEnumLabel(Enum->GetNameStringByIndex(Index)) == Expected)
        {
            OutEntry = Enum->GetNameStringByIndex(Index);
            return true;
        }
    }
    return false;
}

template <typename TNode>
TNode* CreateNode(UEdGraph* Graph, int32 X, int32 Y, TFunctionRef<void(TNode*)> Configure)
{
    FGraphNodeCreator<TNode> Creator(*Graph);
    TNode* Node = Creator.CreateNode();
    Node->NodePosX = X;
    Node->NodePosY = Y;
    Node->NodeComment = GeneratedNodeMarker;
    Configure(Node);
    Creator.Finalize();
    return Node;
}

struct FAdapterGraphBuilder
{
    UEdGraph* Graph;
    const UEdGraphSchema_K2* Schema;
    FString& Error;

    bool Fail(const FString& Message)
    {
        Error = Message;
        UE_LOG(LogTPSPortEditor, Error, TEXT("%s"), *Error);
        return false;
    }

    bool Connect(UEdGraphPin* Source, UEdGraphPin* Target, const FString& Purpose)
    {
        if (!Source || !Target)
        {
            return Fail(FString::Printf(TEXT("Missing or ambiguous pin while connecting %s."), *Purpose));
        }
        const FPinConnectionResponse Response = Schema->CanCreateConnection(Source, Target);
        if (!Schema->TryCreateConnection(Source, Target))
        {
            return Fail(FString::Printf(TEXT("Cannot connect %s: %s"), *Purpose, *Response.Message.ToString()));
        }
        return true;
    }

    bool ConnectField(UEdGraphNode* Source, const TCHAR* SourceField, UEdGraphNode* Target, const TCHAR* TargetField)
    {
        return Connect(FindFieldPin(Source, SourceField, EGPD_Output), FindFieldPin(Target, TargetField, EGPD_Input),
            FString::Printf(TEXT("%s -> %s"), SourceField, TargetField));
    }

    bool SetEnumDefault(UEdGraphPin* Pin, const TCHAR* Label)
    {
        if (!Pin)
        {
            return Fail(FString::Printf(TEXT("Missing enum option pin for %s."), Label));
        }
        UEnum* Enum = Cast<UEnum>(Pin->PinType.PinSubCategoryObject.Get());
        FString Entry;
        if (!FindEnumEntry(Enum, Label, Entry))
        {
            return Fail(FString::Printf(TEXT("Enum %s has no unambiguous entry named %s."), *GetNameSafe(Enum), Label));
        }
        const FString Validation = Schema->IsPinDefaultValid(Pin, Entry, nullptr, FText::GetEmpty());
        if (!Validation.IsEmpty())
        {
            return Fail(FString::Printf(TEXT("Invalid enum option %s: %s"), Label, *Validation));
        }
        Schema->TrySetDefaultValue(*Pin, Entry);
        if (Pin->DefaultValue != Entry)
        {
            return Fail(FString::Printf(TEXT("Setting enum default %s did not persist."), Label));
        }
        return true;
    }

    bool MakeBoolEnumSelect(UEdGraphPin* Condition, UEdGraphPin* Target, const TCHAR* FalseLabel,
        const TCHAR* TrueLabel, int32 Y)
    {
        if (!Condition || !Target)
        {
            return Fail(FString::Printf(TEXT("Missing pins for %s/%s enum selection."), FalseLabel, TrueLabel));
        }
        UK2Node_Select* Select = CreateNode<UK2Node_Select>(Graph, 580, Y, [](UK2Node_Select*) {});
        // Schema notifications specialize the wildcard index and result to their real types.
        // Obtain option pins only after these connections, as specializing the index reconstructs the node.
        if (!Connect(Condition, Select->GetIndexPin(), TEXT("bool enum selector index"))
            || !Connect(Select->GetReturnValuePin(), Target, TEXT("bool enum selector result")))
        {
            return false;
        }
        TArray<UEdGraphPin*> Options;
        Select->GetOptionPins(Options);
        if (Options.Num() != 2)
        {
            return Fail(TEXT("Boolean Select did not create exactly two options."));
        }
        return SetEnumDefault(Options[0], FalseLabel) && SetEnumDefault(Options[1], TrueLabel);
    }

    bool MakeGaitSelect(UEdGraphPin* Gait, UEdGraphPin* Target)
    {
        if (!Gait || !Target)
        {
            return Fail(TEXT("Missing native or sample Gait pin."));
        }
        if (Gait->PinType.PinSubCategoryObject != StaticEnum<ETPSGait>()
            || !Cast<UEnum>(Target->PinType.PinSubCategoryObject.Get()))
        {
            return Fail(TEXT("Gait translation requires native ETPSGait and a sample enum."));
        }
        UK2Node_Select* Select = CreateNode<UK2Node_Select>(Graph, 580, 750, [](UK2Node_Select*) {});
        // Connecting enum pins can specialize a wildcard before Select receives its
        // notification. Explicitly use the editor type-change path so its internal
        // Enum/IndexPinType and option pins are reconstructed together.
        Select->GetIndexPin()->PinType = Gait->PinType;
        Select->ChangePinType(Select->GetIndexPin());
        if (Select->GetEnum() != StaticEnum<ETPSGait>())
        {
            return Fail(TEXT("Gait Select did not adopt the native ETPSGait enum."));
        }
        Select->GetReturnValuePin()->PinType = Target->PinType;
        Select->ChangePinType(Select->GetReturnValuePin());
        if (!Connect(Gait, Select->GetIndexPin(), TEXT("native gait enum selector index"))
            || !Connect(Select->GetReturnValuePin(), Target, TEXT("sample gait enum selector result")))
        {
            return false;
        }
        TArray<UEdGraphPin*> Options;
        Select->GetOptionPins(Options);
        if (Options.Num() != 3)
        {
            return Fail(FString::Printf(TEXT("Gait Select expected Walk/Run/Sprint options, but created %d."), Options.Num()));
        }
        // Enum values are translated by name; no UDS ordinal or NewEnumerator suffix is assumed.
        for (const TCHAR* Label : { TEXT("Walk"), TEXT("Run"), TEXT("Sprint") })
        {
            FString NativeEntry;
            if (!FindEnumEntry(StaticEnum<ETPSGait>(), Label, NativeEntry)
                || !SetEnumDefault(Select->FindPin(FName(*NativeEntry), EGPD_Input), Label))
            {
                if (Error.IsEmpty())
                {
                    Fail(FString::Printf(TEXT("Native gait enum has no %s option."), Label));
                }
                return false;
            }
        }
        return true;
    }
};
}

bool UTPSPortBlueprintLibrary::BuildCharacterAdapter(UBlueprint* CharacterBlueprint,
    UBlueprint* InterfaceBlueprint, FString& OutError)
{
    using namespace TPSPortEditor;
    OutError.Reset();
    auto Fail = [&OutError](const FString& Message)
    {
        OutError = Message;
        UE_LOG(LogTPSPortEditor, Error, TEXT("%s"), *OutError);
        return false;
    };

    if (!IsInGameThread())
    {
        return Fail(TEXT("BuildCharacterAdapter must run on the editor game thread."));
    }
    if (!CharacterBlueprint || !CharacterBlueprint->ParentClass
        || !CharacterBlueprint->ParentClass->IsChildOf(ATPSCharacterBase::StaticClass()))
    {
        return Fail(TEXT("CharacterBlueprint must derive from ATPSCharacterBase."));
    }
    if (!InterfaceBlueprint || InterfaceBlueprint->BlueprintType != BPTYPE_Interface
        || !InterfaceBlueprint->GeneratedClass)
    {
        return Fail(TEXT("InterfaceBlueprint must be a compiled Blueprint interface."));
    }

    UClass* InterfaceClass = InterfaceBlueprint->GeneratedClass;
    UFunction* InterfaceFunction = InterfaceClass->FindFunctionByName(AdapterFunctionName);
    FStructProperty* ReturnProperty = InterfaceFunction
        ? CastField<FStructProperty>(InterfaceFunction->GetReturnProperty()) : nullptr;
    // Blueprint interfaces can represent outputs with CPF_OutParm instead of CPF_ReturnParm.
    if (InterfaceFunction && !ReturnProperty)
    {
        for (TFieldIterator<FProperty> It(InterfaceFunction); It; ++It)
        {
            if (It->HasAnyPropertyFlags(CPF_OutParm) && !It->HasAnyPropertyFlags(CPF_ReferenceParm))
            {
                ReturnProperty = CastField<FStructProperty>(*It);
                if (ReturnProperty)
                {
                    break;
                }
            }
        }
    }
    if (!ReturnProperty)
    {
        return Fail(TEXT("Interface Get_PropertiesForAnimation must return the sample animation struct."));
    }
    UScriptStruct* SampleState = ReturnProperty->Struct;
    FStructProperty* InputStateProperty = CastField<FStructProperty>(FindField(SampleState, TEXT("InputState")));
    if (!InputStateProperty)
    {
        return Fail(TEXT("Sample animation struct has no unique InputState struct member."));
    }
    UFunction* GetStateFunction = CharacterBlueprint->ParentClass->FindFunctionByName(TEXT("GetAnimationState"));
    FStructProperty* NativeReturn = GetStateFunction
        ? CastField<FStructProperty>(GetStateFunction->GetReturnProperty()) : nullptr;
    if (!GetStateFunction || !GetStateFunction->HasAnyFunctionFlags(FUNC_BlueprintPure)
        || !NativeReturn || NativeReturn->Struct != FTPSAnimationState::StaticStruct())
    {
        return Fail(TEXT("Character parent needs a BlueprintPure GetAnimationState returning FTPSAnimationState."));
    }

    const FScopedTransaction Transaction(NSLOCTEXT("TPSPortEditor", "BuildAdapter", "Build TPS character animation adapter"));
    CharacterBlueprint->Modify();
    bool bAlreadyImplemented = false;
    for (const FBPInterfaceDescription& Description : CharacterBlueprint->ImplementedInterfaces)
    {
        bAlreadyImplemented |= Description.Interface == InterfaceClass;
    }
    if (!bAlreadyImplemented && !FBlueprintEditorUtils::ImplementNewInterface(CharacterBlueprint, InterfaceClass->GetClassPathName()))
    {
        return Fail(TEXT("Could not add the Blueprint interface. Check for inherited interfaces or conflicting function names."));
    }

    UEdGraph* Graph = nullptr;
    for (const FBPInterfaceDescription& Description : CharacterBlueprint->ImplementedInterfaces)
    {
        if (Description.Interface == InterfaceClass)
        {
            for (UEdGraph* Candidate : Description.Graphs)
            {
                if (Candidate && Candidate->GetFName() == AdapterFunctionName)
                {
                    Graph = Candidate;
                    break;
                }
            }
        }
    }
    if (!Graph)
    {
        return Fail(TEXT("The interface was added but its Get_PropertiesForAnimation graph was not found."));
    }
    const UEdGraphSchema_K2* Schema = Cast<UEdGraphSchema_K2>(Graph->GetSchema());
    if (!Schema)
    {
        return Fail(TEXT("Animation adapter graph does not use the K2 schema."));
    }
    UK2Node_FunctionEntry* Entry = nullptr;
    UK2Node_FunctionResult* Result = nullptr;
    TArray<UEdGraphNode*> GeneratedNodes;
    for (UEdGraphNode* Node : Graph->Nodes)
    {
        if (UK2Node_FunctionEntry* Candidate = Cast<UK2Node_FunctionEntry>(Node))
        {
            if (Entry)
            {
                return Fail(TEXT("Adapter graph has multiple function entries."));
            }
            Entry = Candidate;
        }
        else if (UK2Node_FunctionResult* ResultCandidate = Cast<UK2Node_FunctionResult>(Node))
        {
            if (Result)
            {
                return Fail(TEXT("Adapter graph has multiple result nodes; refusing to replace authored logic."));
            }
            Result = ResultCandidate;
        }
        else if (Node && Node->NodeComment == GeneratedNodeMarker)
        {
            GeneratedNodes.Add(Node);
        }
        else
        {
            return Fail(TEXT("Adapter graph contains hand-authored nodes; refusing to replace them."));
        }
    }
    if (!Entry)
    {
        return Fail(TEXT("Adapter interface graph has no function entry node."));
    }
    Graph->Modify();
    if (!Result)
    {
        Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    }
    if (!Result || !FindStructPin(Result, SampleState, EGPD_Input))
    {
        return Fail(TEXT("Adapter result node has no output matching the sample animation struct."));
    }
    for (UEdGraphNode* Node : GeneratedNodes)
    {
        Node->Modify();
        Node->BreakAllNodeLinks();
        Graph->RemoveNode(Node);
    }
    Entry->Modify();
    Result->Modify();
    Entry->BreakAllNodeLinks();
    Result->BreakAllNodeLinks();
    Entry->NodePosX = -600;
    Entry->NodePosY = -220;
    Result->NodePosX = 1400;
    Result->NodePosY = -220;

    UK2Node_CallFunction* GetState = CreateNode<UK2Node_CallFunction>(Graph, -600, 0,
        [GetStateFunction](UK2Node_CallFunction* Node)
        {
            Node->SetFromFunction(GetStateFunction);
            Node->FunctionReference.SetSelfMember(GetStateFunction->GetFName());
        });
    UK2Node_BreakStruct* BreakState = CreateNode<UK2Node_BreakStruct>(Graph, -280, 0,
        [](UK2Node_BreakStruct* Node) { Node->StructType = FTPSAnimationState::StaticStruct(); });
    UK2Node_MakeStruct* MakeState = CreateNode<UK2Node_MakeStruct>(Graph, 1000, 0,
        [SampleState](UK2Node_MakeStruct* Node) { Node->StructType = SampleState; });
    UK2Node_MakeStruct* MakeInput = CreateNode<UK2Node_MakeStruct>(Graph, 260, -460,
        [InputStateProperty](UK2Node_MakeStruct* Node) { Node->StructType = InputStateProperty->Struct; });
    FAdapterGraphBuilder Builder{ Graph, Schema, OutError };
    if (!Builder.Connect(GetState->GetReturnValuePin(), FindStructPin(BreakState, FTPSAnimationState::StaticStruct(), EGPD_Input), TEXT("GetAnimationState -> Break native state"))
        || !Builder.Connect(FindStructPin(MakeState, SampleState, EGPD_Output), FindStructPin(Result, SampleState, EGPD_Input), TEXT("sample state -> interface return"))
        || !Builder.Connect(FindStructPin(MakeInput, InputStateProperty->Struct, EGPD_Output), FindFieldPin(MakeState, TEXT("InputState"), EGPD_Input), TEXT("sample input state"))
        || !Builder.Connect(Entry->FindPin(UEdGraphSchema_K2::PN_Then), Result->FindPin(UEdGraphSchema_K2::PN_Execute), TEXT("function entry -> return")))
    {
        return false;
    }

    struct FFieldMapping { const TCHAR* Native; const TCHAR* Sample; };
    const FFieldMapping DirectFields[] =
    {
        { TEXT("ActorTransform"), TEXT("ActorTransform") },
        { TEXT("Velocity"), TEXT("Velocity") },
        { TEXT("Acceleration"), TEXT("InputAcceleration") },
        { TEXT("MaxAcceleration"), TEXT("CurrentMaxAcceleration") },
        { TEXT("MaxDeceleration"), TEXT("CurrentMaxDeceleration") },
        { TEXT("OrientationIntent"), TEXT("OrientationIntent") },
        { TEXT("AimRotation"), TEXT("AimingRotation") },
        { TEXT("bJustLanded"), TEXT("JustLanded") },
        { TEXT("LandVelocity"), TEXT("LandVelocity") },
        { TEXT("GroundNormal"), TEXT("GroundNormal") },
        { TEXT("GroundLocation"), TEXT("GroundLocation") }
    };
    for (const FFieldMapping& Field : DirectFields)
    {
        if (!Builder.ConnectField(BreakState, Field.Native, MakeState, Field.Sample))
        {
            return false;
        }
    }
    const FFieldMapping InputFields[] =
    {
        { TEXT("bWantsToWalk"), TEXT("WantsToWalk") },
        { TEXT("bWantsToSprint"), TEXT("WantsToSprint") },
        { TEXT("bWantsToAim"), TEXT("WantsToAim") },
        { TEXT("bWantsToCrouch"), TEXT("WantsToCrouch") },
        { TEXT("bAiming"), TEXT("WantsToStrafe") }
    };
    for (const FFieldMapping& Field : InputFields)
    {
        if (!Builder.ConnectField(BreakState, Field.Native, MakeInput, Field.Sample))
        {
            return false;
        }
    }
    if (!Builder.MakeBoolEnumSelect(FindFieldPin(BreakState, TEXT("bFalling"), EGPD_Output),
            FindFieldPin(MakeState, TEXT("MovementMode"), EGPD_Input), TEXT("OnGround"), TEXT("InAir"), 0)
        || !Builder.MakeBoolEnumSelect(FindFieldPin(BreakState, TEXT("bCrouched"), EGPD_Output),
            FindFieldPin(MakeState, TEXT("Stance"), EGPD_Input), TEXT("Stand"), TEXT("Crouch"), 250)
        || !Builder.MakeBoolEnumSelect(FindFieldPin(BreakState, TEXT("bAiming"), EGPD_Output),
            FindFieldPin(MakeState, TEXT("RotationMode"), EGPD_Input), TEXT("OrientToMovement"), TEXT("Aim"), 500)
        || !Builder.MakeGaitSelect(FindFieldPin(BreakState, TEXT("Gait"), EGPD_Output),
            FindFieldPin(MakeState, TEXT("Gait"), EGPD_Input)))
    {
        return false;
    }

    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(CharacterBlueprint);
    FCompilerResultsLog Results;
    FKismetEditorUtilities::CompileBlueprint(CharacterBlueprint, EBlueprintCompileOptions::None, &Results);
    if (Results.NumErrors != 0 || CharacterBlueprint->Status == BS_Error)
    {
        OutError = FString::Printf(TEXT("Adapter Blueprint compilation failed (%d errors)."), Results.NumErrors);
        for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
        {
            if (Message->GetSeverity() == EMessageSeverity::Error)
            {
                OutError += TEXT("\n") + Message->ToText().ToString();
            }
        }
        UE_LOG(LogTPSPortEditor, Error, TEXT("%s"), *OutError);
        return false;
    }
    UE_LOG(LogTPSPortEditor, Display, TEXT("Built and compiled animation adapter in %s; asset has not been saved."), *CharacterBlueprint->GetPathName());
    return true;
}

bool UTPSPortBlueprintLibrary::AddSkeletalMeshSocket(USkeletalMesh* Mesh, FName SocketName, FName BoneName,
    FVector RelativeLocation, FRotator RelativeRotation, FString& OutError)
{
    if (!Mesh || SocketName.IsNone() || BoneName.IsNone())
    {
        OutError = TEXT("Mesh, socket name and bone name are required.");
        return false;
    }
    if (Mesh->FindSocket(SocketName))
    {
        OutError = FString::Printf(TEXT("Socket %s already exists on %s."), *SocketName.ToString(), *Mesh->GetName());
        return false;
    }
    if (Mesh->GetRefSkeleton().FindBoneIndex(BoneName) == INDEX_NONE)
    {
        OutError = FString::Printf(TEXT("Bone %s is not in %s."), *BoneName.ToString(), *Mesh->GetName());
        return false;
    }
    Mesh->Modify();
    USkeletalMeshSocket* Socket = NewObject<USkeletalMeshSocket>(Mesh);
    Socket->SocketName = SocketName;
    Socket->BoneName = BoneName;
    Socket->RelativeLocation = RelativeLocation;
    Socket->RelativeRotation = RelativeRotation;
    Mesh->AddSocket(Socket, false);
    Mesh->MarkPackageDirty();
    return true;
}
