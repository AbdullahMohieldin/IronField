#pragma once

#include "CoreMinimal.h"
#include "Character/IFBaseCharacter.h"
#include "IFCommanderCharacter.generated.h"

class UIFPlayerCombatComponent;
class UIFStaminaComponent;
class UWidgetComponent;

/**
 * AI-controlled Enemy Commander character.
 * Shares the hero's 3-hit combo, directional shield block, and LeapSlam via UIFPlayerCombatComponent,
 * uses unified PawnTeamB team collision, participates in friendly unit parting, and follows the symmetric
 * 4s Keep-backed respawn / permadeath rule in AIFGameMode.
 */
UCLASS()
class IRONFIELD_API AIFCommanderCharacter : public AIFBaseCharacter
{
	GENERATED_BODY()

public:
	AIFCommanderCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool IsCommanderHero() const override { return true; }
	virtual void RespawnAtCastle(const FVector& SpawnLocation, const FRotator& SpawnRotation) override;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnCommanderRespawned, AIFCommanderCharacter* /*Commander*/);
	FOnCommanderRespawned OnCommanderRespawned;

	UFUNCTION(BlueprintPure, Category = "IronField|Commander|Components")
	UIFStaminaComponent* GetStaminaComponent() const { return StaminaComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Commander|Components")
	UIFPlayerCombatComponent* GetCommanderCombatComponent() const;

	void UpdateMovementSpeed();
	virtual void HandleTeamStarvationStateChanged(bool bIsStarving) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnDeathStarted() override;
	virtual void OnDamagedByActor(AActor* InstigatorActor) override;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Movement", meta = (ClampMin = "100.0"))
	float WalkSpeed = 420.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Movement", meta = (ClampMin = "100.0"))
	float AttackMoveSpeed = 300.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Movement", meta = (ClampMin = "100.0"))
	float BlockingWalkSpeed = 240.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|UI")
	FLinearColor CommanderHealthBarColor = FLinearColor(0.58f, 0.04f, 0.05f, 1.0f);

private:
	UFUNCTION()
	void HandleCombatStateChanged(EIFCombatState PreviousState, EIFCombatState NewState);

	UFUNCTION()
	void HandleHealthChanged(float HealthPercent);

	void UpdateOverheadWidgetVisibility();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UIFStaminaComponent> StaminaComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Commander|UI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent;
};
