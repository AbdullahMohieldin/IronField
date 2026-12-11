#pragma once

#include "CoreMinimal.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFUnitCrowdSubsystem.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFGateDoor;
class AIFUnitAIController;
class AIFUnitCharacter;
class ANavigationData;
struct FNavigationPath;

struct FIFGateCrossing
{
	TWeakObjectPtr<AIFGateDoor> Gate;
	int32 Direction = 0;
};

/** Shared traffic and melee-position reservations. Character Movement owns all capsule movement. */
UCLASS()
class IRONFIELD_API UIFUnitCrowdSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return !CorpseExpiryTimes.IsEmpty() || !PathResults.IsEmpty(); }
	virtual TStatId GetStatId() const override;
	virtual void Tick(float DeltaTime) override;

	void RegisterCharacter(AIFBaseCharacter* Character);
	void UnregisterCharacter(AIFBaseCharacter* Character);
	void QueueCorpseCleanup(AIFUnitCharacter* Unit, float LifetimeSeconds);
	void QueuePathResult(AIFUnitAIController* Controller, uint32 QueryId, ENavigationQueryResult::Type Result, FNavPathSharedPtr Path);

	void RegisterGate(AIFGateDoor* Gate);
	void UnregisterGate(AIFGateDoor* Gate);
	uint32 GetNavigationRevision() const { return NavigationRevision; }
	void FindGateCrossings(const FNavigationPath& Path, TArray<FIFGateCrossing>& OutCrossings) const;
	bool RequestGatePassage(AIFGateDoor* Gate, AIFUnitCharacter* Unit, int32 Direction);
	void ReleaseGatePassage(AIFGateDoor* Gate, const AIFUnitCharacter* Unit);
	bool IsWaitingNearClosedGate(const FVector& Feet, const FVector& Destination) const;
	bool FindYieldPosition(const AIFUnitCharacter& Unit, const FVector& TravelDirection, float Clearance, FVector& OutPosition) const;
	bool FindGateWaitingPosition(const AIFUnitCharacter& Unit, const FIFGateCrossing& Crossing, FVector& OutPosition) const;

	FVector ReserveMeleeApproach(AIFUnitCharacter& Unit, AActor& Target);
	void ReleaseMeleeApproach(const AIFUnitCharacter* Unit, const TWeakObjectPtr<AActor>& Target);

private:
	UFUNCTION()
	void OnNavigationGenerated(ANavigationData* NavData);

	struct FGateRequest
	{
		TWeakObjectPtr<AIFUnitCharacter> Unit;
		int32 Direction = 0;
		bool bAdmitted = false;
	};

	struct FGateTraffic
	{
		TArray<FGateRequest, TInlineAllocator<8>> Requests;
	};

	struct FMeleePosition
	{
		TWeakObjectPtr<AIFUnitCharacter> Unit;
		FVector TargetOffset = FVector::ZeroVector;
		float Radius = 0.f;
	};

	struct FPathResult
	{
		TWeakObjectPtr<AIFUnitAIController> Controller;
		uint32 QueryId;
		ENavigationQueryResult::Type Result;
		FNavPathSharedPtr Path;
	};

	TArray<FPathResult> PathResults;
	TSet<TWeakObjectPtr<AIFBaseCharacter>> RegisteredHeroes;
	TMap<TWeakObjectPtr<AIFGateDoor>, FGateTraffic> Gates;
	TMap<TWeakObjectPtr<AActor>, TArray<FMeleePosition, TInlineAllocator<8>>> MeleePositions;
	TMap<TWeakObjectPtr<AIFUnitCharacter>, double> CorpseExpiryTimes;
	uint32 NavigationRevision = 0;
};
