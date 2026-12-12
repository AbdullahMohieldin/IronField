#include "UI/IFInteractionPromptWidget.h"

#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Core/IFPlayerController.h"
#include "Engine/World.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "UI/IFKeyBadgeWidget.h"

void UIFInteractionPromptWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BindExternalState();
	RefreshPromptVisibility();
}

void UIFInteractionPromptWidget::NativeDestruct()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		GS->OnPlayerRespawnStateChanged.RemoveDynamic(this, &UIFInteractionPromptWidget::HandlePlayerRespawnStateChanged);
	}
	BoundGameState.Reset();
	if (UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get())
	{
		Tactical->OnTacticalModeChanged.RemoveDynamic(this, &UIFInteractionPromptWidget::HandleTacticalModeChanged);
	}
	BoundTacticalComponent.Reset();
	Super::NativeDestruct();
}

void UIFInteractionPromptWidget::SetInteractionPrompt(const FText& PromptText)
{
	ActivePromptText = PromptText;
	if (IsValid(PromptVerbText))
	{
		PromptVerbText->SetText(PromptText);
	}
	RefreshPromptVisibility();
}

void UIFInteractionPromptWidget::SetTacticalOverlayActive(bool bTacticalActive)
{
	bTacticalOverlayActive = bTacticalActive;
	RefreshPromptVisibility();
}

void UIFInteractionPromptWidget::HandleTacticalModeChanged(bool bIsTacticalModeActive)
{
	bTacticalOverlayActive = bIsTacticalModeActive;
	RefreshPromptVisibility();
}

void UIFInteractionPromptWidget::HandlePlayerRespawnStateChanged(FIFPlayerRespawnState State)
{
	bPlayerDead = State.RemainingSeconds > 0;
	RefreshPromptVisibility();
}

void UIFInteractionPromptWidget::BindExternalState()
{
	if (const AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()); IsValid(PC))
	{
		if (UIFTacticalCommandComponent* const Tactical = PC->GetTacticalCommandComponent())
		{
			BoundTacticalComponent = Tactical;
			Tactical->OnTacticalModeChanged.AddUniqueDynamic(this, &UIFInteractionPromptWidget::HandleTacticalModeChanged);
			bTacticalOverlayActive = Tactical->IsTacticalModeActive();
		}
	}

	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			BoundGameState = GS;
			GS->OnPlayerRespawnStateChanged.AddUniqueDynamic(this, &UIFInteractionPromptWidget::HandlePlayerRespawnStateChanged);
			bPlayerDead = GS->GetPlayerRespawnState().RemainingSeconds > 0;
		}
	}
}

void UIFInteractionPromptWidget::RefreshPromptVisibility()
{
	const bool bShow = !ActivePromptText.IsEmpty() && !bTacticalOverlayActive && !bPlayerDead;
	const ESlateVisibility NewVisibility = bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (IsValid(PromptRoot))
	{
		PromptRoot->SetVisibility(NewVisibility);
	}
	else
	{
		SetVisibility(NewVisibility);
	}
}
