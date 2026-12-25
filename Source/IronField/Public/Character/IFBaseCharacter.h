#pragma once

#include "CoreMinimal.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Character.h"
#include "Navigation/CrowdAgentInterface.h"
#include "IFBaseCharacter.generated.h"

class UAnimMontage;
class UIFCombatComponent;
class UIFHealthComponent;
class UIFStaminaComponent;
class UNiagaraSystem;
class UParticleSystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCharacterDied, AIFBaseCharacter*, Character);

UCLASS()
class IRONFIELD_API AIFBaseCharacter : public ACharacter, public IGenericTeamAgentInterface, public ICrowdAgentInterface
{
	GENERATED_BODY()

public:
	AIFBaseCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	static const FName CombatComponentName;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Character|Events")
	FOnCharacterDied OnCharacterDied;

	UFUNCTION(BlueprintPure, Category = "IronField|Character|Components")
	UIFHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Character|Components")
	UIFStaminaComponent* GetStaminaComponent() const { return StaminaComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Character|Components")
	UIFCombatComponent* GetCombatComponent() const { return CombatComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Character|State")
	bool IsDead() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Character|State")
	bool IsAlive() const { return !IsDead(); }

	virtual bool IsCommanderHero() const { return false; }
	virtual bool IsSiegeRam() const { return false; }
	virtual bool IsSiegeEngine() const { return IsSiegeRam(); }
	virtual void RespawnAtCastle(const FVector& SpawnLocation, const FRotator& SpawnRotation) {}

	UFUNCTION(BlueprintPure, Category = "IronField|Character|Combat")
	FVector GetLastDamageDirection() const { return LastDamageDirection; }

	void ApplyLocalHitstop(float DurationSeconds, float TimeDilation = 0.05f);
	void ClearLocalHitstop();

	float GetTeamMoveSpeedMultiplier() const;
	virtual void HandleTeamStarvationStateChanged(bool bIsStarving) {}

	virtual float GetFormationDamageDealtMultiplier() const { return 1.f; }
	virtual float GetFormationDamageTakenMultiplier() const { return 1.f; }
	virtual float GetFormationMoveSpeedMultiplier() const { return 1.f; }

	void EnterSlowTerrainVolume(const AActor* VolumeActor, float SpeedMultiplier);
	void LeaveSlowTerrainVolume(const AActor* VolumeActor);
	void ClearSlowTerrainVolumes();
	float GetSlowTerrainSpeedMultiplier() const;
	virtual void HandleSlowTerrainMultiplierChanged() {}

	void EnterStealthForestZone(const AActor* ZoneActor);
	void LeaveStealthForestZone(const AActor* ZoneActor);
	void ClearStealthForestZones();
	void SetStealthZoneProximityRevealMask(const AActor* ZoneActor, uint32 EnemyTeamMask);
	void NotifyCombatReveal(float DurationSeconds = 3.5f);
	bool IsInStealthForest() const { return !ActiveStealthForestZones.IsEmpty(); }
	bool IsHiddenFromTeam(FGenericTeamId ObservingTeam) const;
	void RefreshStealthVisuals();

	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override;
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamID; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;
	virtual FVector GetCrowdAgentLocation() const override;
	virtual FVector GetCrowdAgentVelocity() const override;
	virtual void GetCrowdAgentCollisions(float& CylinderRadius, float& CylinderHalfHeight) const override;
	virtual float GetCrowdAgentMaxSpeed() const override;

	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void ApplyTeamCollisionResponses();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Team")
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::Neutral);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Character|Animation", meta = (ClampMin = "0.0"))
	float DeathMontageBlendOutTime = 0.15f;

	/** Full-body rise/materialize montage played after RespawnAtCastle restores the hero. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Respawn")
	TObjectPtr<UAnimMontage> RespawnMontage;

	/** Revive burst spawned at the hero's feet; its TeamColor user parameter receives the faction energy accent. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Respawn")
	TObjectPtr<UNiagaraSystem> RespawnNiagaraVFX;

	/** Cascade fallback used only when RespawnNiagaraVFX is unset. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Respawn")
	TObjectPtr<UParticleSystem> RespawnCascadeVFX;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Respawn")
	FName RespawnVFXColorParameter = TEXT("TeamColor");

	/** Holds movement until RespawnMontage starts blending out so the hero visibly rises before moving. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Respawn")
	bool bLockMovementDuringRespawnMontage = true;

	/** Brief delay before triggering respawn VFX/montage so camera cut settles and the player sees the full animation. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Respawn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RespawnPresentationDelaySeconds = 0.15f;

	/** Spawns the revive VFX and plays RespawnMontage; call at the end of RespawnAtCastle overrides. */
	void PlayRespawnPresentation();

	virtual void OnDeathStarted() {}
	virtual void OnDamagedByActor(AActor* InstigatorActor) {}

	UFUNCTION()
	void HandleDeath(AActor* DeadActor);

	void RestoreAliveState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Components")
	TObjectPtr<UIFStaminaComponent> StaminaComponent;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Character|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UIFHealthComponent> HealthComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Character|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UIFCombatComponent> CombatComponent;

	void StopMovementForDeath();
	void DisableCollisionForDeath();
	void ExecuteRespawnPresentation();
	void HandleRespawnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted);

	bool bHasDied = false;
	bool bRespawnMovementLocked = false;
	bool bTrackingFallStartZ = false;
	float FallStartZ = 0.f;
	FTimerHandle RespawnPresentationTimerHandle;

	FVector LastDamageDirection = FVector::ZeroVector;
	FTimerHandle HitstopTimerHandle;
	bool bInLocalHitstop = false;

	mutable TMap<TWeakObjectPtr<const AActor>, float> ActiveSlowTerrainVolumes;
	mutable TMap<TWeakObjectPtr<const AActor>, uint32> ActiveStealthForestZones;
	double CombatRevealEndTimeSeconds = -1.0;
	bool bIsVisuallyHiddenFromLocalPlayer = false;
};
