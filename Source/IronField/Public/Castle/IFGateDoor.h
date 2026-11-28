#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "Core/IFInteractable.h"
#include "IFGateDoor.generated.h"

class UBoxComponent;
class UPrimitiveComponent;
class USceneComponent;
class UStaticMeshComponent;

/**
 * Double-leaf destructible castle gate door mounted inside a Gate archway.
 * Zero idle tick: ticks only during the 0.35s open/close swing interpolation.
 */
UCLASS()
class IRONFIELD_API AIFGateDoor : public AIFStructure, public IIFInteractable
{
	GENERATED_BODY()

public:
	AIFGateDoor();

	UFUNCTION(BlueprintCallable, Category = "IronField|GateDoor")
	void ToggleGateOpen();

	UFUNCTION(BlueprintCallable, Category = "IronField|GateDoor")
	void SetGateOpen(bool bNewOpen);

	UFUNCTION(BlueprintPure, Category = "IronField|GateDoor")
	bool IsGateOpen() const { return bIsGateOpen; }

	UFUNCTION(BlueprintPure, Category = "IronField|GateDoor")
	AIFStructure* GetHostGate() const { return GetHostStructure(); }

	// IIFInteractable
	virtual bool CanInteract(AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	virtual FText GetInteractPromptText(AActor* Interactor) const override;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnStructureDestroyedFeedback() override;
	virtual bool IsFootprintColliderBox(const UBoxComponent* Box) const override;
	virtual bool IsProtectedQueryPrimitive(const UPrimitiveComponent* Prim) const override;
	virtual bool ShouldBlockNavigation() const override { return IsStructureAlive() && !bIsGateOpen; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|GateDoor|Components")
	TObjectPtr<UBoxComponent> InteractionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|GateDoor|Components")
	TObjectPtr<USceneComponent> LeftDoorPivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|GateDoor|Components")
	TObjectPtr<UStaticMeshComponent> LeftDoorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|GateDoor|Components")
	TObjectPtr<USceneComponent> RightDoorPivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|GateDoor|Components")
	TObjectPtr<UStaticMeshComponent> RightDoorMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|GateDoor|Config", meta = (ClampMin = "10.0", ClampMax = "135.0"))
	float OpenAngleDegrees = 90.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|GateDoor|Config", meta = (ClampMin = "0.05"))
	float SwingDurationSeconds = 0.35f;

private:
	void ApplyDoorLeafYaw(float Alpha);
	void ApplyGatePassability(bool bOpen);
	bool HasBlockingPawnsInDoorway() const;
	void RetryCloseWhenClear();

	FTimerHandle CloseRetryTimerHandle;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|GateDoor|State", meta = (AllowPrivateAccess = "true"))
	bool bIsGateOpen = false;

	float CurrentOpenAlpha = 0.f;
	float TargetOpenAlpha = 0.f;
};
