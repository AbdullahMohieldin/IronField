#pragma once

#include "CoreMinimal.h"
#include "Core/IFGameTypes.h"
#include "GameFramework/GameStateBase.h"
#include "GenericTeamAgentInterface.h"
#include "IFGameState.generated.h"

class AIFTerritory;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnTerritoryCountsChanged, int32, DawnCount, int32, NeutralCount, int32, DuskCount);

UCLASS()
class IRONFIELD_API AIFGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	EIFGameResult GetMatchResult() const { return MatchResult; }

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnGameResultChanged OnGameResultChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnTerritoryCountsChanged OnTerritoryCountsChanged;

	void ApplyMatchResult(EIFGameResult NewResult);

	void RegisterTerritory(AIFTerritory* Territory);
	void UnregisterTerritory(AIFTerritory* Territory);
	int32 CountTerritoriesOwnedByTeam(FGenericTeamId TeamID) const;
	void GetTerritoryCounts(int32& OutDawnCount, int32& OutNeutralCount, int32& OutDuskCount) const;
	const TArray<TWeakObjectPtr<AIFTerritory>>& GetRegisteredTerritories() const { return RegisteredTerritories; }
	AIFTerritory* FindTerritoryAtLocation(const FVector& WorldLocation) const;
	AIFTerritory* FindTerritoryContainingBox(const FVector& WorldCenter, const FVector2D& HalfExtents, float YawDegrees) const;
	AIFTerritory* FindNearestOwnedTerritoryWithKeep(FGenericTeamId TeamID, const FVector& ReferenceLocation) const;

private:
	UFUNCTION()
	void HandleTerritoryOwnershipChanged(AIFTerritory* Territory, uint8 PreviousTeamId, uint8 NewTeamId);
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Match", meta = (AllowPrivateAccess = "true"))
	EIFGameResult MatchResult = EIFGameResult::None;

	TArray<TWeakObjectPtr<AIFTerritory>> RegisteredTerritories;
};