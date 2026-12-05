#pragma once

#include "CoreMinimal.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFCombatTypes.h"
#include "InputActionValue.h"
#include "IFPlayerCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class USphereComponent;
class USpringArmComponent;
class UIFStaminaComponent;

UCLASS()
class IRONFIELD_API AIFPlayerCharacter : public AIFBaseCharacter
{
	GENERATED_BODY()

public:
	AIFPlayerCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintPure, Category = "IronField|Player|Components")
	UIFStaminaComponent* GetStaminaComponent() const { return StaminaComponent; }

	virtual bool IsCommanderHero() const override { return true; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Player|Respawn")
	virtual void RespawnAtCastle(const FVector& SpawnLocation, const FRotator& SpawnRotation) override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Player|Combat")
	void StartBlock();

	UFUNCTION(BlueprintCallable, Category = "IronField|Player|Combat")
	void StopBlock();

	UFUNCTION(BlueprintCallable, Category = "IronField|Player|Combat")
	void RequestLeapSlam();

	UFUNCTION(BlueprintCallable, Category = "IronField|Player|Tactical")
	void EnterTacticalStandby();

	UFUNCTION(BlueprintCallable, Category = "IronField|Player|Tactical")
	void ExitTacticalStandby();

	void RefreshInteractionPrompt();

	/** Smoothly blends subtle movement drag while brushing through friendly soldiers (driven by UIFFormationSubsystem). */
	void UpdateCrowdDrag(bool bBrushingAllies, float DeltaTime);

	UFUNCTION(Exec)
	void DebugDamage(float Amount);

	virtual void Jump() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void OnDeathStarted() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input", meta = (ClampMin = "0"))
	int32 DefaultMappingPriority = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> SprintAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> AttackAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> BlockAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> LeapSlamAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Player|Input")
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "0.0"))
	float WalkSpeed = 475.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "0.0"))
	float SprintSpeed = 720.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "0.0"))
	float BlockingSpeed = 260.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "0.0"))
	float AttackMoveSpeed = 325.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SprintInputThreshold = 0.2f;

	/** Subtle speed multiplier while actively brushing through friendly soldiers for tactile weight without blocking. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "0.5", ClampMax = "1.0"))
	float CrowdDragSpeedMultiplier = 0.87f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Movement", meta = (ClampMin = "1.0"))
	float CrowdDragBlendSpeed = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Camera", meta = (ClampMin = "-89.0", ClampMax = "89.0"))
	float CameraMinPitch = -65.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Camera", meta = (ClampMin = "-89.0", ClampMax = "89.0"))
	float CameraMaxPitch = 25.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Stamina", meta = (ClampMin = "0.0"))
	float SprintStaminaDrainRate = 12.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Player|Stamina", meta = (ClampMin = "0.0"))
	float MinimumStaminaToStartSprint = 20.f;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Player|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Player|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Player|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UIFStaminaComponent> StaminaComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Player|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> InteractionSphere;

	UPROPERTY(VisibleInstanceOnly, Category = "IronField|Player|Movement")
	bool bIsSprinting = false;

	bool bSprintRequested = false;
	bool bIsInTacticalStandby = false;
	float CurrentCrowdDragAlpha = 0.f;

	UPROPERTY(VisibleInstanceOnly, Category = "IronField|Player|Movement")
	FVector2D CachedMovementInput = FVector2D::ZeroVector;

	TArray<TWeakObjectPtr<AActor>> NearbyInteractables;
	FTimerHandle InteractionPromptTimerHandle;
	FText LastDisplayedPromptText;

	void Move(const FInputActionValue& Value);
	void StopMoving();
	void Look(const FInputActionValue& Value);
	void StartSprint();
	void StopSprint();
	void Attack();
	void HandleInteract();

	UFUNCTION()
	void HandleStaminaDepleted();

	UFUNCTION()
	void HandleCombatStateChanged(EIFCombatState PreviousState, EIFCombatState NewState);

	UFUNCTION()
	void HandleInteractionBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleInteractionEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	AActor* GetNearestInteractable() const;
	void ClearNearbyInteractablesAndPrompt();
	void UpdateInteractionPromptTimer();
	void BindInputActions();
	void AddDefaultMappingContext();
	void RemoveDefaultMappingContext();

	void UpdateMovementSpeed();
	void UpdateSprintState();
	bool HasSprintInput() const;
	float CalculateDesiredMovementSpeed() const;

};