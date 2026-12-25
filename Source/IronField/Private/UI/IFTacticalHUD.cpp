#include "UI/IFTacticalHUD.h"

void AIFTacticalHUD::DrawHUD()
{
	Super::DrawHUD();

	// Marquee selection is painted in Slate via UIFTacticalHUDWidget::NativePaint (works while EnableGDT is active).
	// Formation facing is shown by the 3D MI_IF_SlotPreview ground decals; no 2D HUD arrows.
}
