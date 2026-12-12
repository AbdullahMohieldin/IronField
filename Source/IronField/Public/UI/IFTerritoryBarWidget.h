#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameState.h"
#include "IFTerritoryBarWidget.generated.h"

class AIFGameState;
class UHorizontalBox;
class UWidget;
class UIFTerritorySegmentWidget;

/**
 * Frameless numberless proportional territory bar (WBP_TerritoryBar). Pools
 * WBP_TerritorySegment children across N active factions (from DA_FactionRegistry via
 * AIFGameState) plus Neutral, tinted by registry accent with the faction's actual
 * WarBanner emblem. Zero tick; driven by OnTerritoryStandingsChanged.
 */
UCLASS()
class IRONFIELD_API UIFTerritoryBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Territory")
	void RefreshFromGameState();

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Territory")
	FIFTerritoryStandingsSnapshot GetLastSnapshot() const { return LastSnapshot; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Territory")
	TSubclassOf<UIFTerritorySegmentWidget> SegmentWidgetClass;

	/** Fill weight kept by an eliminated faction that previously held land, so its dimmed emblem stays visible. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Territory", meta = (ClampMin = "0.0", ClampMax = "0.25"))
	float EliminatedSegmentMinFraction = 0.04f;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UHorizontalBox> SegmentContainer;

	/** Hover surface receiving the standings-count tooltip; falls back to this widget when unbound. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> TerritoryBarRoot;

private:
	UFUNCTION()
	void HandleTerritoryStandingsChanged(FIFTerritoryStandingsSnapshot Snapshot);

	void ApplySnapshot(const FIFTerritoryStandingsSnapshot& Snapshot);
	void BindGameState();
	UIFTerritorySegmentWidget* AcquireSegment(int32 Index);
	void RefreshTooltip(const FIFTerritoryStandingsSnapshot& Snapshot);

	TWeakObjectPtr<AIFGameState> BoundGameState;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFTerritorySegmentWidget>> PooledSegments;

	TMap<uint8, int32> LastCountsByTeam;
	TSet<uint8> TeamsEverOwned;
	FIFTerritoryStandingsSnapshot LastSnapshot;
};
