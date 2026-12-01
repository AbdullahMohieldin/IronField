#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSquadCommandBarWidget.generated.h"

class UBorder;
class UButton;
class UTextBlock;
class UIFUIStyleDataAsset;

DECLARE_DELEGATE_OneParam(FOnIFFormationRequested, EIFTacticalFormationType);
DECLARE_DELEGATE(FOnIFOpenBuildPaletteRequested);

/**
 * Dock Index 1: Squad count emblem + 3 formation selectors (with verified [1]/[2]/[3] keycaps)
 * + a click-only "Build" toggle button (no fake [B] badge) to jump to the Build Palette.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFSquadCommandBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStyleAsset(const UIFUIStyleDataAsset* InStyle);
	void SetSelectedSoldierCount(int32 Count);
	void SetActiveFormation(EIFTacticalFormationType ActiveType);

	FOnIFFormationRequested OnFormationRequested;
	FOnIFOpenBuildPaletteRequested OnBuildPaletteRequested;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SquadCountText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> LineFormationButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SquareFormationButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CircleFormationButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> LineFormationOutline;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> SquareFormationOutline;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> CircleFormationOutline;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LineFormationLabel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SquareFormationLabel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CircleFormationLabel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> OpenBuildButton;

private:
	UFUNCTION()
	void HandleLineClicked();

	UFUNCTION()
	void HandleSquareClicked();

	UFUNCTION()
	void HandleCircleClicked();

	UFUNCTION()
	void HandleOpenBuildClicked();

	void ReturnFocusToViewport() const;

	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	EIFTacticalFormationType CurrentFormation = EIFTacticalFormationType::Line;
};
