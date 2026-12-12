#include "UI/IFModeToggleWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Image.h"
#include "Core/IFPlayerController.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFModeToggleWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(StyleAsset))
	{
		if (IsValid(ActionModeIcon) && IsValid(StyleAsset->IconModeAction))
		{
			ActionModeIcon->SetBrushFromTexture(StyleAsset->IconModeAction);
		}
		if (IsValid(TacticalModeIcon) && IsValid(StyleAsset->IconModeTactical))
		{
			TacticalModeIcon->SetBrushFromTexture(StyleAsset->IconModeTactical);
		}
		if (IsValid(ActionModeUnderline))
		{
			ActionModeUnderline->SetBrushTintColor(FSlateColor(StyleAsset->ModeActiveUnderlineColor));
		}
		if (IsValid(TacticalModeUnderline))
		{
			TacticalModeUnderline->SetBrushTintColor(FSlateColor(StyleAsset->ModeActiveUnderlineColor));
		}
	}

	BindTacticalComponent();
	SetTacticalModeActive(bTacticalActive);
}

void UIFModeToggleWidget::NativeDestruct()
{
	if (UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get())
	{
		Tactical->OnTacticalModeChanged.RemoveDynamic(this, &UIFModeToggleWidget::HandleTacticalModeChanged);
	}
	BoundTacticalComponent.Reset();
	Super::NativeDestruct();
}

void UIFModeToggleWidget::BindTacticalComponent()
{
	if (const AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()); IsValid(PC))
	{
		if (UIFTacticalCommandComponent* const Tactical = PC->GetTacticalCommandComponent())
		{
			BoundTacticalComponent = Tactical;
			Tactical->OnTacticalModeChanged.AddUniqueDynamic(this, &UIFModeToggleWidget::HandleTacticalModeChanged);
			bTacticalActive = Tactical->IsTacticalModeActive();
		}
	}
}

void UIFModeToggleWidget::HandleTacticalModeChanged(bool bIsTacticalModeActive)
{
	SetTacticalModeActive(bIsTacticalModeActive);
}

void UIFModeToggleWidget::SetTacticalModeActive(bool bTacticalActiveNew)
{
	bTacticalActive = bTacticalActiveNew;

	if (IsValid(ActionModeUnderline))
	{
		ActionModeUnderline->SetRenderOpacity(bTacticalActive ? 0.f : 1.f);
	}
	if (IsValid(TacticalModeUnderline))
	{
		TacticalModeUnderline->SetRenderOpacity(bTacticalActive ? 1.f : 0.f);
	}

	if (IsValid(ModeShiftAnimation))
	{
		// Designer-authored 150ms shift: forward = Action -> Tactical, reverse = back to Action.
		PlayAnimation(ModeShiftAnimation, 0.f, 1, bTacticalActive ? EUMGSequencePlayMode::Forward : EUMGSequencePlayMode::Reverse);
	}
	else
	{
		if (IsValid(ActionModeIcon))
		{
			ActionModeIcon->SetRenderOpacity(bTacticalActive ? 0.35f : 1.0f);
		}
		if (IsValid(TacticalModeIcon))
		{
			TacticalModeIcon->SetRenderOpacity(bTacticalActive ? 1.0f : 0.35f);
		}
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);
}
