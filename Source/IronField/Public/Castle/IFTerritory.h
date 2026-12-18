#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Actor.h"
#include "UObject/SoftObjectPtr.h"
#include "IFTerritory.generated.h"

class AIFBaseCharacter;
class AIFStructure;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;
class USceneComponent;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;
struct FStreamableHandle;

/**
 * Square battlefield Territory zone supporting free structure placement,
 * Zero-Idle-Tick Peaceful Flag Capture (Method A — preserves structures),
 * and Violent Keep Destruction (Method B — scorched-earth collapse).
 */
UCLASS()
class IRONFIELD_API AIFTerritory : public AActor, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AIFTerritory();

	UPROPERTY(BlueprintAssignable, Category = "IronField|Territory|Events")
	FOnTerritoryOwnershipChanged OnTerritoryOwnershipChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Territory|Events")
	FOnTerritoryCaptureProgressChanged OnCaptureProgressChanged;

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	FVector2D GetTerritoryHalfExtent() const { return TerritoryHalfExtent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	bool ContainsPoint2D(const FVector& WorldLocation) const;

	// Exact 4-corner oriented box check in territory local space.
	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	bool ContainsOrientedBox2D(const FVector& WorldCenter, const FVector2D& HalfExtents, float YawDegrees) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	FVector GetFlagWorldLocation() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	float GetFlagCaptureRadius() const { return FlagCaptureRadius; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	USphereComponent* GetFlagCaptureZone() const { return FlagCaptureZone; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	FTransform GetHeroRespawnTransform() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	bool HasActiveKeep() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	AIFStructure* GetActiveKeep() const { return ActiveKeep.Get(); }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	float GetCaptureProgress() const { return CaptureProgress; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	EIFTerritoryCaptureState GetCaptureState() const { return CaptureState; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory")
	bool IsInitiallyNeutralTerritory() const { return InitialTeamID.GetId() == IFTeamIds::Neutral; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory|Identity")
	FText GetTerritoryName() const { return TerritoryName; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory|Identity")
	bool IsHomeSpawnCandidate() const { return bIsHomeSpawnCandidate; }

	UFUNCTION(BlueprintPure, Category = "IronField|Territory|Visuals")
	bool ShouldShowSquareBorderBars() const { return bShowSquareBorderBars; }

	// Assigns initial match-start team ownership (updates InitialTeamID so home bases are not treated as initially neutral).
	void AssignMatchStartOwner(FGenericTeamId NewTeamID);

	/** Returns true when CheckTeamId currently has an alive Hero or unit standing inside this territory. */
	bool HasFriendlyBuildPresence(FGenericTeamId CheckTeamId, const AActor* OptionalExplicitHero = nullptr) const;

	// Idempotent structure registration (safe regardless of BeginPlay order).
	void RegisterStructure(AIFStructure* Structure);
	void UnregisterStructure(AIFStructure* Structure);

	void GetOwnedStructures(TArray<AIFStructure*>& OutStructures) const;

	// Transfers territory ownership; bPreserveStructures=true flips all surviving buildings (Method A).
	void SetTerritoryOwner(FGenericTeamId NewTeamID, bool bPreserveStructures);

	// IGenericTeamAgentInterface
	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override;
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamID; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<USceneComponent> TerritoryRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> BorderNorth;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> BorderSouth;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> BorderEast;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> BorderWest;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<USphereComponent> FlagCaptureZone;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> FlagPoleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> FlagBannerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Components")
	TObjectPtr<UStaticMeshComponent> FlagZoneRingMesh;

	/** Display name for this territory landmark (e.g., Ironcrest Plateau, Sunken Hollow). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Identity")
	FText TerritoryName;

	/** When true, AIFGameMode can randomly assign a faction Home spawn to this territory on match start. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Identity")
	bool bIsHomeSpawnCandidate = false;

	/** When false, hides the rigid square perimeter border bars so territories read as natural landmarks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Visuals")
	bool bShowSquareBorderBars = true;

	/** Half-width and half-length of this square territory zone from its center (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Layout", meta = (DisplayName = "Territory Half-Extent (cm)"))
	FVector2D TerritoryHalfExtent = FVector2D(1500.f, 1500.f);

	/** Visual thickness of the glowing perimeter border bars around the territory edge (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Territory|Layout", meta = (ClampMin = "10.0", DisplayName = "Border Thickness (cm)"))
	float BorderThickness = 28.f;

	/** Local offset of the capture flag pole and capture ring relative to territory center (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Layout", meta = (DisplayName = "Flag Local Offset (cm)"))
	FVector FlagLocalOffset = FVector(0.f, 0.f, 0.f);

	/** Local offset where the owning team's Hero or Commander respawns when this territory has an active Keep (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Territory|Layout", meta = (DisplayName = "Hero Respawn Offset (cm)"))
	FVector HeroRespawnLocalOffset = FVector(-400.f, 0.f, 105.f);

	/** Starting owner team ID (0 = Team A / Dawn, 1 = Team B / Dusk, 255 = Neutral). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Team")
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::Neutral);

	/** Radius around the flag pole within which characters contest or capture this territory (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Capture", meta = (ClampMin = "100.0", DisplayName = "Flag Capture Radius (cm)"))
	float FlagCaptureRadius = 220.f;

	/** Time required for an uncontested attacker to peacefully capture the flag from 0% to 100% (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Capture", meta = (ClampMin = "1.0", DisplayName = "Capture Duration (s)"))
	float FlagCaptureDurationSeconds = 12.f;

	/** Progress lost per second when no attackers remain inside the capture ring (fraction/s, e.g., 0.15 = 15%/s). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Capture", meta = (ClampMin = "0.05", DisplayName = "Decay Rate (%/s)"))
	float FlagDecayRatePerSecond = 0.15f;

	/** Timer update interval while capture progress is actively changing (seconds). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Territory|Capture", meta = (ClampMin = "0.02", DisplayName = "Capture Tick Interval (s)"))
	float CaptureTickIntervalSeconds = 0.05f;

	/** Radial capture ring material driving CaptureProgress, BaseRingColor, FillRingColor, and IsContested. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Territory|Visuals")
	TSoftObjectPtr<UMaterialInterface> FlagCaptureRingMaterial;

	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Territory|Visuals")
	FLinearColor FallbackRingColor = FLinearColor(0.75f, 0.78f, 0.82f, 1.0f);

private:
	UFUNCTION()
	void HandleFlagZoneBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleFlagZoneEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	UFUNCTION()
	void HandleRegisteredStructureDestroyed(AIFStructure* DestroyedStructure, AActor* KillerActor);

	void StartCaptureTimer();
	void StopCaptureTimer();
	void TickFlagCapture();
	void SetCaptureState(EIFTerritoryCaptureState NewState);
	void UpdatePerimeterGeometry();
	void ApplyFactionVisuals();
	void EnsureFlagRingMID();
	void UpdateFlagRingMaterial();
	FLinearColor GetTeamRingColor(FGenericTeamId InTeamID) const;
	void RequestTerritoryAssets();
	void HandleTerritoryAssetsLoaded();
	void DiscoverPrePlacedStructures();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlagRingMID;

	TArray<TWeakObjectPtr<AIFStructure>> OwnedStructures;
	TWeakObjectPtr<AIFStructure> ActiveKeep;
	TSet<TWeakObjectPtr<AIFBaseCharacter>> OverlappingCharacters;
	TSharedPtr<FStreamableHandle> TerritoryAssetsLoadHandle;

	FTimerHandle CaptureTimerHandle;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Territory|Capture", meta = (AllowPrivateAccess = "true"))
	float CaptureProgress = 0.f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Territory|Capture", meta = (AllowPrivateAccess = "true"))
	EIFTerritoryCaptureState CaptureState = EIFTerritoryCaptureState::Idle;

	FGenericTeamId CapturingTeamID = FGenericTeamId(IFTeamIds::Neutral);
	FGenericTeamId InitialTeamID = FGenericTeamId(IFTeamIds::Neutral);
	bool bIsCollapsingTerritory = false;
};
