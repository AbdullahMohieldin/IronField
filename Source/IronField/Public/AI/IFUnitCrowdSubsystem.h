#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFUnitCrowdSubsystem.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFUnitCharacter;

/**
 * Deterministic spatial-hashed crowd coordination subsystem:
 * - Fluid Bannerlord-style lateral parting around friendly Heroes.
 * - Soft separation between friendly units while marching/fighting, zero drift when settled.
 * - Distributed melee surround slots around characters and structures.
 */
UCLASS()
class IRONFIELD_API UIFUnitCrowdSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return !RegisteredUnits.IsEmpty(); }
	virtual TStatId GetStatId() const override;
	virtual void Tick(float DeltaTime) override;

	void RegisterCharacter(AIFBaseCharacter* Character);
	void UnregisterCharacter(AIFBaseCharacter* Character);

	bool IsNearFriendlyHero(const AIFUnitCharacter* Unit, float RadiusCm) const;
	FVector ComputeMeleeApproachPoint(const AIFUnitCharacter* Unit, const AActor* Target) const;

private:
	TArray<TWeakObjectPtr<AIFUnitCharacter>> RegisteredUnits;
	TArray<TWeakObjectPtr<AIFBaseCharacter>> RegisteredHeroes;
	TArray<FVector> FrameGateLocations;

	TMap<FIntPoint, TArray<int32>> SpatialGrid;
	TArray<TArray<int32>> BucketPool;
	int32 UsedBuckets = 0;

	struct FUnitSnapshot
	{
		AIFUnitCharacter* Unit = nullptr;
		FVector Location = FVector::ZeroVector;
		uint8 TeamId = 255;
		bool bSettled = false;
		bool bInMelee = false;
		bool bAttacking = false;
		float CapsuleRadius = 28.f;
		FVector2D TargetDir2D = FVector2D::ZeroVector;
	};

	TArray<FUnitSnapshot> FrameSnapshots;
};
