#pragma once

#include "CoreMinimal.h"
#include "Character/IFBaseCharacter.h"
#include "IFCommanderCharacter.generated.h"

class UIFCommanderPersonalityDataAsset;
class UIFFortressTemplateDataAsset;
class UIFPlayerCombatComponent;
class UIFStaminaComponent;
class UWidgetComponent;

/**
 * AI-controlled Commander character (one per AI faction).
 * Shares the hero's 3-hit combo, directional shield block, and LeapSlam via UIFPlayerCombatComponent,
 * uses its faction team collision channel, participates in friendly unit parting, and follows the
 * symmetric escalating respawn rule in AIFGameMode.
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

	/** Faction this Commander belongs to when its pawn team ID is unset (NoTeam). */
	UFUNCTION(BlueprintPure, Category = "IronField|Commander|Identity")
	FGenericTeamId GetDefaultTeamId() const { return DefaultTeamId; }

	UFUNCTION(BlueprintPure, Category = "IronField|Commander|Identity")
	UIFCommanderPersonalityDataAsset* GetPersonalityAsset() const { return PersonalityAsset; }

	const TArray<TObjectPtr<UIFFortressTemplateDataAsset>>& GetPreferredFortressTemplates() const { return PreferredFortressTemplates; }

	void UpdateMovementSpeed();
	virtual void HandleTeamStarvationStateChanged(bool bIsStarving) override;
	virtual void HandleSlowTerrainMultiplierChanged() override { UpdateMovementSpeed(); }

protected:
	/** Owning faction applied by the Commander controller when the pawn has no team ID yet. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Identity")
	FGenericTeamId DefaultTeamId = FGenericTeamId::NoTeam;

	/** Personality weights for this Commander (overrides the controller asset when set). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Identity")
	TObjectPtr<UIFCommanderPersonalityDataAsset> PersonalityAsset;

	/** Preferred fortress build styles for this Commander (overrides personality templates when set). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Identity")
	TArray<TObjectPtr<UIFFortressTemplateDataAsset>> PreferredFortressTemplates;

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
