#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "Economy/IFEconomyTypes.h"
#include "IFEconomyStructure.generated.h"

/**
 * Base class for passive economy structures (Supply Bay / Power Extractor) with data-driven mesh + TeamGlow
 * and AIFEconomyBonusZone multiplier detection on BeginPlay and relocation.
 */
UCLASS()
class IRONFIELD_API AIFEconomyStructure : public AIFStructure
{
	GENERATED_BODY()

public:
	AIFEconomyStructure();

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Structure")
	EIFResourceType GetGeneratedResource() const { return GeneratedResource; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Structure")
	int32 GetBaseYieldPerCycle() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Structure")
	float GetBonusZoneMultiplier() const { return BonusZoneMultiplier; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Structure")
	int32 GetEffectiveYieldPerCycle() const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Structure")
	void RefreshBonusZoneMultiplier();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnTeamChanged(FGenericTeamId PreviousTeam, FGenericTeamId NewTeam) override;
	virtual void OnStructureActivated() override;
	virtual void OnStructureDeactivated() override;
	virtual void OnStructureRelocated() override;
	virtual void OnStructureDestroyedFeedback() override;

	/** Resource type generated each economy cycle by this structure (base yield is configured in DA_EconomyConfig). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Structure")
	EIFResourceType GeneratedResource = EIFResourceType::Supplies;

	/** Active yield multiplier from an overlapping matching Bonus Pad (1.0 = no bonus pad). */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Economy|Structure")
	float BonusZoneMultiplier = 1.f;

private:
	void NotifyEconomyNetRatesChanged() const;
};

UCLASS()
class IRONFIELD_API AIFFarmStructure : public AIFEconomyStructure
{
	GENERATED_BODY()

public:
	AIFFarmStructure();

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::GoldMine; }
};

UCLASS()
class IRONFIELD_API AIFGoldMineStructure : public AIFEconomyStructure
{
	GENERATED_BODY()

public:
	AIFGoldMineStructure();

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::PowerExtractor; }
};
