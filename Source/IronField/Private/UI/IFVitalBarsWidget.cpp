#include "UI/IFVitalBarsWidget.h"

#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Core/IFGameState.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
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
		UpdateStaminaDisplay(InStaminaComp->GetStaminaPercent());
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
		UpdateStaminaDisplay(Stamina->GetStaminaPercent());
	}
}

void UIFVitalBarsWidget::SetInteractionPrompt(const FText& PromptText)
{
	ActiveInteractionPromptText = PromptText;
	if (IsValid(InteractionPromptText))
	{
		InteractionPromptText->SetText(PromptText);
	}
	RefreshInteractionPromptVisibility();
}

void UIFVitalBarsWidget::SetTacticalOverlayActive(bool bTacticalActive)
{
	bIsTacticalOverlayActive = bTacticalActive;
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

	EnsureHealthTrailMID();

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
		UpdateStaminaDisplay(Stamina->GetStaminaPercent());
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
			HealthBarMID->SetScalarParameterValue(TEXT("HoldDuration"), 0.18f);
			HealthBarMID->SetScalarParameterValue(TEXT("DrainDuration"), 0.45f);
			HealthBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), LastHealthPercent);
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), LastHealthPercent);
			HealthBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), -10.f);
			HealthBarFillImage->SetBrushFromMaterial(HealthBarMID);
		}
	}
}

void UIFVitalBarsWidget::BindTerritoryState()
{
	if (!IsValid(TerritoryStripBorder) && !IsValid(RespawnBannerBorder))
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
		}
	}
}

void UIFVitalBarsWidget::UnbindTerritoryState()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		GS->OnTerritoryCountsChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandleTerritoryCountsChanged);
		GS->OnPlayerRespawnCountdownChanged.RemoveDynamic(this, &UIFVitalBarsWidget::HandlePlayerRespawnCountdownChanged);
	}
	BoundGameState.Reset();
}

void UIFVitalBarsWidget::HandlePlayerRespawnCountdownChanged(int32 RemainingSeconds)
{
	if (!IsValid(RespawnBannerBorder))
	{
		return;
	}

	const bool bShow = (RemainingSeconds > 0);
	if (bShow && IsValid(RespawnCountdownText))
	{
		RespawnCountdownText->SetText(FText::Format(
			NSLOCTEXT("IronField", "RespawnCountdownFmt", "Respawning at Keep in {0}s..."),
			FText::AsNumber(RemainingSeconds)));
	}
	RespawnBannerBorder->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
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

	const bool bShow = !bIsTacticalOverlayActive && !ActiveInteractionPromptText.IsEmpty();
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
	UpdateStaminaDisplay(Percent);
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
		if (bSnapTrail || Clamped >= LastHealthPercent)
		{
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), Clamped);
			HealthBarMID->SetScalarParameterValue(TEXT("CurrentPercent"), Clamped);
			HealthBarMID->SetScalarParameterValue(TEXT("DamageTimestamp"), -10.f);
		}
		else
		{
			// GPU-driven trailing drain via Material Time node keeps this widget strictly zero-tick.
			const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
			HealthBarMID->SetScalarParameterValue(TEXT("PrevPercent"), LastHealthPercent);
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
				HealthText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Cur, Max)));
			}
		}
	}
}

void UIFVitalBarsWidget::UpdateStaminaDisplay(float Percent)
{
	const float Clamped = FMath::Clamp(Percent, 0.f, 1.f);
	if (FMath::IsNearlyEqual(Clamped, LastStaminaPercent, KINDA_SMALL_NUMBER))
	{
		return;
	}
	LastStaminaPercent = Clamped;

	if (IsValid(StaminaBar))
	{
		StaminaBar->SetPercent(Clamped);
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
				StaminaText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Cur, Max)));
			}
		}
	}
}
