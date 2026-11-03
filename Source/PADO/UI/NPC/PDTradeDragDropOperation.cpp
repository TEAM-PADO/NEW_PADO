#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/PDTradeInventoryViewModel.h"

bool UPDTradeDragDropOperation::IsCurrentSource() const
{
	return SourceModel.IsValid() && SourceModel->IsDragCurrent(Source, SourceSlot, Item, SourceSession);
}
