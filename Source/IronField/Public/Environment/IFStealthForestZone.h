#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IFStealthForestZone.generated.h"

class AIFBaseCharacter;
class UBoxComponent;
class UPrimitiveComponent;

/**
 * Zero-Idle-Tick Total-War-style stealth forest zone.
 * Conceals living AIFBaseCharacter occupants from distant enemies until they attack/fire
 * or an enemy enters the same grove or closes within CloseRevealRadius.
 */
UCLASS()
class IRONFIELD_API AIFStealthForestZone : public AActor
{
	GENERATED_BODY()

public:
	AIFStealthForestZone();

	UFUNCTION(BlueprintPure, Category = "IronField|Terrain|Stealth")
	UBoxComponent* GetForestZoneBox() const { return ForestZoneBox; }

	UFUNCTION(BlueprintPure, Category = "IronField|Terrain|Stealth")
	float GetCloseRevealRadius() const { return CloseRevealRadius; }

	UFUNCTION(BlueprintPure, Category = "IronField|Terrain|Stealth")
	float GetAttackRevealDuration() const { return AttackRevealDuration; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Terrain|Stealth")
	TObjectPtr<UBoxComponent> ForestZoneBox;

	/** Enemy proximity distance (cm) that exposes hidden units inside this grove. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Terrain|Stealth", meta = (ClampMin = "100.0"))
	float CloseRevealRadius = 600.f;

	/** Duration (seconds) that attacking or firing exposes a stealthed unit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Terrain|Stealth", meta = (ClampMin = "0.5"))
	float AttackRevealDuration = 3.0f;

private:
	void ConfigureOverlapCollision();
	void StartEvalTimerIfNeeded();
	void StopEvalTimer();
	void EvaluateStealthState();

	UFUNCTION()
	void HandleZoneBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleZoneEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	TSet<TWeakObjectPtr<AIFBaseCharacter>> Occupants;
	FTimerHandle StealthEvalTimerHandle;
};
