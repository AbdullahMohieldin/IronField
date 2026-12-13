#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyTypes.h"
#include "IFBuildPaletteWidget.generated.h"

class UBorder;
class UIFBuildCardWidget;
class UIFStructureDataAsset;
class UIFUIStyleDataAsset;
class UTextBlock;
class UUniformGridPanel;

DECLARE_DELEGATE_OneParam(FOnIFBuildPaletteStructureSelected, UIFStructureDataAsset*);

/**
 * Dock Index 0: compact bottom-left build shelf.
 * Designers author a 4-column UUniformGridPanel (Row 1: Keep / Wall / Bastion / Gate,
 * Row 2: Guard Tower / Barracks / Supply Bay / Extractor). Cards are instantiated once per
 * buildable-list change and reuse pooled instances so Tab toggles never rebuild the shelf.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFBuildPaletteWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void PopulateFromBuildables(
		const TArray<TObjectPtr<UIFStructureDataAsset>>& Buildables,
		const UIFUIStyleDataAsset* StyleAsset);

	void UpdateActiveStructure(bool bIsPlacementActive, const UIFStructureDataAsset* ActiveData);

	/** Re-evaluates card affordability against the player's current balances. */
	void RefreshAffordability();

	/** Shows the placement verdict pill above the shelf (valid snap / invalid reason). */
	void ShowPlacementVerdict(const FText& VerdictText, bool bIsValidPlacement);

	void HidePlacementVerdict();

	FOnIFBuildPaletteStructureSelected OnStructureSelected;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TSubclassOf<UIFBuildCardWidget> BuildCardClass;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> PaletteFrameBorder;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UUniformGridPanel> CardsGrid;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> VerdictPillBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> VerdictPillOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> VerdictPillText;

private:
	void HandleCardClicked(UIFStructureDataAsset* StructureData);
	bool DoesOrderedListMatch(const TArray<TObjectPtr<UIFStructureDataAsset>>& Ordered) const;

	/** Canonical shelf order so the grid rows match the documented layout regardless of asset order. */
	static int32 GetDockOrderRank(EIFStructureType StructureType);

	FIFResourceBundle ResolveCardPreviewCost(const UIFStructureDataAsset* Data) const;
	void ApplyShelfVisuals();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFBuildCardWidget>> SpawnedCards;

	TArray<TWeakObjectPtr<UIFStructureDataAsset>> PopulatedAssets;
	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
};
