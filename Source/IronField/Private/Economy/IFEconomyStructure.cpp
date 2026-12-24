#include "Economy/IFEconomyStructure.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"

AIFEconomyStructure::AIFEconomyStructure()
{
}

void AIFEconomyStructure::BeginPlay()
{
	Super::BeginPlay();

	RefreshBonusZoneMultiplier();
	NotifyEconomyNetRatesChanged();
}

void AIFEconomyStructure::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
	NotifyEconomyNetRatesChanged();
}

void AIFEconomyStructure::OnTeamChanged(FGenericTeamId, FGenericTeamId)
{
	NotifyEconomyNetRatesChanged();
}

void AIFEconomyStructure::OnStructureActivated()
{
	Super::OnStructureActivated();
	NotifyEconomyNetRatesChanged();
}

void AIFEconomyStructure::OnStructureDeactivated()
{
	Super::OnStructureDeactivated();
	NotifyEconomyNetRatesChanged();
}

void AIFEconomyStructure::OnStructureRelocated()
{
	Super::OnStructureRelocated();
	RefreshBonusZoneMultiplier();
	NotifyEconomyNetRatesChanged();
}

void AIFEconomyStructure::OnStructureDestroyedFeedback()
{
	Super::OnStructureDestroyedFeedback();
	NotifyEconomyNetRatesChanged();
}

int32 AIFEconomyStructure::GetBaseYieldPerCycle() const
{
	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	const UIFEconomyConfig* const Config = IsValid(Economy) ? Economy->GetEconomyConfig() : GetDefault<UIFEconomyConfig>();
	if (IsValid(Config))
	{
		switch (GetStructureType())
		{
		case EIFStructureType::GoldMine:       return FMath::Max(1, Config->SupplyBayBaseSuppliesPerCycle);
		case EIFStructureType::PowerExtractor: return FMath::Max(1, Config->PowerExtractorBasePowerPerCycle);
		case EIFStructureType::Farm:           return FMath::Max(1, Config->FarmBaseFoodPerCycle);
		default:                               break;
		}
	}
	switch (GeneratedResource)
	{
	case EIFResourceType::Power: return 12;
	case EIFResourceType::Food:  return 18;
	default:                     return 15;
	}
}

int32 AIFEconomyStructure::GetEffectiveYieldPerCycle() const
{
	if (!IsStructureAlive() || !IsStructureActive())
	{
		return 0;
	}

	const float ClampedMult = FMath::Max(1.f, BonusZoneMultiplier);
	return FMath::Max(0, FMath::RoundToInt(static_cast<float>(GetBaseYieldPerCycle()) * ClampedMult));
}

void AIFEconomyStructure::RefreshBonusZoneMultiplier()
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const FVector StructureLocation = GetActorLocation();
	float BestMultiplier = 1.f;

	TArray<AIFEconomyBonusZone*> BonusZones;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		Registry->GetBonusZones(BonusZones);
	}

	for (const AIFEconomyBonusZone* const Zone : BonusZones)
	{
		if (!IsValid(Zone) || Zone->GetResourceType() != GeneratedResource)
		{
			continue;
		}
		if (Zone->ContainsPoint2D(StructureLocation))
		{
			BestMultiplier = FMath::Max(BestMultiplier, Zone->GetBonusMultiplier());
		}
	}

	BonusZoneMultiplier = BestMultiplier;
}

void AIFEconomyStructure::NotifyEconomyNetRatesChanged() const
{
	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->RefreshAllTeamNetRates();
		}
	}
}
