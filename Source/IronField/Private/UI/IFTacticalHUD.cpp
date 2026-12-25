#include "UI/IFTacticalHUD.h"

#include "Engine/Canvas.h"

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

void AIFTacticalHUD::DrawMarqueeBox()
{
	const float MinX = FMath::Min(MarqueeStartScreenPos.X, MarqueeCurrentScreenPos.X);
	const float MinY = FMath::Min(MarqueeStartScreenPos.Y, MarqueeCurrentScreenPos.Y);
	const float MaxX = FMath::Max(MarqueeStartScreenPos.X, MarqueeCurrentScreenPos.X);
	const float MaxY = FMath::Max(MarqueeStartScreenPos.Y, MarqueeCurrentScreenPos.Y);
	const float Width = MaxX - MinX;
	const float Height = MaxY - MinY;

	if (Width < 2.f && Height < 2.f)
	{
		return;
	}

	DrawRect(MarqueeFillColor, MinX, MinY, Width, Height);

	DrawLine(MinX, MinY, MaxX, MinY, MarqueeBorderColor, MarqueeBorderThickness);
	DrawLine(MaxX, MinY, MaxX, MaxY, MarqueeBorderColor, MarqueeBorderThickness);
	DrawLine(MaxX, MaxY, MinX, MaxY, MarqueeBorderColor, MarqueeBorderThickness);
	DrawLine(MinX, MaxY, MinX, MinY, MarqueeBorderColor, MarqueeBorderThickness);
}
