#include "Castle/IFStructure.h"

#include "Castle/IFStructureBounds.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Stats/IFHealthComponent.h"
#include "UI/IFVitalBarsWidget.h"

void AIFStructure::RefreshOverheadWidget()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
	{
		OverheadWidget->BindToVitalComponents(HealthComponent, nullptr);

		FLinearColor BarColor = NeutralHealthBarColor;
		const uint8 RawTeamId = TeamID.GetId();
		if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
		{
			BarColor = Registry->GetFactionConfig(RawTeamId).HealthBarColor;
		}
		else if (RawTeamId == IFTeamIds::TeamA)
		{
			BarColor = TeamAHealthBarColor;
		}
		else if (RawTeamId == IFTeamIds::TeamB)
		{
			BarColor = TeamBHealthBarColor;
		}
		OverheadWidget->SetHealthBarColor(BarColor);
	}
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::HideOverheadWidgetImmediately()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	OverheadWidgetComponent->SetVisibility(false, true);
	OverheadWidgetComponent->SetHiddenInGame(true, true);
	OverheadWidgetComponent->SetComponentTickEnabled(false);
	if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
	{
		OverheadWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void AIFStructure::UpdateOverheadWidgetVisibility()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	const bool bHealthDepleted = IsValid(HealthComponent)
		&& (HealthComponent->IsDead() || HealthComponent->GetCurrentHealth() <= 0.f);
	if (!IsStructureAlive() || bHealthDepleted)
	{
		HideOverheadWidgetImmediately();
		return;
	}

	const bool bDamaged = IsValid(HealthComponent)
		&& (HealthComponent->GetCurrentHealth() < HealthComponent->GetMaxHealth() - KINDA_SMALL_NUMBER);
	if (!bDamaged)
	{
		bReceivedCombatDamage = false;
	}

	bool bShouldShow = false;
	if (IsUnderConstruction())
	{
		FGenericTeamId LocalPlayerTeam(IFTeamIds::TeamA);
		if (const UWorld* const World = GetWorld())
		{
			if (const APlayerController* const LocalPC = World->GetFirstPlayerController())
			{
				const FGenericTeamId ResolvedTeam = IFTeamUtils::GetActorTeamId(LocalPC);
				if (ResolvedTeam != FGenericTeamId::NoTeam)
				{
					LocalPlayerTeam = ResolvedTeam;
				}
			}
		}
		const bool bIsFriendlyToLocalPlayer = (TeamID == LocalPlayerTeam);
		bShouldShow = bIsFriendlyToLocalPlayer || bReceivedCombatDamage || bHostileRingHighlighted;
	}
	else
	{
		bShouldShow = bDamaged || bFriendlySelected || bHostileRingHighlighted;
	}

	// Toggle inner Slate visibility while keeping the Screen UWidgetComponent active so UE 5.8/5.9
	// never triggers RemoveWidgetFromScreen -> NativeDestruct on full-HP alive structures.
	OverheadWidgetComponent->SetHiddenInGame(false, true);
	OverheadWidgetComponent->SetVisibility(true);
	OverheadWidgetComponent->SetComponentTickEnabled(bShouldShow);
	if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
	{
		OverheadWidget->SetVisibility(bShouldShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void AIFStructure::HandleHealthChanged(float)
{
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::RefreshSelectionRingVisual()
{
	if (!IsValid(SelectionRingComponent))
	{
		return;
	}

	if (!IsStructureAlive() || (!bHostileRingHighlighted && !bFriendlySelected))
	{
		SelectionRingComponent->SetVisibility(false);
		if (IsValid(RangeRingComponent))
		{
			RangeRingComponent->SetVisibility(false);
		}
		if (IsValid(StructureMesh))
		{
			StructureMesh->SetOverlayMaterial(nullptr);
		}
		return;
	}

	if (IsValid(StructureMesh))
	{
		if (IsValid(SelectionOverlayMaterialHard))
		{
			if (!IsValid(SelectionOverlayMID) || LastSelectionOverlaySourceMat.Get() != SelectionOverlayMaterialHard.Get())
			{
				SelectionOverlayMID = UMaterialInstanceDynamic::Create(SelectionOverlayMaterialHard, this);
				LastSelectionOverlaySourceMat = SelectionOverlayMaterialHard;
			}
			if (IsValid(SelectionOverlayMID))
			{
				const FLinearColor OverlayColor = bHostileRingHighlighted
					? HostileSelectionOverlayColor
					: FriendlySelectionOverlayColor;
				SelectionOverlayMID->SetVectorParameterValue(TEXT("SelectionColor"), OverlayColor);
				SelectionOverlayMID->SetScalarParameterValue(TEXT("Intensity"), bHostileRingHighlighted ? 1.25f : 1.0f);
				StructureMesh->SetOverlayMaterial(SelectionOverlayMID);
			}
		}
		else
		{
			StructureMesh->SetOverlayMaterial(nullptr);
		}
	}

	const float ActiveRangeRadiusCm = bFriendlySelected ? GetRangeRingRadiusCm() : 0.f;
	IFStructureBounds::ApplyRangeRingDecalVisual(
		this,
		RangeRingComponent,
		ActiveRangeRadiusCm,
		RangeRingDecalMaterialHard,
		RangeRingMID,
		LastRangeRingSourceMat);

	UMaterialInterface* SourceMat = nullptr;
	if (bHostileRingHighlighted)
	{
		SourceMat = HostileSelectionDecalMaterialHard.Get();
	}
	else if (bFriendlySelected)
	{
		SourceMat = FriendlySelectionDecalMaterialHard.Get();
	}

	if (IsValid(SourceMat))
	{
		if (!IsValid(SelectionOutlineMID) || LastSelectionOutlineSourceMat.Get() != SourceMat)
		{
			SelectionOutlineMID = UMaterialInstanceDynamic::Create(SourceMat, this);
			LastSelectionOutlineSourceMat = SourceMat;
		}
		SelectionRingComponent->SetDecalMaterial(IsValid(SelectionOutlineMID) ? SelectionOutlineMID : SourceMat);
	}
	SelectionRingComponent->SetVisibility(true);
}
