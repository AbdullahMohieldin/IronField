#include "UI/IFTacticalHUD.h"

void AIFTacticalHUD::SetMarqueeSelectionRect(bool bInActive, const FVector2D& InStartScreenPos, const FVector2D& InCurrentScreenPos)
{
	bIsMarqueeActive = bInActive;
	MarqueeStartScreenPos = InStartScreenPos;
	MarqueeCurrentScreenPos = InCurrentScreenPos;
}

void AIFTacticalHUD::SetFormationPreview(bool bInActive, const TArray<FIFFormationSlot>& InSlots)
{
	bIsFormationPreviewActive = bInActive && !InSlots.IsEmpty();
	if (bIsFormationPreviewActive)
	{
		FormationPreviewSlots = InSlots;
	}
	else
	{
		FormationPreviewSlots.Reset();
	}
}

void AIFTacticalHUD::DrawHUD()
{
	Super::DrawHUD();

	// Marquee selection is painted in Slate via UIFTacticalHUDWidget::NativePaint (works while EnableGDT is active).
	// Formation facing is shown by the 3D MI_IF_SlotPreview ground decals; no 2D HUD arrows.
}
