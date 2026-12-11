#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "Core/IFInteractable.h"
#include "IFGateDoor.generated.h"

class UBoxComponent;
class UPrimitiveComponent;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Unified destructible RTS Gatehouse with built-in animated sliding double-leaf blast doors.
 * Zero idle tick: ticks only during the 0.35s open/close horizontal slide interpolation.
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
	const UBoxComponent* GetDoorwayBox() const;

	UFUNCTION(BlueprintPure, Category = "IronField|GateDoor")
	AIFStructure* GetHostGate() const { return GetHostStructure(); }

	// IIFInteractable
	virtual bool CanInteract(AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	virtual FText GetInteractPromptText(AActor* Interactor) const override;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnStructureDestroyedFeedback() override;
	virtual void OnStructureActivated() override;
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::Gate; }
	virtual bool IsFootprintColliderBox(const UBoxComponent* Box) const override;
	virtual bool IsProtectedQueryPrimitive(const UPrimitiveComponent* Prim) const override;
	virtual bool IsAuxiliaryVisualComponent(const UStaticMeshComponent* MeshComp) const override;
	virtual bool ShouldBlockNavigation() const override { return IsStructureAlive(); }
	virtual bool WantsActorTick() const override { return Super::WantsActorTick() || !FMath::IsNearlyEqual(CurrentOpenAlpha, TargetOpenAlpha, 0.001f); }
	virtual void GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const override;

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

	/** Shared static mesh applied to both LeftDoorMesh and RightDoorMesh; assign in BP_Structure_Gate. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Gate Door|Visuals")
	TObjectPtr<UStaticMesh> DoorLeafMeshHard;

	/** Half-width horizontal offset from gate center to each door leaf pivot when closed (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Gate Door|Motion", meta = (ClampMin = "0.0", DisplayName = "Closed Leaf Offset X (cm)"))
	float ClosedDoorOffsetXCm = 90.f;

	/** Horizontal travel distance each door leaf slides outward when opening (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Gate Door|Motion", meta = (ClampMin = "10.0", DisplayName = "Open Slide Distance (cm)"))
	float OpenSlideDistanceCm = 80.f;

	/** Time for the blast doors to slide fully open or closed (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Gate Door|Motion", meta = (ClampMin = "0.05", DisplayName = "Slide Duration (s)"))
	float SlideDurationSeconds = 0.35f;

private:
	void EnsureDoorLeafMeshes();
	bool IsDoorwayBlockerBox(const UBoxComponent* Box) const;
	void ApplyDoorLeafPose(float Alpha);
	void ApplyGatePassability(bool bOpen);
	bool HasBlockingPawnsInDoorway() const;
	void RetryCloseWhenClear();

	FTimerHandle CloseRetryTimerHandle;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|GateDoor|State", meta = (AllowPrivateAccess = "true"))
	bool bIsGateOpen = false;

	float CurrentOpenAlpha = 0.f;
	float TargetOpenAlpha = 0.f;
};
