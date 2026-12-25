#pragma once

#include "CoreMinimal.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Pawn.h"
#include "GenericTeamAgentInterface.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSiegeEngine.generated.h"

class AController;
class UDecalComponent;
class UFloatingPawnMovement;
class UIFHealthComponent;
class UIFSiegeCrewComponent;
class UMaterialInterface;
class USceneComponent;
class UStaticMeshComponent;
class UWidgetComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSiegeEngineDestroyed, AIFSiegeEngine*, DestroyedEngine);

/**
 * Lightweight APawn base class for mobile field-built siege engines (Battering Ram, Siege Tower).
 * Zero ACharacter / USkeletalMeshComponent / bipedal UCapsuleComponent / Stamina / Food upkeep baggage.
 * Wheels sit strictly at Z = 0 relative to SiegeRoot; actor tick stays disabled while idle.
 */
UCLASS(Abstract)
class IRONFIELD_API AIFSiegeEngine : public APawn, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AIFSiegeEngine(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(BlueprintAssignable, Category = "IronField|Siege|Events")
	FOnSiegeEngineDestroyed OnSiegeEngineDestroyed;

	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	virtual bool CanBeBaseForCharacter(APawn* Pawn) const override { return false; }

	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override;
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamID; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	UStaticMeshComponent* GetHullMesh() const { return HullMesh; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	UFloatingPawnMovement* GetSiegeMovementComponent() const { return MovementComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	UIFHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	UIFSiegeCrewComponent* GetSiegeCrewComponent() const { return CrewComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	UWidgetComponent* GetOverheadWidgetComponent() const { return OverheadWidgetComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	bool IsAlive() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	bool IsDead() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	EIFUnitRole GetSiegeRole() const { return SiegeRole; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetDefaultMoveSpeed() const { return DefaultMoveSpeed; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege")
	float GetCombatRadiusCm() const { return CombatRadiusCm; }

	/** Returns the closest point on the engine's horizontal combat footprint perimeter from FromLocation. */
	FVector GetClosestSurfacePoint2D(const FVector& FromLocation) const;

	/** Returns horizontal distance from FromLocation to the engine's combat footprint perimeter. */
	float GetHorizontalSurfaceDistance(const FVector& FromLocation) const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege")
	virtual void NotifyMovementActive();

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege")
	virtual void ApplyTeamMaterialPalette();

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|Tactical")
	void SetTacticalSelected(bool bSelected, bool bShowRingNow = true);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|Tactical")
	void SetSelectionRingDisplayVisible(bool bVisible);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|Tactical")
	void SetHostileTargetHighlighted(bool bHighlighted);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Subclass hook invoked when HealthComponent reaches zero (before OnSiegeEngineDestroyed broadcast). */
	virtual void OnEngineDestroyed() {}

	/** Subclass hook for extra active tick work (e.g., ram strike or bridge lowering). */
	virtual bool WantsExtraTick() const { return false; }

	/** Configures a non-colliding visual sub-mesh attached under HullMesh. */
	void SetupStaticVisualComponent(UStaticMeshComponent* Comp, const FVector& RelativeLocation);

	/** Snaps actor Z smoothly to ground/NavMesh so wheels stay flush at Z = 0. */
	void SnapToGround(float DeltaSeconds, bool bInstant);

	/** Smoothly turns actor yaw toward active horizontal velocity. */
	void UpdateMovementOrientation(float DeltaSeconds);

	void RefreshTickState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<USceneComponent> SiegeRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UStaticMeshComponent> HullMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UFloatingPawnMovement> MovementComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UIFHealthComponent> HealthComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Components")
	TObjectPtr<UIFSiegeCrewComponent> CrewComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|UI")
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Siege|Tactical")
	TObjectPtr<UDecalComponent> SelectionRingComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Team")
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::TeamB);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Role")
	EIFUnitRole SiegeRole = EIFUnitRole::BatteringRam;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Stats", meta = (ClampMin = "1.0"))
	float MaxHealth = 900.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Movement", meta = (ClampMin = "20.0"))
	float DefaultMoveSpeed = 200.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Movement", meta = (ClampMin = "10.0"))
	float TurnRateDegPerSec = 150.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Combat", meta = (ClampMin = "40.0"))
	float CombatRadiusCm = 175.f;

	/** Vertical offset above the siege engine origin for its overhead health bar (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|UI", meta = (ClampMin = "0.0", UIMin = "50.0", UIMax = "800.0"))
	float OverheadBarHeightCm = 360.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|UI")
	FLinearColor AllyHealthBarColor = FLinearColor(0.08f, 0.26f, 0.62f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|UI")
	FLinearColor EnemyHealthBarColor = FLinearColor(0.48f, 0.04f, 0.045f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Siege|UI", meta = (ClampMin = "200.0"))
	float OverheadWidgetMaxDrawDistance = 4200.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Siege|UI", meta = (ClampMin = "0.05"))
	float OverheadWidgetCullIntervalSeconds = 0.20f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Tactical")
	TObjectPtr<UMaterialInterface> SelectionRingMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Tactical")
	TObjectPtr<UMaterialInterface> HostileTargetRingMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Tactical", meta = (ClampMin = "40.0"))
	float SelectionRingRadiusCm = 270.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Siege|Death", meta = (ClampMin = "0.5"))
	float DestroyedLifeSpanSeconds = 4.f;

private:
	UFUNCTION()
	void HandleHealthChanged(float HealthPercent);

	UFUNCTION()
	void HandleDeath(AActor* DeadActor);

	void RefreshTacticalRingVisual();
	void UpdateOverheadWidgetVisibility();
	void RefreshOverheadWidgetCullState();
	void ApplyOverheadWidgetRenderState(bool bShowNow);

	EIFTacticalRingMode TacticalRingMode = EIFTacticalRingMode::None;
	FTimerHandle OverheadCullTimerHandle;
	bool bIsTacticalSelected = false;
	bool bSelectionRingDisplayEnabled = false;
	bool bOverheadWidgetLogicallyVisible = false;
	bool bOverheadWidgetCurrentlyShown = false;
	bool bHasDied = false;
};
