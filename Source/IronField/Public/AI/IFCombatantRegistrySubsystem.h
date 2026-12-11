#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFCombatantRegistrySubsystem.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFStructure;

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

	void RegisterStructure(AIFStructure* Structure);
	void UnregisterStructure(AIFStructure* Structure);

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
	TMap<uint8, TArray<TWeakObjectPtr<AIFStructure>>> StructuresByTeam;
};
