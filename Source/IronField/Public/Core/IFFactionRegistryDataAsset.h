#pragma once

#include "CoreMinimal.h"
#include "Combat/IFTeamTypes.h"
#include "Economy/IFEconomyConfig.h"
#include "Engine/DataAsset.h"
#include "GenericTeamAgentInterface.h"
#include "IFFactionRegistryDataAsset.generated.h"

class AIFBaseCharacter;
class UMaterialInterface;
class UNiagaraSystem;
class UParticleSystem;

/**
 * Per-faction visual palette, material slot bindings, VFX, and unit/commander classes.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFactionConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity")
	FText FactionName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors")
	FLinearColor PrimaryColor = FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors")
	FLinearColor EnergyAccentColor = FLinearColor(0.75f, 0.78f, 0.82f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors")
	FLinearColor HealthBarColor = FLinearColor(0.254f, 0.235f, 0.198f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors")
	FLinearColor TerritoryRingColor = FLinearColor(0.75f, 0.78f, 0.82f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Structures")
	TMap<FName, TObjectPtr<UMaterialInterface>> StructureSlotMaterials;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Territories")
	TObjectPtr<UMaterialInterface> TerritoryBorderMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Territories")
	TObjectPtr<UMaterialInterface> TerritoryFlagMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectiles")
	TObjectPtr<UMaterialInterface> ProjectileBoltMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectiles")
	TObjectPtr<UNiagaraSystem> ProjectileTrailNiagara;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectiles")
	TObjectPtr<UNiagaraSystem> ProjectileImpactNiagara;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectiles")
	TObjectPtr<UParticleSystem> ProjectileTrailCascade;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectiles")
	TObjectPtr<UParticleSystem> ProjectileImpactCascade;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Roster")
	TMap<EIFRecruitUnitType, TSubclassOf<AIFBaseCharacter>> UnitClassesByRole;

	/** Per-unit-definition class overrides keyed by FIFUnitProductionDefinition.UnitId (checked before UnitClassesByRole). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Roster")
	TMap<FName, TSubclassOf<AIFBaseCharacter>> UnitClassesById;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Roster")
	TSubclassOf<AIFBaseCharacter> CommanderClass;
};

/**
 * Single DataAsset registry mapping TeamIds (Dawn, Dusk, Verdant) and Neutral to visuals and unit classes.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFFactionRegistryDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Factions")
	TMap<uint8, FIFFactionConfig> Factions;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Factions")
	FIFFactionConfig NeutralConfig;

	const FIFFactionConfig* FindFactionConfig(uint8 TeamId) const;
	const FIFFactionConfig& GetFactionConfig(uint8 TeamId) const;
	const FIFFactionConfig& GetFactionConfig(FGenericTeamId TeamId) const;

	/** Active (non-Neutral) team IDs registered in Factions, sorted ascending. */
	UFUNCTION(BlueprintPure, Category = "IronField|Faction")
	void GetActiveTeamIds(TArray<uint8>& OutTeamIds) const;

	/** Unit class for a team/role (ById override wins over ByRole); nullptr when unregistered. */
	UFUNCTION(BlueprintPure, Category = "IronField|Faction")
	UClass* ResolveUnitClass(uint8 TeamId, EIFRecruitUnitType UnitType, FName UnitId = NAME_None) const;
};
