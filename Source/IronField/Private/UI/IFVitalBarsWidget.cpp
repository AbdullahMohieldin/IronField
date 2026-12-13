#include "UI/IFVitalBarsWidget.h"

#define LOCTEXT_NAMESPACE "IronFieldUI"

#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Core/IFGameState.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "UI/IFInteractionPromptWidget.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFVitalBarsWidget::BindToVitalComponents(UIFHealthComponent* InHealthComp, UIFStaminaComponent* InStaminaComp)
{
	UnbindVitalComponents();

	if (IsValid(InHealthComp))
	{
		BoundHealthComponent = InHealthComp;
		InHealthComp->OnHealthChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandleHealthChanged);
		UpdateHealthDisplay(InHealthComp->GetHealthPercent(), true);
	}

	if (IsValid(InStaminaComp))
	{
		BoundStaminaComponent = InStaminaComp;
		InStaminaComp->OnStaminaChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandleStaminaChanged);
		if (IsValid(StaminaBar))
		{
			StaminaBar->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (IsValid(StaminaText))
		{
			StaminaText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		UpdateStaminaDisplay(InStaminaComp->GetStaminaPercent(), true);
	}
	else
	{
		if (IsValid(StaminaBar))
		{
			StaminaBar->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (IsValid(StaminaText))
		{
			StaminaText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UIFVitalBarsWidget::SetHealthBarColor(const FLinearColor& Color)
{
	if (IsValid(HealthBar))
	{
		HealthBar->SetFillColorAndOpacity(Color);
	}
	if (IsValid(HealthBarMID))
	{
		HealthBarMID->SetVectorParameterValue(TEXT("FillColor"), Color);
	}
}

void UIFVitalBarsWidget::UnbindVitalComponents()
{
	UnsubscribeVitalDelegates();
	BoundHealthComponent.Reset();
	BoundStaminaComponent.Reset();
	LastHealthPercent = 1.f;
	LastStaminaPercent = -1.f;
	LastDisplayedHealth = INDEX_NONE;
	LastDisplayedMaxHealth = INDEX_NONE;
	LastDisplayedStamina = INDEX_NONE;
	LastDisplayedMaxStamina = INDEX_NONE;
}

void UIFVitalBarsWidget::SyncFromBoundComponents()
{
	if (const UIFHealthComponent* const Health = BoundHealthComponent.Get())
	{
		UpdateHealthDisplay(Health->GetHealthPercent(), true);
	}

	if (const UIFStaminaComponent* const Stamina = BoundStaminaComponent.Get())
	{
		UpdateStaminaDisplay(Stamina->GetStaminaPercent(), true);
	}
}

void UIFVitalBarsWidget::SetInteractionPrompt(const FText& PromptText)
{
	ActiveInteractionPromptText = PromptText;
	if (IsValid(InteractionPromptWidget))
	{
		InteractionPromptWidget->SetInteractionPrompt(PromptText);
	}
	if (IsValid(InteractionPromptText))
	{
		InteractionPromptText->SetText(PromptText);
	}
	RefreshInteractionPromptVisibility();
}

void UIFVitalBarsWidget::SetTacticalOverlayActive(bool bTacticalActive)
{
	bIsTacticalOverlayActive = bTacticalActive;
	if (IsValid(VitalBarsContainer))
	{
		VitalBarsContainer->SetVisibility(bTacticalActive ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (IsValid(InteractionPromptWidget))
	{
		InteractionPromptWidget->SetTacticalOverlayActive(bTacticalActive);
	}
	if (IsValid(TacticalModeBanner))
	{
		TacticalModeBanner->SetVisibility(bTacticalActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	RefreshInteractionPromptVisibility();
}

void UIFVitalBarsWidget::UnsubscribeVitalDelegates()
{
	if (UIFHealthComponent* const Health = BoundHealthComponent.Get())
	{
		Health->OnHealthChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandleHealthChanged);
	}

	if (UIFStaminaComponent* const Stamina = BoundStaminaComponent.Get())
	{
		Stamina->OnStaminaChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandleStaminaChanged);
	}
}

void UIFVitalBarsWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(HealthText) && IsValid(StyleAsset))
	{
		// Compact Designer-authored overhead labels (<= 9.5pt) keep their size/alignment; HUD-scale labels normalize to 10.5pt.
		if (HealthText->GetFont().Size > 9.5f)
		{
			HealthText->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 10.5f, 0));
		}
		HealthText->SetColorAndOpacity(FLinearColor::White);
		HealthText->SetShadowOffset(FVector2D(1.f, 1.f));
		HealthText->SetShadowColorAndOpacity(StyleAsset->TextOutlineColor);
	}

	EnsureHealthTrailMID();
	EnsureStaminaMID();

	// Re-subscribe cleanly if a Screen-space UWidgetComponent ever removes and re-adds the widget.
	if (UIFHealthComponent* const Health = BoundHealthComponent.Get())
	{
		Health->OnHealthChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandleHealthChanged);
		UpdateHealthDisplay(Health->GetHealthPercent(), true);
	}

	if (UIFStaminaComponent* const Stamina = BoundStaminaComponent.Get())
	{
		Stamina->OnStaminaChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandleStaminaChanged);
		if (IsValid(StaminaBar))
		{
			StaminaBar->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (IsValid(StaminaText))
		{
			StaminaText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		UpdateStaminaDisplay(Stamina->GetStaminaPercent(), true);
	}
	else if (BoundHealthComponent.IsValid())
	{
		if (IsValid(StaminaBar))
		{
			StaminaBar->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (IsValid(StaminaText))
		{
			StaminaText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	BindTerritoryState();
	RefreshInteractionPromptVisibility();
}

void UIFVitalBarsWidget::NativeDestruct()
{
	// Keep weak component references intact so NativeConstruct can re-bind if re-added to viewport.
	UnsubscribeVitalDelegates();
	UnbindTerritoryState();
	Super::NativeDestruct();
}

void UIFVitalBarsWidget::EnsureHealthTrailMID()
{
	if (!IsValid(HealthBarFillImage) || IsValid(HealthBarMID))
	{
		return;
	}

	if (IsValid(StyleAsset) && IsValid(StyleAsset->VitalBarMaterial))
	{
		HealthBarMID = UMaterialInstanceDynamic::Create(StyleAsset->VitalBarMaterial, this);
		if (IsValid(HealthBarMID))
		{
			HealthBarMID->SetVectorParameterValue(TEXT("FillColor"), StyleAsset->VitalHealthFill);
			HealthBarMID->SetVectorParameterValue(TEXT("TrailColor"), StyleAsset->VitalHealthTrail);
			HealthBarMID->SetVectorParameterValue(TEXT("TrackColor"), StyleAsset->SurfaceIronElevated);
			HealthBarMID->SetScalarParameterValue(TEXT("HoldDuration"), 0.25f);
			HealthBarMID->SetScalarParameterValue(TEXT("DrainDuration"), 0.55f);
			HealthBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), LastHealthPercent);
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), LastHealthPercent);
			HealthBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), -10.f);
			HealthBarFillImage->SetBrushFromMaterial(HealthBarMID);
		}
	}
}

void UIFVitalBarsWidget::EnsureStaminaMID()
{
	if (!IsValid(StaminaBarFillImage) || IsValid(StaminaBarMID))
	{
		return;
	}

	if (IsValid(StyleAsset) && IsValid(StyleAsset->VitalBarMaterial))
	{
		StaminaBarMID = UMaterialInstanceDynamic::Create(StyleAsset->VitalBarMaterial, this);
		if (IsValid(StaminaBarMID))
		{
			const float InitPct = LastStaminaPercent >= 0.f ? LastStaminaPercent : 1.f;
			StaminaBarMID->SetVectorParameterValue(TEXT("FillColor"), StyleAsset->VitalStaminaFill);
			StaminaBarMID->SetVectorParameterValue(TEXT("TrailColor"), StyleAsset->VitalStaminaFill);
			StaminaBarMID->SetVectorParameterValue(TEXT("TrackColor"), StyleAsset->SurfaceIronElevated);
			StaminaBarMID->SetScalarParameterValue(TEXT("HoldDuration"), 0.0f);
			StaminaBarMID->SetScalarParameterValue(TEXT("DrainDuration"), 0.14f);
			StaminaBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), InitPct);
			StaminaBarMID->SetScalarParameterValue(TEXT("PrevPercent"), InitPct);
			StaminaBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), -10.f);
			StaminaBarFillImage->SetBrushFromMaterial(StaminaBarMID);
		}
	}
}

void UIFVitalBarsWidget::BindTerritoryState()
{
	if (!IsValid(TerritoryStripBorder) && !IsValid(RespawnBannerBorder) && !IsValid(InteractionPromptWidget) && !IsValid(InteractionPromptBorder))
	{
		return;
	}

	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			BoundGameState = GS;
			if (IsValid(TerritoryStripBorder))
			{
				GS->OnTerritoryCountsChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandleTerritoryCountsChanged);
				TMap<uint8, int32> CountsByTeam;
				GS->GetTerritoryCountsByTeam(CountsByTeam);
				HandleTerritoryCountsChanged(
					CountsByTeam.FindRef(IFTeamIds::TeamA),
					CountsByTeam.FindRef(IFTeamIds::TeamB),
					CountsByTeam.FindRef(IFTeamIds::TeamC),
					CountsByTeam.FindRef(IFTeamIds::Neutral));
			}
			if (IsValid(RespawnBannerBorder))
			{
				GS->OnPlayerRespawnCountdownChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandlePlayerRespawnCountdownChanged);
				HandlePlayerRespawnCountdownChanged(GS->GetPlayerRespawnCountdownSeconds());
			}
			GS->OnPlayerRespawnStateChanged.AddUniqueDynamic(this, &UIFVitalBarsWidget::HandlePlayerRespawnStateChanged);
			HandlePlayerRespawnStateChanged(GS->GetPlayerRespawnState());
		}
	}
}

void UIFVitalBarsWidget::UnbindTerritoryState()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		GS->OnTerritoryCountsChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandleTerritoryCountsChanged);
		GS->OnPlayerRespawnCountdownChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandlePlayerRespawnCountdownChanged);
		GS->OnPlayerRespawnStateChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandlePlayerRespawnStateChanged);
	}
	BoundGameState.Reset();
}

void UIFVitalBarsWidget::HandlePlayerRespawnCountdownChanged(int32 RemainingSeconds)
{
	LastRespawnState.RemainingSeconds = RemainingSeconds;
	ApplyRespawnBannerFromState();
}

void UIFVitalBarsWidget::HandlePlayerRespawnStateChanged(FIFPlayerRespawnState State)
{
	LastRespawnState = State;
	ApplyRespawnBannerFromState();
}

void UIFVitalBarsWidget::ApplyRespawnBannerFromState()
{
	if (IsValid(RespawnBannerBorder))
	{
		const bool bShow = (LastRespawnState.RemainingSeconds > 0);
		if (bShow && IsValid(RespawnCountdownText))
		{
			RespawnCountdownText->SetText(FText::Format(
				LastRespawnState.bRespawnAtKeep
					? LOCTEXT("RespawnAtKeepFmt", "Respawning at Keep in {0}s...")
					: LOCTEXT("RespawnAtFlagFmt", "Respawning at Flag in {0}s..."),
				FText::AsNumber(LastRespawnState.RemainingSeconds)));
		}
		RespawnBannerBorder->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	RefreshInteractionPromptVisibility();
}

void UIFVitalBarsWidget::HandleTerritoryCountsChanged(int32 TeamACount, int32 TeamBCount, int32 TeamCCount, int32 NeutralCount)
{
	if (IsValid(TeamATerritoryCountText))
	{
		TeamATerritoryCountText->SetText(FText::AsNumber(TeamACount));
	}
	if (IsValid(TeamBTerritoryCountText))
	{
		TeamBTerritoryCountText->SetText(FText::AsNumber(TeamBCount));
	}
	if (IsValid(TeamCTerritoryCountText))
	{
		TeamCTerritoryCountText->SetText(FText::AsNumber(TeamCCount));
	}
	if (IsValid(NeutralTerritoryCountText))
	{
		NeutralTerritoryCountText->SetText(FText::AsNumber(NeutralCount));
	}
	if (IsValid(TerritoryStripBorder))
	{
		const bool bHasTerritories = (TeamACount + TeamBCount + TeamCCount + NeutralCount) > 0;
		TerritoryStripBorder->SetVisibility(bHasTerritories ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UIFVitalBarsWidget::RefreshInteractionPromptVisibility()
{
	if (!IsValid(InteractionPromptBorder))
	{
		return;
	}

	const bool bShow = !bIsTacticalOverlayActive && !ActiveInteractionPromptText.IsEmpty() && LastRespawnState.RemainingSeconds <= 0;
	InteractionPromptBorder->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UIFVitalBarsWidget::HandleHealthChanged(float Percent)
{
	const ESlateVisibility CurrentVisibility = GetVisibility();
	if (CurrentVisibility == ESlateVisibility::Collapsed || CurrentVisibility == ESlateVisibility::Hidden)
	{
		return;
	}
	UpdateHealthDisplay(Percent, false);
}

void UIFVitalBarsWidget::HandleStaminaChanged(float Percent)
{
	const ESlateVisibility CurrentVisibility = GetVisibility();
	if (CurrentVisibility == ESlateVisibility::Collapsed || CurrentVisibility == ESlateVisibility::Hidden)
	{
		return;
	}
	UpdateStaminaDisplay(Percent, false);
}

void UIFVitalBarsWidget::UpdateHealthDisplay(float Percent, bool bSnapTrail)
{
	const float Clamped = FMath::Clamp(Percent, 0.f, 1.f);
	if (!bSnapTrail && FMath::IsNearlyEqual(Clamped, LastHealthPercent, KINDA_SMALL_NUMBER))
	{
		return;
	}

	if (IsValid(HealthBar))
	{
		HealthBar->SetPercent(Clamped);
	}

	EnsureHealthTrailMID();
	if (IsValid(HealthBarMID))
	{
		// Slate UI MaterialExpressionTime samples (FPlatformTime::Seconds() - GStartTime), not World->GetRealTimeSeconds().
		const float Now = static_cast<float>(FPlatformTime::Seconds() - GStartTime);
		if (bSnapTrail)
		{
			HealthPrevPercent = Clamped;
			HealthChangeTime = -10.f;
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), Clamped);
			HealthBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), Clamped);
			HealthBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), -10.f);
		}
		else if (Clamped < LastHealthPercent)
		{
			// Preserve an in-flight trail peak when taking rapid consecutive hits so the trail stays smooth.
			const float Elapsed = FMath::Max(0.f, Now - HealthChangeTime - 0.25f);
			const float Alpha = FMath::Clamp(Elapsed / 0.55f, 0.f, 1.f);
			const float Eased = 1.f - FMath::Pow(1.f - Alpha, 3.f);
			const float CurrentTrail = FMath::Max(LastHealthPercent, FMath::Lerp(HealthPrevPercent, LastHealthPercent, Eased));
			HealthPrevPercent = CurrentTrail;
			HealthChangeTime = Now;
			HealthBarMID->SetScalarParameterValue(TEXT("HoldDuration"), 0.25f);
			HealthBarMID->SetScalarParameterValue(TEXT("DrainDuration"), 0.55f);
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), HealthPrevPercent);
			HealthBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), Clamped);
			HealthBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), Now);
		}
		else
		{
			// Smooth GPU fill glide on healing/regen ticks (zero stepping, zero NativeTick).
			HealthPrevPercent = LastHealthPercent;
			HealthChangeTime = Now;
			HealthBarMID->SetScalarParameterValue(TEXT("HoldDuration"), 0.0f);
			HealthBarMID->SetScalarParameterValue(TEXT("DrainDuration"), 0.85f);
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), HealthPrevPercent);
			HealthBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), Clamped);
			HealthBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), Now);
		}
	}
	LastHealthPercent = Clamped;

	if (IsValid(HealthText))
	{
		if (const UIFHealthComponent* const Health = BoundHealthComponent.Get())
		{
			const int32 Cur = FMath::RoundToInt(Health->GetCurrentHealth());
			const int32 Max = FMath::RoundToInt(Health->GetMaxHealth());
			if (Cur != LastDisplayedHealth || Max != LastDisplayedMaxHealth)
			{
				LastDisplayedHealth = Cur;
				LastDisplayedMaxHealth = Max;
				HealthText->SetText(FText::Format(
					LOCTEXT("VitalValueFmt", "{0} / {1}"),
					FText::AsNumber(Cur),
					FText::AsNumber(Max)));
			}
		}
	}
}

void UIFVitalBarsWidget::UpdateStaminaDisplay(float Percent, bool bSnap)
{
	const float Clamped = FMath::Clamp(Percent, 0.f, 1.f);
	if (!bSnap && FMath::IsNearlyEqual(Clamped, LastStaminaPercent, KINDA_SMALL_NUMBER))
	{
		return;
	}
	const float Previous = LastStaminaPercent >= 0.f ? LastStaminaPercent : Clamped;
	LastStaminaPercent = Clamped;

	if (IsValid(StaminaBar))
	{
		StaminaBar->SetPercent(Clamped);
	}

	EnsureStaminaMID();
	if (IsValid(StaminaBarMID))
	{
		const float Now = static_cast<float>(FPlatformTime::Seconds() - GStartTime);
		if (bSnap)
		{
			StaminaPrevPercent = Clamped;
			StaminaChangeTime = -10.f;
			StaminaBarMID->SetScalarParameterValue(TEXT("PrevPercent"), Clamped);
			StaminaBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), Clamped);
			StaminaBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), -10.f);
		}
		else
		{
			StaminaPrevPercent = Previous;
			StaminaChangeTime = Now;
			StaminaBarMID->SetScalarParameterValue(TEXT("HoldDuration"), 0.0f);
			StaminaBarMID->SetScalarParameterValue(TEXT("DrainDuration"), 0.14f);
			StaminaBarMID->SetScalarParameterValue(TEXT("PrevPercent"), StaminaPrevPercent);
			StaminaBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), Clamped);
			StaminaBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), Now);
		}
	}

	if (IsValid(StaminaText))
	{
		if (const UIFStaminaComponent* const Stamina = BoundStaminaComponent.Get())
		{
			const int32 Cur = FMath::RoundToInt(Stamina->GetCurrentStamina());
			const int32 Max = FMath::RoundToInt(Stamina->GetMaxStamina());
			if (Cur != LastDisplayedStamina || Max != LastDisplayedMaxStamina)
			{
				LastDisplayedStamina = Cur;
				LastDisplayedMaxStamina = Max;
				StaminaText->SetText(FText::Format(
					LOCTEXT("VitalValueFmt", "{0} / {1}"),
					FText::AsNumber(Cur),
					FText::AsNumber(Max)));
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
