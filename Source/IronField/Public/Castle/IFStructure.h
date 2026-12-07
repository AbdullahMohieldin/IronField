#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFCastleTypes.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Actor.h"
#include "UObject/SoftObjectPtr.h"
#include "IFStructure.generated.h"

class AIFTerritory;
class UAIPerceptionStimuliSourceComponent;
class UBoxComponent;
class UIFHealthComponent;
class UIFStructureDataAsset;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UWidgetComponent;
struct FStreamableHandle;

/**
 * Base class for castle structures (Keep, GuardTower, WallSegment, WallCorner, Gate, GateDoor, Walkways, WallStairs).
 * Zero idle tick, event-driven health/destruction, Blueprint-authored footprint collision with role-based NavMesh carving,
 * and exact box-surface reach queries.
 */
UCLASS()
class IRONFIELD_API AIFStructure : public AActor, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AIFStructure();

	UPROPERTY(BlueprintAssignable, Category = "IronField|Structure|Events")
	FOnStructureDestroyed OnStructureDestroyed;

	// Initializes spawned structure from data, team, and owning territory before BeginPlay.
	void InitializeStructure(
		UIFStructureDataAsset* InStructureData,
		FGenericTeamId InTeamID,
		AIFTerritory* InOwningTerritory,
		bool bStartActive = true);

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	UIFStructureDataAsset* GetStructureData() const { return StructureData; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	EIFStructureType GetStructureType() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	EIFStructureState GetStructureState() const { return StructureState; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	bool IsStructureAlive() const { return StructureState != EIFStructureState::Destroyed; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	bool IsStructureActive() const { return StructureState == EIFStructureState::Active; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	bool IsKeep() const { return GetStructureType() == EIFStructureType::Keep; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	bool IsBarracks() const { return GetStructureType() == EIFStructureType::Barracks; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Production")
	EIFProductionCapability GetProductionCapability() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	UIFHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	AIFTerritory* GetOwningTerritory() const { return OwningTerritory.Get(); }

	void SetOwningTerritory(AIFTerritory* InTerritory);

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	FVector GetFootprintExtent() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Combat")
	FVector GetClosestSurfacePoint2D(const FVector& FromLocation) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Combat")
	FVector GetClosestSurfacePoint(const FVector& FromLocation) const;

	FVector GetSpreadCombatApproachPoint(const FVector& FromLocation, float CapsuleRadius, float LateralOffset) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Combat")
	float GetHorizontalSurfaceDistance(const FVector& FromLocation) const;

	void GetWorldCollisionBoxes(TArray<FIFWorldCollisionBox>& OutBoxes) const;
	void GetWorldConnectors(TArray<FIFWorldConnector>& OutWorldConnectors) const;

	static void ComputeWorldCollisionBoxes(
		const UIFStructureDataAsset* Data,
		const FVector& Location,
		float YawDeg,
		TArray<FIFWorldCollisionBox>& OutBoxes);

	static void ComputeWorldConnectors(
		const UIFStructureDataAsset* Data,
		const FVector& Location,
		float YawDeg,
		TArray<FIFWorldConnector>& OutWorldConnectors);

	void CollapseStructure(AActor* KillerActor = nullptr);

	void SetHostStructure(AIFStructure* InHost);

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	AIFStructure* GetHostStructure() const { return HostStructure.Get(); }

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Tactical")
	void SetHostileTargetHighlighted(bool bHighlighted);

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Tactical")
	void SetFriendlySelected(bool bSelected);

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Tactical")
	bool IsFriendlySelected() const { return bFriendlySelected; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Tactical")
	void RelocateStructure(const FVector& NewLocation, float NewYaw, AIFTerritory* NewTerritory = nullptr);

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Tactical")
	void DemolishStructure();

	virtual float TakeDamage(
		float DamageAmount,
		struct FDamageEvent const& DamageEvent,
		class AController* EventInstigator,
		AActor* DamageCauser) override;

	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override;
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamID; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void OnTeamChanged(FGenericTeamId PreviousTeam, FGenericTeamId NewTeam) {}
	virtual void OnStructureActivated() {}
	virtual void OnStructureDeactivated() {}
	virtual void OnStructureRelocated() {}
	virtual void OnStructureDestroyedFeedback() {}
	virtual EIFStructureType GetDefaultStructureType() const { return EIFStructureType::WallSegment; }
	virtual bool IsFootprintColliderBox(const UBoxComponent* Box) const;
	virtual bool IsProtectedQueryPrimitive(const UPrimitiveComponent* Prim) const { return false; }
	virtual bool ShouldBlockNavigation() const { return IsStructureAlive(); }
	virtual void GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const;

	void SetStructureState(EIFStructureState NewState);
	void SetStructureCollisionBlocking(bool bBlockPawnsAndNav);
	void ApplyFootprintConfiguration();
	void RebuildWorldBoundsCache();
	void RefreshOverheadWidget();
	void UpdateOverheadWidgetVisibility();
	void RefreshSelectionRingVisual();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UBoxComponent> BoundsCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UIFHealthComponent> HealthComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UStaticMeshComponent> SelectionRingComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Config")
	TObjectPtr<UIFStructureDataAsset> StructureData;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Team")
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::TeamA);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|UI")
	FLinearColor TeamAHealthBarColor = FLinearColor(0.08f, 0.26f, 0.62f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|UI")
	FLinearColor TeamBHealthBarColor = FLinearColor(0.48f, 0.04f, 0.045f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|UI")
	FLinearColor NeutralHealthBarColor = FLinearColor(0.254f, 0.235f, 0.198f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|Tactical")
	TSoftObjectPtr<UStaticMesh> SelectionRingMesh;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|Tactical")
	TSoftObjectPtr<UMaterialInterface> FriendlyRingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|Tactical")
	TSoftObjectPtr<UMaterialInterface> HostileRingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|Tactical", meta = (ClampMin = "0.0"))
	float SelectionOutlineMarginCm = 18.f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBoxComponent>> FootprintCollisionBoxes;

private:
	UFUNCTION()
	void HandleHealthChanged(float HealthPercent);

	UFUNCTION()
	void HandleHealthDepleted(AActor* DeadActor);

	UFUNCTION()
	void HandleHostStructureDestroyed(AIFStructure* DestroyedHost, AActor* KillerActor);

	void HandleStructureDestroyedInternal(AActor* KillerActor);
	void RequestStructureAssets();
	void HandleStructureAssetsLoaded();
	void EnforceCameraIgnoreOnVisuals();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SelectionOutlineMID;

	TWeakObjectPtr<UMaterialInterface> LastSelectionOutlineSourceMat;
	TArray<FIFWorldCollisionBox> CachedWorldBoxes;
	TArray<FIFWorldConnector> CachedWorldConnectors;

	TWeakObjectPtr<AIFTerritory> OwningTerritory;
	TWeakObjectPtr<AIFStructure> HostStructure;
	TWeakObjectPtr<AActor> LastDamageInstigator;
	TSharedPtr<FStreamableHandle> StructureAssetsLoadHandle;
	FTimerHandle HostCollapseTimerHandle;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Structure|State", meta = (AllowPrivateAccess = "true"))
	EIFStructureState StructureState = EIFStructureState::Active;

	bool bInitializedFromSpawn = false;
	bool bFootprintConfigured = false;
	bool bFriendlySelected = false;
	bool bHostileRingHighlighted = false;
};
