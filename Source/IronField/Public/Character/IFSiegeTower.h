#pragma once

#include "CoreMinimal.h"
#include "Siege/IFSiegeEngine.h"
#include "IFSiegeTower.generated.h"

class AIFStructure;
class UStaticMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSiegeRampNavReady, AIFSiegeTower*, SiegeTower);

/**
 * Field-built Armored Siege Tower / Assault Ramp.
 * Inherits lightweight AIFSiegeEngine APawn base; wheels sit strictly at Z = 0.
 * Docks flush against an intact enemy WallSegment at Z = 450 cm, lowers BridgeMesh,
 * enables WalkableRamp collision, and dirties local Dynamic Recast NavMesh.
 */
UCLASS()
class IRONFIELD_API AIFSiegeTower : public AIFSiegeEngine
{
	GENERATED_BODY()

public:
	AIFSiegeTower(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(BlueprintAssignable, Category = "IronField|Siege|Events")
	FOnSiegeRampNavReady OnSiegeRampNavReady;

	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	virtual bool CanBeBaseForCharacter(APawn* Pawn) const override { return true; }
	virtual void NotifyMovementActive() override;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	UStaticMeshComponent* GetBridgeMesh() const { return BridgeMesh; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	bool IsDocked() const { return bIsDocked; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	AIFStructure* GetDockedWall() const { return DockedWall.Get(); }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetDockStandoffDistanceCm() const { return DockStandoffDistanceCm; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetDockTriggerDistanceCm() const { return DockTriggerDistanceCm; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege")
	bool DockToWall(AIFStructure* TargetWall);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnEngineDestroyed() override;
	virtual bool WantsExtraTick() const override { return bBridgeLowering; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> BridgeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelFrontLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelFrontRight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelRearLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelRearRight;

	/** Horizontal standoff distance from outer wall face to tower actor center when docked (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Docking", meta = (ClampMin = "150.0"))
	float DockStandoffDistanceCm = 350.f;

	/** Maximum horizontal distance from outer wall face to trigger final wall docking (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Docking", meta = (ClampMin = "200.0"))
	float DockTriggerDistanceCm = 430.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "10.0"))
	float WheelRadiusCm = 55.f;

	/** Pitch angle of the drawbridge while stowed upright during travel (degrees). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "-90.0", ClampMax = "90.0", UIMin = "0.0", UIMax = "90.0"))
	float BridgeStowedPitchDeg = 72.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "0.1"))
	float BridgeLowerDurationSeconds = 0.75f;

private:
	void UpdateWheelRotation(float DeltaSeconds);
	void UpdateBridgeDeployment(float DeltaSeconds);
	void SetRampWalkableCollisionEnabled(bool bEnableWalkable);
	void RefreshLocalNavigation();
	void StartRampNavReadyPoll();
	void StopRampNavReadyPoll();
	void PollRampNavReady();
	void DisplaceInfantryOffTower();

	TWeakObjectPtr<AIFStructure> DockedWall;
	FTimerHandle RampNavReadyTimerHandle;
	uint32 RampNavBaselineRevision = 0;
	float WheelPitchDegrees = 0.f;
	float BridgeDeployElapsedSeconds = 0.f;
	bool bIsDocked = false;
	bool bBridgeLowering = false;
	bool bRampNavReadyBroadcast = false;
};
