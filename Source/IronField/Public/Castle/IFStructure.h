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
class UDecalComponent;
class UGeometryCollection;
class UIFHealthComponent;
class UIFStructureDataAsset;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UWidgetComponent;
struct FStreamableHandle;

/**
 * Base class for tactical RTS structures (Keep, Barracks, GoldMine, PowerExtractor, WallSegment, WallCorner, Gate, GuardTower).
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

	// Initializes spawned structure from data, team, and owning territory before BeginPlay.
	void InitializeStructure(
		UIFStructureDataAsset* InStructureData,
		FGenericTeamId InTeamID,
		AIFTerritory* InOwningTerritory,
		bool bStartUnderConstruction = false);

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
	bool IsUnderConstruction() const { return StructureState == EIFStructureState::UnderConstruction; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	bool IsBreachedRubble() const { return bIsBreachedRubble; }

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Destruction")
	EIFWallRuinType GetWallRuinType() const { return WallRuinType; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Destruction")
	void RefreshBreachRunTopology();

	UFUNCTION(BlueprintPure, Category = "IronField|Structure")
	float GetConstructionProgress() const;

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

	void SetSupportWall(AIFStructure* InSupportWall);

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Dependencies")
	AIFStructure* GetSupportWall() const { return GetHostStructure(); }

	void ClearAttachedDependents();
	void ApplyRuinVisualForTopology(EIFWallRuinType NewRuinType, int32 MiddleVariantSeed);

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

	/** Switches a WallSegment between normal merlon collision and a flush Z=450 walkable assault deck when a Siege Tower docks. */
	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Siege")
	void SetSiegeTowerAssaultDocked(bool bDocked);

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

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Workers")
	void RegisterActiveWorker(AActor* Worker);

	UFUNCTION(BlueprintCallable, Category = "IronField|Structure|Workers")
	void UnregisterActiveWorker(AActor* Worker);

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Workers")
	int32 GetActiveWorkerCount() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Workers")
	float GetEffectiveWorkerSpeedMultiplier() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Workers")
	bool NeedsWorkerConstruction() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Workers")
	bool NeedsWorkerRepair() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Workers")
	bool NeedsAnyWorker() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Structure|Workers")
	FVector GetWorkerStandLocation(const AActor* Worker) const;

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

	virtual void Tick(float DeltaSeconds) override;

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
	virtual bool ShouldUsePassableRuinCollision() const { return false; }
	static EIFCollisionRole ResolveCollisionBoxRole(const UBoxComponent* Box);
	virtual bool WantsActorTick() const { return IsUnderConstruction() && IsStructureAlive(); }
	virtual float GetRangeRingRadiusCm() const { return 0.f; }
	virtual void GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const;

	void SetStructureState(EIFStructureState NewState);
	void ApplyFootprintConfiguration();
	void RebuildWorldBoundsCache();
	void RefreshOverheadWidget();
	void UpdateOverheadWidgetVisibility();
	void HideOverheadWidgetImmediately();
	void RefreshSelectionRingVisual();
	UStaticMesh* ResolveRuinMeshForState(EIFWallRuinType RuinType, int32 MiddleVariantSeed) const;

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
	TObjectPtr<UDecalComponent> SelectionRingComponent;

	/** Projected ground range-ring shown while a ranged structure (Guard Tower) is friendly-selected. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Components")
	TObjectPtr<UDecalComponent> RangeRingComponent;

	/** Gameplay and economy definition asset for this structure (type, max health, build cost). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Config")
	TObjectPtr<UIFStructureDataAsset> StructureData;

	/** Owning faction team ID (0 = TeamA, 1 = TeamB, 2 = TeamC, 255 = Neutral). */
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

	/** Extra horizontal padding added around the structure footprint for the tactical selection outline (cm). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical", meta = (ClampMin = "0.0", DisplayName = "Selection Outline Margin (cm)"))
	float SelectionOutlineMarginCm = 18.f;

	/** Decal material instance for the friendly selection outline (projected, slope-safe). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TObjectPtr<UMaterialInterface> FriendlySelectionDecalMaterialHard;

	/** Decal material instance for the hostile selection outline (projected, slope-safe). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TObjectPtr<UMaterialInterface> HostileSelectionDecalMaterialHard;

	/** Firing-arc material instance for the ground range ring (ArcHalfAngleRad / InnerRangeRatio scalar parameters driven from C++). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TObjectPtr<UMaterialInterface> RangeRingDecalMaterialHard;

	/** Optional translucent Fresnel rim overlay material applied to StructureMesh while selected or targeted. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	TObjectPtr<UMaterialInterface> SelectionOverlayMaterialHard;

	/** Friendly Fresnel rim tint passed to SelectionOverlayMaterialHard. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	FLinearColor FriendlySelectionOverlayColor = FLinearColor(0.28f, 0.82f, 1.0f, 1.0f);

	/** Hostile Fresnel rim tint passed to SelectionOverlayMaterialHard. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Tactical")
	FLinearColor HostileSelectionOverlayColor = FLinearColor(1.0f, 0.16f, 0.12f, 1.0f);

	/** Optional Chaos Geometry Collection spawned and shattered when this structure is demolished or destroyed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Destruction")
	TObjectPtr<UGeometryCollection> FracturedGeometryCollection;

	/** Optional breached rubble mesh swapped in on destruction (keeps actor as a walkable breach instead of destroying). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Destruction")
	TObjectPtr<UStaticMesh> BreachedMeshHard;

	/** Optional support wall assigned on level-placed dependent structures (e.g. WallStairs attached to a WallSegment). */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "IronField|Structure|Dependencies")
	TObjectPtr<AIFStructure> InitialSupportWall;

	/** When true and BreachedMeshHard is assigned, friendly builders/commanders can repair the breached rubble back to active. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Destruction")
	bool bAllowBreachedRepair = false;

	/** Optional Niagara dust/smoke burst spawned at the collapse base to mask the intact-to-ruin swap. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Destruction")
	TObjectPtr<UNiagaraSystem> DestructionDustNiagara;

	/** Lifetime in seconds for the fractured debris actor before cleanup. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Destruction", meta = (ClampMin = "1.0", DisplayName = "Debris Lifespan (s)"))
	float DestructionDebrisLifespanSeconds = 4.5f;

	/** Radius (cm) for the outward crumble impulse applied when the structure fractures. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Destruction", meta = (ClampMin = "50.0", DisplayName = "Destruction Impulse Radius (cm)"))
	float DestructionImpulseRadiusCm = 550.f;

	/** Radial velocity (cm/s) imparted to fractured pieces on demolition or destruction. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Structure|Destruction", meta = (ClampMin = "0.0", DisplayName = "Destruction Impulse Velocity (cm/s)"))
	float DestructionImpulseVelocity = 420.f;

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
	void StartConstructionRamp();
	void TickConstructionStep(float DeltaSeconds);
	void CompleteConstruction();
	void ApplyConstructionVisualProgress(float Progress);
	void RequestStructureAssets();
	void HandleStructureAssetsLoaded();
	void ApplyTeamMaterialPalette();
	void EnforceCameraIgnoreOnVisuals();
	void DisplaceUnitsOnCollapsingDeck(AActor* KillerActor) const;
	void EnterBreachedRubbleState();
	void RestoreFromBreachedRubble();
	void SpawnFracturedDestructionDebris(AActor* KillerActor) const;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> IntactMeshCached;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SelectionOutlineMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RangeRingMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SelectionOverlayMID;

	UPROPERTY(Transient)
	TObjectPtr<UBoxComponent> SiegeAssaultDeckCollision;

	TWeakObjectPtr<UMaterialInterface> LastSelectionOutlineSourceMat;
	TWeakObjectPtr<UMaterialInterface> LastRangeRingSourceMat;
	TWeakObjectPtr<UMaterialInterface> LastSelectionOverlaySourceMat;
	TArray<FIFWorldCollisionBox> CachedWorldBoxes;
	TArray<FIFWorldConnector> CachedWorldConnectors;

	TWeakObjectPtr<AIFTerritory> OwningTerritory;
	TWeakObjectPtr<AIFStructure> HostStructure;
	TArray<TWeakObjectPtr<AIFStructure>> DependentAttachedStructures;
	TWeakObjectPtr<AActor> LastDamageInstigator;
	TSharedPtr<FStreamableHandle> StructureAssetsLoadHandle;
	FTimerHandle RepairTimerHandle;

	void TickRepairStep();
	void PruneActiveWorkers() const;
	void ScheduleStartingWorkersIfNeeded();
	void SpawnStartingWorkersForKeep();
	bool HasStandingFriendlyKeep() const;

	mutable TArray<TWeakObjectPtr<AActor>> ActiveWorkers;
	FTimerHandle StartingWorkersTimerHandle;
	bool bStartingWorkersSpawned = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Structure|State", meta = (AllowPrivateAccess = "true"))
	EIFStructureState StructureState = EIFStructureState::Active;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Structure|Destruction", meta = (AllowPrivateAccess = "true"))
	EIFWallRuinType WallRuinType = EIFWallRuinType::Isolated;

	float RepairElapsedSeconds = 0.f;
	float RepairHealRatePerSec = 0.f;
	float ConstructionDurationSeconds = 0.f;
	float ConstructionElapsedSeconds = 0.f;
	float ConstructionBaseVisualZ = 0.f;
	bool bConstructionVisualCaptured = false;
	bool bIsRepairing = false;
	bool bInitializedFromSpawn = false;
	bool bFootprintConfigured = false;
	bool bFriendlySelected = false;
	bool bHostileRingHighlighted = false;
	bool bReceivedCombatDamage = false;
	bool bIsBreachedRubble = false;
	bool bSiegeTowerAssaultDocked = false;
};
