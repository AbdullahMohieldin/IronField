#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyTypes.h"
#include "IFBuildPaletteWidget.generated.h"

class UBorder;
class UButton;
class UIFBuildCardWidget;
class UIFStructureDataAsset;
class UIFUIStyleDataAsset;
class UTextBlock;
class UUniformGridPanel;

UENUM(BlueprintType)
enum class EIFBuildCategory : uint8
{
	Defense,
	Economy,
	Siege
};

DECLARE_DELEGATE_OneParam(FOnIFBuildPaletteStructureSelected, UIFStructureDataAsset*);

/**
 * Dock Index 0: compact single-row bottom-left build shelf with 3 category tabs
 * (Defense: Keep/Wall/Bastion/Gate/Tower/Stairs; Economy: Barracks/Gold Mine/Extractor/Farm;
 * Siege: Battering Ram). Keeps existing BindWidget slots intact for WBP_BuildPalette.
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

	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void SetActiveCategory(EIFBuildCategory Category);

	/** Re-evaluates card affordability against the player's current balances. */
	void RefreshAffordability();

	/** Shows the placement verdict pill above the shelf (valid snap / invalid reason). */
	void ShowPlacementVerdict(const FText& VerdictText, bool bIsValidPlacement);

	void HidePlacementVerdict();

	FOnIFBuildPaletteStructureSelected OnStructureSelected;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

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

	// Designer-authored category tabs in WBP_BuildPalette.
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DefenseTabButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DefenseTabFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DefenseTabLabel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> EconomyTabButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> EconomyTabFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> EconomyTabLabel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SiegeTabButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> SiegeTabFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SiegeTabLabel;

private:
	UFUNCTION()
	void HandleDefenseTabClicked();

	UFUNCTION()
	void HandleEconomyTabClicked();

	UFUNCTION()
	void HandleSiegeTabClicked();

	void HandleCardClicked(UIFStructureDataAsset* StructureData);
	bool DoesOrderedListMatch(const TArray<TObjectPtr<UIFStructureDataAsset>>& Ordered) const;

	void RebuildVisibleCategoryRow();
	void RefreshCategoryTabVisuals() const;
	static EIFBuildCategory GetStructureCategory(EIFStructureType StructureType);

	/** Canonical shelf order within each category tab. */
	static int32 GetDockOrderRank(EIFStructureType StructureType);

	FIFResourceBundle ResolveCardPreviewCost(const UIFStructureDataAsset* Data) const;
	void ApplyShelfVisuals();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFBuildCardWidget>> SpawnedCards;

	TArray<TWeakObjectPtr<UIFStructureDataAsset>> PopulatedAssets;
	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	EIFBuildCategory ActiveCategory = EIFBuildCategory::Defense;
};
