#include "UI/IFTerritorySegmentWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"

void UIFTerritorySegmentWidget::SetSegmentData(uint8 TeamId, float FillFraction, const FLinearColor& FillTintColor, const FLinearColor& EmblemTintColor, UTexture2D* EmblemTexture, bool bEliminated)
{
	CurrentTeamId = TeamId;
	CurrentFillFraction = FMath::Max(0.f, FillFraction);
	bSegmentEliminated = bEliminated;

	if (IsValid(FillImage))
	{
		FLinearColor FillTint = FillTintColor;
		if (bEliminated)
		{
			FillTint.R *= 0.35f;
			FillTint.G *= 0.35f;
			FillTint.B *= 0.35f;
			FillTint.A = 0.35f;
		}
		FillImage->SetBrushTintColor(FSlateColor(FillTint));
	}

	if (IsValid(EmblemImage))
	{
		if (IsValid(EmblemTexture))
		{
			EmblemImage->SetBrushFromTexture(EmblemTexture);
		}
		FLinearColor EmblemTint = EmblemTintColor;
		if (bEliminated)
		{
			EmblemTint.R *= 0.35f;
			EmblemTint.G *= 0.35f;
			EmblemTint.B *= 0.35f;
			EmblemTint.A = 0.40f;
		}
		EmblemImage->SetBrushTintColor(FSlateColor(EmblemTint));
	}

	if (UHorizontalBoxSlot* const BoxSlot = Cast<UHorizontalBoxSlot>(Slot))
	{
		FSlateChildSize ChildSize(ESlateSizeRule::Fill);
		ChildSize.Value = CurrentFillFraction;
		BoxSlot->SetSize(ChildSize);
	}
}

void UIFTerritorySegmentWidget::PlayGainPulse()
{
	if (IsValid(GainPulseAnimation))
	{
		PlayAnimation(GainPulseAnimation);
	}
}
