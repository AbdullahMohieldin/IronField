#pragma once

#include "CoreMinimal.h"
#include "Character/IFBaseCharacter.h"
#include "IFWorker.generated.h"

class UAnimMontage;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Civilian economy worker inheriting AIFBaseCharacter for team ID, PawnTeamA/PawnTeamB collision,
 * and UIFHealthComponent so enemy soldiers and Commanders can attack and kill workers.
 * Zero tick; driven centrally by UIFWorkerSubsystem.
 */
UCLASS()
class IRONFIELD_API AIFWorker : public AIFBaseCharacter
{
	GENERATED_BODY()

public:
	AIFWorker(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintCallable, Category = "IronField|Worker|Tactical")
	void SetTacticalSelected(bool bSelected, bool bShowRingNow = true);

	UFUNCTION(BlueprintCallable, Category = "IronField|Worker|Tactical")
	void SetSelectionRingDisplayVisible(bool bVisible);

	UFUNCTION(BlueprintPure, Category = "IronField|Worker|Tactical")
	bool IsTacticalSelected() const { return bIsTacticalSelected; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Worker|Animation")
	void PlayGatherSwingMontage();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnDeathStarted() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Worker|Components")
	TObjectPtr<UStaticMeshComponent> PlaceholderMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Worker|Tactical")
	TObjectPtr<UStaticMeshComponent> SelectionRingComponent;

	// Swappable placeholder mesh displayed when no skeletal mesh is assigned.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Worker")
	TObjectPtr<UStaticMesh> PlaceholderMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Worker|Stats", meta = (ClampMin = "1.0"))
	float WorkerMaxHealth = 45.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Worker|Movement", meta = (ClampMin = "50.0"))
	float WorkerMoveSpeed = 300.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Worker|Death", meta = (ClampMin = "0.5"))
	float CorpseLifeSpan = 5.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Worker|Tactical")
	TObjectPtr<UStaticMesh> SelectionRingMesh;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Worker|Tactical")
	TObjectPtr<UMaterialInterface> SelectionRingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Worker|Tactical", meta = (ClampMin = "0.0"))
	float SelectionRingGroundClearance = 2.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Worker|Animation")
	TObjectPtr<UAnimMontage> GatherMontage;

private:
	void RefreshSelectionRingVisual();

	bool bIsTacticalSelected = false;
	bool bSelectionRingDisplayEnabled = false;
};
