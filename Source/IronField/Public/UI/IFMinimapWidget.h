#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameState.h"
#include "IFMinimapWidget.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFGameState;
class AIFPlayerController;
class AIFSiegeEngine;
class AIFStructure;
class AIFTerritory;
class UBorder;
class UButton;
class UTextBlock;
class UTexture2D;
class UIFCombatantRegistrySubsystem;
class UIFTacticalCommandComponent;
class UIFTerritoryBarWidget;
class UIFUIStyleDataAsset;
class UVerticalBox;

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFMinimapAttackAlert
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "IronField|UI|Minimap")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|UI|Minimap")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|UI|Minimap")
	bool bIsCritical = false;

	double LastRefreshedRealTime = 0.0;
};

/**
 * Interactive 2D tactical map surface painted via Slate.
 * Left-click or drag pans the tactical camera to the clicked world position;
 * right-click issues a formation move order to selected units while in Tactical Mode.
 */
UCLASS()
class IRONFIELD_API UIFMinimapCanvasWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStyleAsset(const UIFUIStyleDataAsset* InStyle) { CachedStyle = InStyle; }
	void SetActiveAlerts(const TArray<FIFMinimapAttackAlert>& InAlerts);
	void RefreshMapSnapshot();

	/** Converts a world XY position to normalized [0..1] minimap UV (+X right, +Y up). */
	FVector2D WorldToMinimapUV(const FVector& WorldLocation) const;

	/** Converts a normalized [0..1] minimap UV back to world XY (Z=0). */
	FVector MinimapUVToWorld(const FVector2D& UV) const;

	void GetArenaBoundsXY(FVector2D& OutMin, FVector2D& OutMax) const
	{
		OutMin = ArenaBoundsMin;
		OutMax = ArenaBoundsMax;
	}

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void SynchronizeProperties() override;
	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Minimap")
	TObjectPtr<UTexture2D> MapBackgroundTexture;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI|Minimap", meta = (ClampMin = "0.05", ClampMax = "0.5"))
	float SnapshotIntervalSeconds = 0.10f;

private:
	struct FTerritoryDrawItem
	{
		FVector2D MinUV = FVector2D::ZeroVector;
		FVector2D MaxUV = FVector2D::ZeroVector;
		FVector2D FlagUV = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		bool bContested = false;
	};

	struct FBlipDrawItem
	{
		FVector2D UV = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		float HalfSize = 2.f;
		bool bIsKeep = false;
		bool bIsHero = false;
		bool bIsSiege = false;
		bool bIsWorker = false;
	};

	void RefreshBackgroundBrush();
	static void ClipPolygonToRect(TArray<FVector2D>& Poly, const FVector2D& RectMin, const FVector2D& RectMax);
	void ResolveArenaBounds();
	void FocusCameraFromGeometry(const FGeometry& Geometry, const FVector2D& ScreenSpacePos, bool bSnapImmediate);
	FVector2D ScreenPosToClampedUV(const FGeometry& Geometry, const FVector2D& ScreenSpacePos) const;
	UIFTacticalCommandComponent* GetTacticalComponent() const;
	FLinearColor ResolveTeamColor(uint8 TeamId) const;
	void ReturnFocusToViewport() const;

	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	FSlateBrush MapBackgroundBrush;
	FTimerHandle RefreshTimerHandle;

	FVector2D ArenaBoundsMin = FVector2D(-11200.f, -9000.f);
	FVector2D ArenaBoundsMax = FVector2D(11200.f, 12200.f);
	bool bHasBounds = false;

	TArray<FTerritoryDrawItem> CachedTerritories;
	TArray<FBlipDrawItem> CachedStructures;
	TArray<FBlipDrawItem> CachedUnits;
	TArray<FIFMinimapAttackAlert> CachedAlerts;

	bool bHasHeroBlip = false;
	FVector2D HeroUV = FVector2D(0.5f, 0.5f);
	float HeroYawDeg = 0.f;

	bool bCameraViewportActive = false;
	FVector2D CameraCenterUV = FVector2D(0.5f, 0.5f);
	FVector2D CameraHalfExtentUV = FVector2D(0.10f, 0.08f);
	float CameraYawDeg = 0.f;

	bool bIsDraggingCamera = false;
};

/**
 * Compact clickable attack-alert row hosted above the minimap.
 */
UCLASS()
class IRONFIELD_API UIFMinimapAlertRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	DECLARE_DELEGATE_OneParam(FOnAlertRowClicked, int32 /*AlertIndex*/);

	void Configure(int32 InAlertIndex, const FText& InLabel, bool bIsCritical, const UIFUIStyleDataAsset* Style);

	FOnAlertRowClicked OnAlertRowClicked;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION()
	void HandleClicked();

	UPROPERTY(Transient)
	TObjectPtr<UButton> ClickButton;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> FrameBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AlertText;

	int32 AlertIndex = INDEX_NONE;
	bool bInitializedTree = false;
};

/**
 * Interactive RTS minimap panel combining:
 * 1) Clickable attack alerts stacked above the frame (clicking jumps camera to the attack),
 * 2) Merged Territory Owned proportional bar (WBP_TerritoryBar + concise X/Y counter), and
 * 3) Interactive Slate-drawn tactical map canvas (UIFMinimapCanvasWidget).
 */
UCLASS()
class IRONFIELD_API UIFMinimapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Minimap")
	void PushAttackAlert(const FVector& WorldLocation, const FText& Label, bool bCritical);

	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Minimap")
	bool ClickAttackAlert(int32 AlertIndex);

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Minimap")
	int32 GetActiveAlertCount() const { return ActiveAlerts.Num(); }

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Minimap")
	const TArray<FIFMinimapAttackAlert>& GetActiveAlerts() const { return ActiveAlerts; }

	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Minimap")
	void ClearAllAlerts();

	UIFMinimapCanvasWidget* GetMinimapCanvas() const { return MinimapCanvas; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Minimap")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	/** Optional Designer container for stacking clickable attack alert buttons above the minimap. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> AlertContainer;

	/** Optional Designer outer border framing the minimap + merged Territory Owned bar. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> MinimapFrameBorder;

	/** Optional Designer text showing "TERRITORY" on the merged bar header. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TerritoryHeaderLabel;

	/** Optional Designer text showing player owned / total territories (e.g. "2 / 6"). */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TerritoryCountText;

	/** Merged Territory Owned bar (WBP_TerritoryBar) embedded directly inside the minimap panel. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFTerritoryBarWidget> TerritoryBarWidget;

	/** Interactive map canvas handling rendering, click/drag camera focus, and RMB move orders. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFMinimapCanvasWidget> MinimapCanvas;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI|Minimap|Alerts", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MaxVisibleAlerts = 3;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI|Minimap|Alerts", meta = (ClampMin = "2.0", ClampMax = "30.0"))
	float AlertLifetimeSeconds = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI|Minimap|Alerts", meta = (ClampMin = "200.0"))
	float AlertMergeRadiusCm = 1600.f;

private:
	void BindWorldEvents();
	void EnsureTerritoriesBound();
	void UnbindWorldEvents();
	void PruneExpiredAlerts();
	void RefreshAlertUI();
	void HandleAlertRowClicked(int32 AlertIndex);
	void UpdateTerritoryCountHeader(const FIFTerritoryStandingsSnapshot& Snapshot);
	uint8 ResolveLocalPlayerTeamId() const;
	FText FormatLocationSuffix(const FVector& WorldLocation) const;
	UIFMinimapAlertRowWidget* AcquireAlertRow(int32 Index);

	void HandleStructureDamaged(AIFStructure* Structure, AActor* InstigatorActor, float DamageAmount);
	void HandleCharacterDamaged(AIFBaseCharacter* Character, AActor* InstigatorActor, float DamageAmount);
	void HandleSiegeDamaged(AIFSiegeEngine* SiegeEngine, AActor* InstigatorActor, float DamageAmount);

	UFUNCTION()
	void HandleTerritoryStandingsChanged(FIFTerritoryStandingsSnapshot Snapshot);

	UFUNCTION()
	void HandleTerritoryCaptureProgressChanged(AIFTerritory* Territory, EIFTerritoryCaptureState State, uint8 CapturingTeamId, float Progress);

	TWeakObjectPtr<AIFGameState> BoundGameState;
	TWeakObjectPtr<UIFCombatantRegistrySubsystem> BoundRegistry;
	TArray<TWeakObjectPtr<AIFTerritory>> BoundTerritories;

	FDelegateHandle StructureDamagedHandle;
	FDelegateHandle CharacterDamagedHandle;
	FDelegateHandle SiegeDamagedHandle;
	FTimerHandle AlertPruneTimerHandle;

	TArray<FIFMinimapAttackAlert> ActiveAlerts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFMinimapAlertRowWidget>> PooledAlertRows;
};
