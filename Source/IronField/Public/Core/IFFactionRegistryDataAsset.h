#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GenericTeamAgentInterface.h"
#include "IFFactionRegistryDataAsset.generated.h"

class AIFBaseCharacter;
class AIFSiegeEngine;
class UMaterialInterface;
class UNiagaraSystem;
class UParticleSystem;
class UTexture2D;

/**
 * Per-faction visual palette, material slot bindings, VFX, and unit/commander classes.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFactionConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity")
	FText FactionName;

	/** Faction's actual WarBanner emblem texture (UI-group copy preferred for crisp Slate tinting). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity")
	TObjectPtr<UTexture2D> FactionEmblem;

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

	/** Ribbon material override applied to melee weapon slash trails for this faction. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UMaterialInterface> MeleeTrailMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Roster")
	TMap<FName, TSubclassOf<AIFBaseCharacter>> UnitClasses;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Roster")
	TMap<FName, TSubclassOf<AIFSiegeEngine>> SiegeEngineClasses;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Roster")
	TSubclassOf<AIFBaseCharacter> CommanderClass;
};

/**
 * A Faction is a competing team (TeamId mapped to visuals and unit roster).
 * NeutralConfig is the non-competing default used for unowned map objects.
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

	/** Unit class for a team and UnitId; nullptr when unregistered. */
	UFUNCTION(BlueprintPure, Category = "IronField|Faction")
	TSubclassOf<AIFBaseCharacter> ResolveUnitClass(uint8 TeamId, FName UnitId) const;

	/** Siege engine class for a team and SiegeId; nullptr when unregistered. */
	UFUNCTION(BlueprintPure, Category = "IronField|Faction")
	TSubclassOf<AIFSiegeEngine> ResolveSiegeEngineClass(uint8 TeamId, FName SiegeId) const;
};
