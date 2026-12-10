#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFCastleTypes.h"
#include "Combat/IFTeamTypes.h"
#include "Economy/IFEconomyTypes.h"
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

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFStructureMaterialPalette
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor")
	FLinearColor ArmorBaseColor = FLinearColor(0.36f, 0.40f, 0.46f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor")
	FLinearColor ArmorGroundTint = FLinearColor(0.11f, 0.12f, 0.14f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor")
	float ArmorMetallic = 0.44f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor")
	float ArmorRoughnessMin = 0.36f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Armor")
	float ArmorRoughnessMax = 0.58f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Plinth")
	FLinearColor PlinthBaseColor = FLinearColor(0.10f, 0.11f, 0.125f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Plinth")
	FLinearColor PlinthGroundTint = FLinearColor(0.055f, 0.06f, 0.065f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trim")
	FLinearColor TrimBaseColor = FLinearColor(0.36f, 0.24f, 0.095f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trim")
	FLinearColor TrimGroundTint = FLinearColor(0.15f, 0.10f, 0.05f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trim")
	float TrimMetallic = 0.88f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Glow")
	FLinearColor GlowColor = FLinearColor(0.04f, 0.55f, 1.0f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Glow")
	float GlowEmissiveIntensity = 2.6f;
};

/**
 * Base class for tactical RTS structures (Keep, Barracks, Farm, GoldMine, WallSegment, WallCorner, Gate, GuardTower).
 * Zero idle tick, event-driven health/destruction, data-driven footprint collision with NavMesh carving,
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

	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnAnyStructureDamaged, AIFStructure* /*Structure*/, AActor* /*InstigatorActor*/, float /*DamageAmount*/);
	static FOnAnyStructureDamaged OnAnyStructureDamaged;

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
	UStaticMeshComponent* GetStructureMesh() const { return StructureMesh; }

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

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Repair")
	bool IsRepairing() const { return bIsRepairing; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Repair")
	float GetRepairProgress() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Repair")
	FIFResourceBundle ComputeRepairCost() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Repair")
	bool CanStartRepair() const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Repair")
	bool StartRepair();

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Repair")
	void CancelRepair();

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
	virtual void OnConstruction(const FTransform& Transform) override;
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
	virtual bool IsAuxiliaryVisualComponent(const UStaticMeshComponent* MeshComp) const { return false; }
	virtual bool ShouldBlockNavigation() const { return IsStructureAlive(); }
	virtual void GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const;

	void SetStructureState(EIFStructureState NewState);
	void SetStructureCollisionBlocking(bool bBlockPawnsAndNav);
	void ApplyFootprintConfiguration();
	void RebuildWorldBoundsCache();
	void RefreshOverheadWidget();
	void UpdateOverheadWidgetVisibility();
	void RefreshSelectionRingVisual();

	/** Grounded actor root at Z=0. All Blueprint collision boxes, snap connectors, and visuals attach beneath this root. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<USceneComponent> StructureRoot;

	/** Container for the primary structure mesh and any auxiliary animated visual sub-meshes. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<USceneComponent> VisualRoot;

	/** Primary visual static mesh authored directly on each structure Blueprint (drives Viewport, thumbnails, and placement ghost). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UStaticMeshComponent> StructureMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UIFHealthComponent> HealthComponent;

	/** Screen-space overhead health bar; position directly in the Blueprint Viewport. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UWidgetComponent> OverheadWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UStaticMeshComponent> SelectionRingComponent;

	/** Gameplay and economy definition asset for this structure (type, max health, build cost). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Config")
	TObjectPtr<UIFStructureDataAsset> StructureData;

	/** Owning faction team ID (0 = Team A / Dawn, 1 = Team B / Dusk, 255 = Neutral). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Team")
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::TeamA);

	/** Time required to repair this structure from 0% to 100% health (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Structure|Repair", meta = (ClampMin = "1.0", DisplayName = "Full Repair Duration (s)"))
	float RepairDurationSeconds = 5.0f;

	/** Overhead health bar fill color for Team A structures. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Visuals")
	FLinearColor TeamAHealthBarColor = FLinearColor(0.08f, 0.26f, 0.62f, 1.0f);

	/** Overhead health bar fill color for Team B structures. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Visuals")
	FLinearColor TeamBHealthBarColor = FLinearColor(0.48f, 0.04f, 0.045f, 1.0f);

	/** Overhead health bar fill color for Neutral structures. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Visuals")
	FLinearColor NeutralHealthBarColor = FLinearColor(0.254f, 0.235f, 0.198f, 1.0f);

	/** Team A material tint and emissive glow overrides applied to named Citadel material slots. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Visuals")
	FIFStructureMaterialPalette TeamAPalette;

	/** Team B material tint and emissive glow overrides applied to named Citadel material slots. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Visuals")
	FIFStructureMaterialPalette TeamBPalette;

	/** Neutral material tint and emissive glow overrides applied to named Citadel material slots. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Visuals")
	FIFStructureMaterialPalette NeutralPalette;

	/** Ground selection outline mesh displayed when selected or targeted in Tactical mode. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TSoftObjectPtr<UStaticMesh> SelectionRingMesh;

	/** Selection outline material used for friendly structures. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TSoftObjectPtr<UMaterialInterface> FriendlyRingMaterial;

	/** Selection outline material used when hovering or targeting hostile structures. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TSoftObjectPtr<UMaterialInterface> HostileRingMaterial;

	/** Extra horizontal padding added around the structure footprint for the tactical selection outline (cm). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical", meta = (ClampMin = "0.0", DisplayName = "Selection Outline Margin (cm)"))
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
	void ApplyTeamMaterialPalette();
	const FIFStructureMaterialPalette& ResolveTeamMaterialPalette() const;
	void EnforceCameraIgnoreOnVisuals();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> TeamMaterialMIDs;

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
	FTimerHandle RepairTimerHandle;

	void TickRepairStep();
	bool HasStandingFriendlyKeep() const;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Structure|State", meta = (AllowPrivateAccess = "true"))
	EIFStructureState StructureState = EIFStructureState::Active;

	float RepairElapsedSeconds = 0.f;
	float RepairHealRatePerSec = 0.f;
	bool bIsRepairing = false;
	bool bInitializedFromSpawn = false;
	bool bFootprintConfigured = false;
	bool bFriendlySelected = false;
	bool bHostileRingHighlighted = false;
};
