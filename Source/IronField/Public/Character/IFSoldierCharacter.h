#pragma once

#include "CoreMinimal.h"
#include "Character/IFBaseCharacter.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSoldierCharacter.generated.h"

class AActor;
class AIFSoldierAIController;
class UIFStaminaComponent;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UWidgetComponent;

UCLASS()
class IRONFIELD_API AIFSoldierCharacter : public AIFBaseCharacter
{
	GENERATED_BODY()

public:
	AIFSoldierCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintPure, Category = "IronField|Soldier|Components")
	UIFStaminaComponent* GetStaminaComponent() const { return StaminaComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Soldier|AI")
	AIFSoldierAIController* GetSoldierController() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Soldier|Formation")
	int32 GetOrderGroupId() const { return OrderGroupId; }

	void SetOrderGroupId(int32 NewOrderGroupId) { OrderGroupId = NewOrderGroupId; }

	float GetFormationMarchSpeed() const { return FormationMarchSpeed; }
	float GetSpeedVariationPercent() const { return SpeedVariationPercent; }
	void SetDesiredMoveSpeed(float SpeedCmPerSec);

	float GetEffectiveAttackRange(const AActor* Target) const;
	float GetMaxMeleeEngagementRange(const AActor* Target) const;
	float GetHorizontalDistanceToTarget(const AActor* Target) const;
	bool IsTargetInMeleeReach(const AActor* Target, bool bAllowHoldBuffer = false) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Soldier|Combat")
	float GetMaxMeleeVerticalDistance() const { return MaxMeleeVerticalDistance; }

	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Soldier|Tactical")
	void SetTacticalSelected(bool bSelected, bool bShowRingNow = true);

	UFUNCTION(BlueprintCallable, Category = "IronField|Soldier|Tactical")
	void SetSelectionRingDisplayVisible(bool bVisible);

	UFUNCTION(BlueprintCallable, Category = "IronField|Soldier|Tactical")
	void SetHostileTargetHighlighted(bool bHighlighted);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnDeathStarted() override;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Combat", meta = (ClampMin = "0.0"))
	float AttackRange = 60.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Combat", meta = (ClampMin = "0.0"))
	float AttackRangeBuffer = 25.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Combat", meta = (ClampMin = "20.0"))
	float MaxMeleeVerticalDistance = 120.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Movement", meta = (ClampMin = "50.0"))
	float FormationMarchSpeed = 260.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Movement", meta = (ClampMin = "0.0", ClampMax = "0.15"))
	float SpeedVariationPercent = 0.03f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Death", meta = (ClampMin = "0.0"))
	float CorpseLifeSpan = 12.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Death")
	bool bEnableRagdollDeath = true;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Death", meta = (ClampMin = "0.0"))
	float RagdollTransitionDelaySeconds = 0.28f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Death", meta = (ClampMin = "0.0"))
	float RagdollFreezeDelaySeconds = 2.2f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Death", meta = (ClampMin = "0.0"))
	float RagdollDeathImpulse = 220.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Soldier|UI")
	FLinearColor AllyHealthBarColor = FLinearColor(0.068f, 0.198f, 0.386f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Soldier|UI")
	FLinearColor EnemyHealthBarColor = FLinearColor(0.366f, 0.032f, 0.032f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|UI", meta = (ClampMin = "200.0"))
	float OverheadWidgetMaxDrawDistance = 3500.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|UI", meta = (ClampMin = "0.05"))
	float OverheadWidgetCullIntervalSeconds = 0.20f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Tactical")
	TObjectPtr<UStaticMesh> SelectionRingMesh;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Tactical")
	TObjectPtr<UMaterialInterface> SelectionRingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Tactical")
	TObjectPtr<UMaterialInterface> HostileTargetRingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Soldier|Tactical", meta = (ClampMin = "0.0"))
	float SelectionRingGroundClearance = 2.f;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Soldier|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UIFStaminaComponent> StaminaComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Soldier|UI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Soldier|Tactical", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> SelectionRingComponent;

	void UpdateSelectionRingTransform();
	void RefreshTacticalRingVisual();
	void UpdateOverheadWidgetVisibility();
	void RefreshOverheadWidgetCullState();
	void ApplyOverheadWidgetRenderState(bool bShowNow);

	UFUNCTION()
	void HandleHealthChanged(float HealthPercent);

	int32 OrderGroupId = INDEX_NONE;
	EIFTacticalRingMode TacticalRingMode = EIFTacticalRingMode::None;
	bool bIsTacticalSelected = false;
	bool bSelectionRingDisplayEnabled = false;
	bool bOverheadWidgetLogicallyVisible = false;
	bool bOverheadWidgetCurrentlyShown = false;

	void ActivateRagdollDeath();
	void FreezeSettledRagdoll();
	FTimerHandle OverheadCullTimerHandle;
	FTimerHandle RagdollTransitionTimerHandle;
	FTimerHandle RagdollFreezeTimerHandle;
};
