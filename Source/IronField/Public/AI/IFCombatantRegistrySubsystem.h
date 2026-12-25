#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFCombatantRegistrySubsystem.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFCommanderAIController;
class AIFEconomyBonusZone;
class AIFSiegeEngine;
class AIFStructure;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnAnyStructureDamaged, AIFStructure* /*Structure*/, AActor* /*InstigatorActor*/, float /*DamageAmount*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnAnyCharacterDamaged, AIFBaseCharacter* /*Character*/, AActor* /*InstigatorActor*/, float /*DamageAmount*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnAnySiegeDamaged, AIFSiegeEngine* /*SiegeEngine*/, AActor* /*InstigatorActor*/, float /*DamageAmount*/);

/**
 * Zero-tick world registry of alive combatants (characters + destructible structures) indexed by team.
 * Enforces explicit finite-radius queries with visibility/NavMesh reachability filtering.
 */
UCLASS()
class IRONFIELD_API UIFCombatantRegistrySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	void RegisterCharacter(AIFBaseCharacter* Character);
	void UnregisterCharacter(AIFBaseCharacter* Character);

	void RegisterSiegeEngine(AIFSiegeEngine* SiegeEngine);
	void UnregisterSiegeEngine(AIFSiegeEngine* SiegeEngine);

	void RegisterStructure(AIFStructure* Structure);
	void UnregisterStructure(AIFStructure* Structure);

	void RegisterBreachedStructure(AIFStructure* Structure);
	void UnregisterBreachedStructure(AIFStructure* Structure);

	void RegisterBonusZone(AIFEconomyBonusZone* BonusZone);
	void UnregisterBonusZone(AIFEconomyBonusZone* BonusZone);

	void RegisterCommanderController(AIFCommanderAIController* Controller, FGenericTeamId TeamId);
	void UnregisterCommanderController(AIFCommanderAIController* Controller);
	AIFCommanderAIController* FindCommanderControllerForTeam(FGenericTeamId TeamId) const;

	/** World-scoped damage broadcasts for AI interrupts and HUD attack alerts. */
	FOnAnyStructureDamaged OnAnyStructureDamaged;
	FOnAnyCharacterDamaged OnAnyCharacterDamaged;
	FOnAnySiegeDamaged OnAnySiegeDamaged;

	static bool IsValidHostileTarget(FGenericTeamId SourceTeamId, const AActor* Candidate);

	bool FindNearestHostile(
		const FVector& Origin,
		float MaxRadius,
		FGenericTeamId SourceTeamId,
		AActor*& OutTarget,
		bool bRequireVisibilityOrReachable = true,
		const AActor* IgnoreActor = nullptr) const;

	bool FindNearestHostileBounded(
		const FVector& Origin,
		float MaxRadius,
		FGenericTeamId SourceTeamId,
		AActor*& OutTarget,
		const FVector& AnchorLocation,
		float MaxDistFromAnchor,
		bool bRequireVisibilityOrReachable = true,
		const AActor* IgnoreActor = nullptr) const;

	void FindHostileCharactersInRadius(
		const FVector& Origin,
		float MaxRadius,
		FGenericTeamId SourceTeamId,
		TArray<AIFBaseCharacter*>& OutHostiles,
		const AActor* IgnoreActor = nullptr) const;

	void GetStructuresForTeam(FGenericTeamId TeamId, TArray<AIFStructure*>& OutStructures) const;
	void GetBreachedStructuresForTeam(FGenericTeamId TeamId, TArray<AIFStructure*>& OutStructures) const;
	void GetAllStructures(TArray<AIFStructure*>& OutStructures) const;
	void GetCharactersForTeam(FGenericTeamId TeamId, TArray<AIFBaseCharacter*>& OutCharacters) const;
	void GetAllCharacters(TArray<AIFBaseCharacter*>& OutCharacters) const;
	void GetSiegeEnginesForTeam(FGenericTeamId TeamId, TArray<AIFSiegeEngine*>& OutSiegeEngines) const;
	void GetAllSiegeEngines(TArray<AIFSiegeEngine*>& OutSiegeEngines) const;
	void GetBonusZones(TArray<AIFEconomyBonusZone*>& OutBonusZones) const;

	bool FindNearestHostileForRole(
		const FVector& Origin,
		float MaxRadius,
		float MinRadius,
		FGenericTeamId SourceTeamId,
		AActor*& OutTarget,
		const FVector& AnchorLocation,
		float MaxDistFromAnchor,
		bool bPreferStructures = false,
		bool bRequireVisibilityOrReachable = true,
		const AActor* IgnoreActor = nullptr,
		bool bFromFiringPosition = false) const;

private:
	bool HasVisibilityOrNavReach(const FVector& Origin, const AActor* Candidate, const AActor* IgnoreActor) const;

	TMap<uint8, TArray<TWeakObjectPtr<AIFBaseCharacter>>> CharactersByTeam;
	TMap<uint8, TArray<TWeakObjectPtr<AIFSiegeEngine>>> SiegeEnginesByTeam;
	TMap<uint8, TArray<TWeakObjectPtr<AIFStructure>>> StructuresByTeam;
	TMap<uint8, TArray<TWeakObjectPtr<AIFStructure>>> BreachedStructuresByTeam;
	TArray<TWeakObjectPtr<AIFEconomyBonusZone>> BonusZones;
	TMap<uint8, TWeakObjectPtr<AIFCommanderAIController>> CommanderControllersByTeam;
};
