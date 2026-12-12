#include "UI/IFCommanderFallenWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Core/IFGameState.h"
#include "Core/IFPlayerController.h"
#include "Engine/World.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "UI/IFUIStyleDataAsset.h"

#define LOCTEXT_NAMESPACE "IronFieldUI"

void UIFCommanderFallenWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(StyleAsset) && IsValid(RespawnProgressBar))
	{
		RespawnProgressBar->SetFillColorAndOpacity(StyleAsset->RespawnDangerColor);
	}

	BindExternalState();
	ApplyState();
}

void UIFCommanderFallenWidget::NativeDestruct()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		GS->OnPlayerRespawnStateChanged.RemoveDynamic(this, &UIFCommanderFallenWidget::HandlePlayerRespawnStateChanged);
	}
	BoundGameState.Reset();
	if (UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get())
	{
		Tactical->OnTacticalModeChanged.RemoveDynamic(this, &UIFCommanderFallenWidget::HandleTacticalModeChanged);
	}
	BoundTacticalComponent.Reset();
	Super::NativeDestruct();
}

void UIFCommanderFallenWidget::BindExternalState()
{
	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			BoundGameState = GS;
			GS->OnPlayerRespawnStateChanged.AddUniqueDynamic(this, &UIFCommanderFallenWidget::HandlePlayerRespawnStateChanged);
			LastState = GS->GetPlayerRespawnState();
		}
	}

	if (const AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()); IsValid(PC))
	{
		if (UIFTacticalCommandComponent* const Tactical = PC->GetTacticalCommandComponent())
		{
			BoundTacticalComponent = Tactical;
			Tactical->OnTacticalModeChanged.AddUniqueDynamic(this, &UIFCommanderFallenWidget::HandleTacticalModeChanged);
			bTacticalActive = Tactical->IsTacticalModeActive();
		}
	}
}

void UIFCommanderFallenWidget::RefreshFromState()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		LastState = GS->GetPlayerRespawnState();
	}
	ApplyState();
}

void UIFCommanderFallenWidget::HandlePlayerRespawnStateChanged(FIFPlayerRespawnState State)
{
	LastState = State;
	ApplyState();
}

void UIFCommanderFallenWidget::HandleTacticalModeChanged(bool bIsTacticalModeActive)
{
	bTacticalActive = bIsTacticalModeActive;
	ApplyState();
}

void UIFCommanderFallenWidget::ApplyState()
{
	const bool bDead = LastState.RemainingSeconds > 0;
	const bool bDeathStarted = bDead && !bWasDead;
	const bool bReviveStarted = !bDead && bWasDead;
	const bool bNewRespawnWindow = bDead && LastState.TotalSeconds != DrainTotalSeconds;
	bWasDead = bDead;

	if (bDead)
	{
		if (IsValid(DeathVignetteImage))
		{
			DeathVignetteImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (IsValid(BannerContainer))
		{
			BannerContainer->SetVisibility(!bTacticalActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (IsValid(CompactContainer))
		{
			CompactContainer->SetVisibility(bTacticalActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (bDeathStarted && IsValid(FadeOverlayAnim))
		{
			PlayAnimationForward(FadeOverlayAnim);
		}
	}
	else
	{
		if (IsValid(CompactContainer))
		{
			CompactContainer->SetVisibility(ESlateVisibility::Collapsed);
		}
		DrainTotalSeconds = 0;
		if (IsValid(RespawnDrainAnim))
		{
			StopAnimation(RespawnDrainAnim);
		}
		// Fade out over the authored curve; OnAnimationFinished collapses the overlay afterwards.
		if (bReviveStarted && IsValid(FadeOverlayAnim))
		{
			PlayAnimationReverse(FadeOverlayAnim);
		}
		else if (!IsValid(FadeOverlayAnim) || !IsAnimationPlaying(FadeOverlayAnim))
		{
			CollapseOverlay();
		}
		return;
	}

	FNumberFormattingOptions NumberOptions;
	NumberOptions.MinimumIntegralDigits = 2;
	NumberOptions.MaximumIntegralDigits = 3;
	const FText Countdown = FText::Format(
		LOCTEXT("RespawnCountdownSecondsFmt", "{0}s"),
		FText::AsNumber(LastState.RemainingSeconds, &NumberOptions));

	if (IsValid(CountdownText))
	{
		CountdownText->SetText(Countdown);
	}
	if (IsValid(CompactTimerText))
	{
		CompactTimerText->SetText(Countdown);
	}
	if (IsValid(DestinationText))
	{
		DestinationText->SetText(LastState.bRespawnAtKeep
			? LOCTEXT("RespawningAtKeep", "Respawning at Keep")
			: LOCTEXT("RespawningAtFlag", "Respawning at Flag"));
	}
	if (!IsValid(RespawnProgressBar))
	{
		return;
	}

	const float Percent = LastState.TotalSeconds > 0
		? FMath::Clamp(static_cast<float>(LastState.RemainingSeconds) / static_cast<float>(LastState.TotalSeconds), 0.f, 1.f)
		: 0.f;
	if (!IsValid(RespawnDrainAnim))
	{
		RespawnProgressBar->SetPercent(Percent);
		return;
	}

	// One authored 1s 1->0 drain stretched over the whole respawn window; per-second updates only touch the text.
	if (bDeathStarted || bNewRespawnWindow)
	{
		DrainTotalSeconds = LastState.TotalSeconds;
		const float AnimLength = FMath::Max(KINDA_SMALL_NUMBER, RespawnDrainAnim->GetEndTime() - RespawnDrainAnim->GetStartTime());
		const float StartAtTime = (1.f - Percent) * AnimLength;
		const float PlaybackSpeed = AnimLength / static_cast<float>(FMath::Max(1, LastState.TotalSeconds));
		PlayAnimation(RespawnDrainAnim, StartAtTime, 1, EUMGSequencePlayMode::Forward, PlaybackSpeed);
	}
}

void UIFCommanderFallenWidget::CollapseOverlay()
{
	if (IsValid(DeathVignetteImage))
	{
		DeathVignetteImage->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(BannerContainer))
	{
		BannerContainer->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(CompactContainer))
	{
		CompactContainer->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UIFCommanderFallenWidget::OnAnimationFinished_Implementation(const UWidgetAnimation* Animation)
{
	Super::OnAnimationFinished_Implementation(Animation);

	if (Animation == FadeOverlayAnim && !bWasDead)
	{
		CollapseOverlay();
	}
}

#undef LOCTEXT_NAMESPACE
