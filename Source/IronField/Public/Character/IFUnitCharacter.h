#pragma once

#include "CoreMinimal.h"
#include "Character/IFBaseCharacter.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFUnitCharacter.generated.h"

class AActor;
class AIFProjectile;
class AIFSiegeEngineAIController;
class AIFUnitAIController;
class AIFWorkerAIController;
class UIFSiegeCrewComponent;
class UAnimMontage;
class UDecalComponent;
class UMaterialInterface;
class UParticleSystem;
class UStaticMesh;
class UStaticMeshComponent;
class UWidgetComponent;
struct FStreamableHandle;

UENUM(BlueprintType)
enum class EIFUnitRole : uint8
{
	Melee      UMETA(DisplayName = "Melee (Soldier)"),
	HeavyMelee UMETA(DisplayName = "Heavy Melee (Brute)"),
	Ranged     UMETA(DisplayName = "Ranged (Marksman)"),
	Siege        UMETA(DisplayName = "Siege (Artillery)"),
	Worker       UMETA(DisplayName = "Worker"),
	BatteringRam UMETA(DisplayName = "Battering Ram"),
	SiegeTower   UMETA(DisplayName = "Siege Tower")
};

/**
 * Per-unit-type AI tuning previously hardcoded in IFUnitAIController.cpp.
 * Header defaults preserve the baseline values; Blueprint bases may override per role.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFUnitAITuningConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Self Defense Radius (cm)"))
	float SelfDefenseRadius = 600.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Local Reacquire Radius (cm)"))
	float LocalReacquireRadius = 650.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Explicit Attack Leash (cm)"))
	float ExplicitAttackLeash = 1300.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Follow Defend Radius (cm)"))
	float FollowDefendRadius = 600.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Follow Leash Radius (cm)"))
	float FollowLeashRadius = 850.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Gate Approach Distance (cm)"))
	float GateApproachDistance = 305.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Follow Repath Distance (cm)"))
	float FollowRepathDistance = 70.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Approach Repath Distance (cm)"))
	float ApproachRepathDistance = 70.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Slot Acceptance (cm)"))
	float SlotAcceptance = 12.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.0", DisplayName = "Travel Acceptance (cm)"))
	float TravelAcceptance = 22.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.01", DisplayName = "Scan Interval (s)"))
	float ScanInterval = 0.25f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.01", DisplayName = "Follow Interval (s)"))
	float FollowInterval = 0.20f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.01", DisplayName = "Combat Interval (s)"))
	float CombatInterval = 0.10f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI", meta = (ClampMin = "0.01", DisplayName = "Travel Interval (s)"))
	float TravelInterval = 0.15f;
};

/**
 * Data-driven ranged/artillery firing parameters for Marksman and Siege units.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFRangedAttackConfig
{
	GENERATED_BODY()

	/** Pooled projectile class launched by this unit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged")
	TSubclassOf<AIFProjectile> ProjectileClass;

	/** Skeletal socket on the character mesh used as the projectile launch origin (falls back to MuzzleFallbackOffset). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged")
	FName MuzzleSocketName = NAME_None;

	/** Actor-local fallback launch offset when MuzzleSocketName is unset or missing (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (DisplayName = "Muzzle Fallback Offset (cm)"))
	FVector MuzzleFallbackOffset = FVector(45.f, 0.f, 95.f);

	/** Minimum firing distance (cm). Zero uses the role default: 375 for Siege and no minimum for Marksman. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.0", DisplayName = "Min Range (cm)"))
	float MinRange = 0.f;

	/** Half-angle of the unit's forward firing cone (degrees; 55 = 110 deg total arc). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "5.0", ClampMax = "180.0", DisplayName = "Fire Arc Half-Angle (deg)"))
	float FireArcHalfAngleDeg = 55.f;

	/** Delay between successive ranged shots (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.2", DisplayName = "Fire Interval (s)"))
	float FireIntervalSeconds = 1.35f;

	/** Delay from firing montage start to projectile release (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.0", ClampMax = "2.0", DisplayName = "Fire Release Delay (s)"))
	float FireReleaseDelaySeconds = 0.25f;

	/** Base damage inflicted per projectile hit (HP). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "1.0", DisplayName = "Projectile Damage (HP)"))
	float ProjectileDamage = 14.f;

	/** Damage multiplier applied against hostile structures (0.65 for Marksman, 2.5 for Siege). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float StructureDamageMultiplier = 0.65f;

	/** Friendly-fire-safe radial splash radius on impact (cm; 0 disables splash). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.0", DisplayName = "Impact Splash Radius (cm)"))
	float ImpactSplashRadiusCm = 0.f;

	/** Launch speed for straight or analytic arced projectiles (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "300.0", DisplayName = "Projectile Speed (cm/s)"))
	float ProjectileSpeed = 1900.f;

	/** Gravity scale applied to projectiles (0 = straight bolt, >0 = analytic ballistic arc). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float ProjectileGravityScale = 0.f;

	/** When true, fires on a high mortar arc that lobs over walls and ignores horizontal LOS obstruction. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged")
	bool bUseHighArcTrajectory = false;

	/** Random horizontal inaccuracy radius around the target aim point (cm; 0 = pinpoint, >0 = mortar scatter). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.0", DisplayName = "Scatter Radius (cm)"))
	float ProjectileScatterRadiusCm = 0.f;

	/** Optional visual scale override for the pooled projectile mesh (zero uses projectile default). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Unit|Ranged")
	FVector ProjectileVisualScale = FVector::ZeroVector;

	/** Optional pooled Cascade muzzle flash spawned when firing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged")
	TSoftObjectPtr<UParticleSystem> MuzzleFlashVFX;

	/** Uniform scale applied to MuzzleFlashVFX. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged", meta = (ClampMin = "0.1"))
	float MuzzleFlashScale = 1.0f;

	/** Attack montages cycled naturally when firing (e.g., Fire_A / Fire_B or Fire_Planted). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged")
	TArray<TSoftObjectPtr<UAnimMontage>> FireMontages;
};

/**
 * Data-driven building/repair animation and tool configuration for Worker units.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFWorkerConfig
{
	GENERATED_BODY()

	/** Looping montage played while actively constructing or repairing a structure. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Worker")
	TSoftObjectPtr<UAnimMontage> WorkBuildMontage;

	/** Playback rate applied to WorkBuildMontage. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Worker", meta = (ClampMin = "0.1"))
	float WorkBuildPlayRate = 1.0f;

	/** Blend-out time used when stopping WorkBuildMontage (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Worker", meta = (ClampMin = "0.0", DisplayName = "Work Montage Blend Out (s)"))
	float WorkMontageBlendOutSeconds = 0.15f;

	/** Optional tool mesh attached to WorkToolSocketName at BeginPlay (e.g., carpenter hammer). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Worker")
	TSoftObjectPtr<UStaticMesh> WorkToolMesh;

	/** Skeletal socket on the character mesh used to attach WorkToolMesh. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Worker")
	FName WorkToolSocketName = TEXT("WeaponSocket_R");
};

UCLASS()
class IRONFIELD_API AIFUnitCharacter : public AIFBaseCharacter
{
	GENERATED_BODY()

public:
	AIFUnitCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	AIFUnitAIController* GetUnitController() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	AIFWorkerAIController* GetWorkerController() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	AIFSiegeEngineAIController* GetSiegeEngineController() const;

	UIFSiegeCrewComponent* GetAssignedSiegeCrew() const { return AssignedSiegeCrew.Get(); }
	void SetAssignedSiegeCrew(UIFSiegeCrewComponent* CrewComp);
	void DetachFromSiegeCrew();

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Role")
	bool IsWorkerUnit() const { return UnitRole == EIFUnitRole::Worker; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Worker")
	bool IsWorkingStructure() const { return bIsWorkingStructure; }

	void SetWorkingStructure(bool bWorking);
	void EnsureWorkBuildMontagePlaying();

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Role")
	EIFUnitRole GetUnitRole() const { return UnitRole; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Role")
	bool IsRangedUnit() const { return UnitRole == EIFUnitRole::Ranged || UnitRole == EIFUnitRole::Siege; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Role")
	bool IsSiegeUnit() const { return UnitRole == EIFUnitRole::Siege; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Role")
	bool IsPlanted() const { return bIsPlanted; }

	void SetPlantedState(bool bPlanted) { bIsPlanted = bPlanted; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Economy")
	int32 GetSuppliesUpkeepPerCycle() const { return SuppliesUpkeepPerCycle; }

	void SetSuppliesUpkeepPerCycle(int32 InUpkeep) { SuppliesUpkeepPerCycle = FMath::Max(0, InUpkeep); }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Combat")
	float GetBaseAttackRange() const { return AttackRange; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Combat")
	float GetMinAttackRange() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Combat")
	float GetFireArcHalfAngleDeg() const { return IsRangedUnit() ? RangedAttackConfig.FireArcHalfAngleDeg : 45.f; }

	const FIFRangedAttackConfig& GetRangedAttackConfig() const { return RangedAttackConfig; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	const FIFUnitAITuningConfig& GetAITuningConfig() const { return AITuningConfig; }

	void SetDesiredMoveSpeed(float SpeedCmPerSec);
	void SetCohesiveMarchSpeedOverride(float SpeedCmPerSec);
	void ClearCohesiveMarchSpeedOverride();
	virtual void HandleTeamStarvationStateChanged(bool bIsStarving) override;
	virtual void HandleSlowTerrainMultiplierChanged() override { SetDesiredMoveSpeed(UnscaledDesiredMoveSpeed); }

	UFUNCTION(BlueprintCallable, Category = "IronField|Unit|Formation")
	void SetActiveFormation(EIFTacticalFormationType NewFormation);

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Formation")
	EIFTacticalFormationType GetActiveFormation() const { return ActiveFormationType; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Formation")
	virtual float GetFormationDamageDealtMultiplier() const override;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Formation")
	virtual float GetFormationDamageTakenMultiplier() const override;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Formation")
	virtual float GetFormationMoveSpeedMultiplier() const override;
	float GetDefaultMoveSpeed() const { return DefaultMoveSpeed; }
	float GetFollowCatchupMaxSpeed() const { return FollowCatchupMaxSpeed; }

	float GetEffectiveAttackRange(const AActor* Target) const;
	float GetMaxMeleeEngagementRange(const AActor* Target) const;
	float GetHorizontalDistanceToTarget(const AActor* Target) const;
	bool IsTargetWithinAttackRange(const AActor* Target, bool bAllowMeleeHoldBuffer = false) const;
	bool IsTargetTooCloseForAttack(const AActor* Target) const;
	bool HasLineOfSightToTarget(const AActor* Target) const;
	bool CanStartRangedAttack() const;
	bool TryStartRangedAttack(AActor* Target);
	void CancelPendingRangedAttack();
	bool IsFiringRangedAttack() const { return bIsRangedAttackPending; }

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Combat")
	FVector GetRangedMuzzleLocation() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|Combat")
	float GetMaxMeleeVerticalDistance() const { return MaxMeleeVerticalDistance; }

	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Unit|Tactical")
	void SetTacticalSelected(bool bSelected, bool bShowRingNow = true);

	UFUNCTION(BlueprintCallable, Category = "IronField|Unit|Tactical")
	void SetSelectionRingDisplayVisible(bool bVisible);

	UFUNCTION(BlueprintCallable, Category = "IronField|Unit|Tactical")
	void SetHostileTargetHighlighted(bool bHighlighted);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnDeathStarted() override;
	virtual void OnDamagedByActor(AActor* InstigatorActor) override;
	virtual void NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp,
		bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit) override;

	/** Tactical combat role driving AI standoff behavior, firing arc indicator, and Commander composition. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Role")
	EIFUnitRole UnitRole = EIFUnitRole::Melee;

	/** Ranged and artillery firing parameters (used when UnitRole is Ranged or Siege). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Ranged")
	FIFRangedAttackConfig RangedAttackConfig;

	/** Builder animation and tool attachment parameters (used when UnitRole is Worker). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Worker")
	FIFWorkerConfig WorkerConfig;

	/** Per-unit AI radii, leashes, acceptances, and scan/combat timer intervals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|AI")
	FIFUnitAITuningConfig AITuningConfig;

	/** Supplies consumed per economy cycle by this unit (stamped from DA_EconomyConfig on spawn). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|Economy", meta = (ClampMin = "0"))
	int32 SuppliesUpkeepPerCycle = 3;

	/** Base attack reach for melee swings or maximum firing range for ranged/siege units (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Combat", meta = (ClampMin = "0.0", DisplayName = "Attack Range (cm)"))
	float AttackRange = 65.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Combat", meta = (ClampMin = "0.0"))
	float AttackRangeBuffer = 15.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Combat", meta = (ClampMin = "20.0"))
	float MaxMeleeVerticalDistance = 120.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Movement", meta = (ClampMin = "50.0"))
	float DefaultMoveSpeed = 385.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Movement", meta = (ClampMin = "100.0"))
	float FollowCatchupMaxSpeed = 560.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Death", meta = (ClampMin = "0.0"))
	float CorpseLifeSpan = 12.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Death")
	bool bEnableRagdollDeath = true;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Death", meta = (ClampMin = "0.0"))
	float RagdollTransitionDelaySeconds = 0.28f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Death", meta = (ClampMin = "0.0"))
	float RagdollFreezeDelaySeconds = 2.2f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Death", meta = (ClampMin = "0.0"))
	float RagdollDeathImpulse = 220.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|UI")
	FLinearColor AllyHealthBarColor = FLinearColor(0.08f, 0.26f, 0.62f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Unit|UI")
	FLinearColor EnemyHealthBarColor = FLinearColor(0.48f, 0.04f, 0.045f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|UI", meta = (ClampMin = "200.0"))
	float OverheadWidgetMaxDrawDistance = 3500.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|UI", meta = (ClampMin = "0.05"))
	float OverheadWidgetCullIntervalSeconds = 0.20f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Tactical")
	TObjectPtr<UMaterialInterface> SelectionRingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Tactical")
	TObjectPtr<UMaterialInterface> HostileTargetRingMaterial;

	/** Half-extent (cm) of the ground-projected selection ring decal; matched to capsule scale in Blueprints. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Unit|Tactical", meta = (ClampMin = "10.0"))
	float SelectionRingRadiusCm = 65.f;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Unit|UI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Unit|Tactical", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDecalComponent> SelectionRingComponent;

	void RefreshTacticalRingVisual();
	void UpdateOverheadWidgetVisibility();
	void RefreshOverheadWidgetCullState();
	void ApplyOverheadWidgetRenderState(bool bShowNow);

	UFUNCTION()
	void HandleHealthChanged(float HealthPercent);

	EIFTacticalRingMode TacticalRingMode = EIFTacticalRingMode::None;
	EIFTacticalFormationType ActiveFormationType = EIFTacticalFormationType::Line;
	bool bIsTacticalSelected = false;
	bool bSelectionRingDisplayEnabled = false;
	bool bOverheadWidgetLogicallyVisible = false;
	bool bOverheadWidgetCurrentlyShown = false;
	float UnscaledDesiredMoveSpeed = 350.f;

	void ActivateRagdollDeath();
	void FreezeSettledRagdoll();
	void ExecutePendingRangedRelease();
	void AttachWorkToolMesh(UStaticMesh* ToolMesh);
	void StopWorkBuildMontage();
	TSharedPtr<FStreamableHandle> RangedPresentationLoadHandle;
	TSharedPtr<FStreamableHandle> WorkerPresentationLoadHandle;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WorkToolComponent;
	FTimerHandle OverheadCullTimerHandle;
	FTimerHandle RagdollTransitionTimerHandle;
	FTimerHandle RagdollFreezeTimerHandle;
	FTimerHandle RangedReleaseTimerHandle;

	TWeakObjectPtr<AActor> PendingRangedTarget;
	TWeakObjectPtr<UIFSiegeCrewComponent> AssignedSiegeCrew;
	double NextRangedFireAllowedTime = 0.0;
	int32 NextFireMontageIndex = 0;
	float CohesiveMarchSpeedOverride = 0.f;
	bool bIsRangedAttackPending = false;
	bool bIsPlanted = false;
	bool bIsWorkingStructure = false;
};
