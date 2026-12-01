#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFBuildPaletteWidget.generated.h"

class UHorizontalBox;
class UIFBuildCardWidget;
class UIFStructureDataAsset;
class UIFUIStyleDataAsset;

DECLARE_DELEGATE_OneParam(FOnIFBuildPaletteStructureSelected, UIFStructureDataAsset*);

/**
 * Dock Index 0: Horizontal palette of uniform 76x72 Designer-authored build cards.
 * Guards against redundant rebuilds so cards are instantiated once per buildable list change.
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

	FOnIFBuildPaletteStructureSelected OnStructureSelected;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TSubclassOf<UIFBuildCardWidget> BuildCardClass;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> CardsRow;

private:
	void HandleCardClicked(UIFStructureDataAsset* StructureData);
	bool DoesPopulatedListMatch(const TArray<TObjectPtr<UIFStructureDataAsset>>& Buildables) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFBuildCardWidget>> SpawnedCards;

	TArray<TWeakObjectPtr<UIFStructureDataAsset>> PopulatedAssets;
};
