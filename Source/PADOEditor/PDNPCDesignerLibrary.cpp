#include "PDNPCDesignerLibrary.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

bool UPDNPCDesignerLibrary::PrepareNPCAssetForSave(UObject* Asset)
{
	UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
	if (!Package || !Package->GetName().StartsWith(TEXT("/Game/PADO/UI/NPC/"))) return false;
	FlushAsyncLoading();
	Package->FullyLoad();
	ResetLoaders(Package);
	return true;
}
