#pragma once

#include "CoreMinimal.h"
#include "Siege/IFSiegeEngine.h"
#include "IFBatteringRam.generated.h"

class AIFStructure;
class UStaticMeshComponent;

/**
 * Field-built Armored Battering Ram siege shed.
 * Inherits lightweight AIFSiegeEngine APawn base; wheels sit strictly at Z = 0.
 * Requires Melee crew pushing via UIFSiegeCrewComponent; tick stays disabled while idle and not striking.
 */
UCLASS()
class IRONFIELD_API AIFBatteringRam : public AIFSiegeEngine
{
	GENERATED_BODY()

public:
	AIFBatteringRam(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege")
	bool StartRamStrike(AIFStructure* TargetStructure);

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	bool IsStrikeInProgress() const { return bStrikeActive; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetStrikeIntervalSeconds() const { return RamStrikeIntervalSeconds; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetRamAttackReachCm() const { return RamAttackReachCm; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetRamStandoffOffsetCm() const { return RamStandoffOffsetCm; }

protected:
	virtual void BeginPlay() override;
	virtual void OnEngineDestroyed() override;
	virtual bool WantsExtraTick() const override { return bStrikeActive; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> RamBeamMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelFrontLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelFrontRight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelRearLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> WheelRearRight;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "1.0"))
	float BaseRamDamage = 100.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "0.5"))
	float RamStrikeIntervalSeconds = 2.1f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "0.1"))
	float GateDamageMultiplier = 2.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "0.1"))
	float StructureDamageMultiplier = 0.9f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "50.0"))
	float RamAttackReachCm = 360.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "80.0"))
	float RamStandoffOffsetCm = 150.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "10.0"))
	float WheelRadiusCm = 55.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "0.2"))
	float StrikeDurationSeconds = 0.6f;

	/** Backward retraction distance of the ram beam during strike wind-up (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "150.0"))
	float BeamPullbackDistanceCm = 42.f;

	/** Forward travel distance of the ram beam at impact (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Animation", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "200.0"))
	float BeamThrustDistanceCm = 68.f;

private:
	void UpdateWheelRotation(float DeltaSeconds);
	void UpdateStrikeAnimation(float DeltaSeconds);
	void ApplyStrikeDamage();

	TWeakObjectPtr<AIFStructure> PendingStrikeTarget;
	FVector BeamRestRelativeLocation = FVector(142.f, 0.f, 128.f);
	float WheelPitchDegrees = 0.f;
	float StrikeElapsedSeconds = 0.f;
	bool bStrikeActive = false;
	bool bStrikeDamageApplied = false;
};
