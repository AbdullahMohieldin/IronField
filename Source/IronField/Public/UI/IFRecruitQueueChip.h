#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFRecruitQueueChip.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;
class UTexture2D;
class UIFUIStyleDataAsset;

DECLARE_DELEGATE_OneParam(FOnIFRecruitQueueChipCancel, int32);

/**
 * Pooled queued-recruit chip (WBP_RecruitQueueChip): role icon + unit name + cancel glyph.
 * Clicking the chip cancels that queued unit for a full refund. Click-only (IsFocusable=false).
 */
UCLASS(Abstract)
class IRONFIELD_API UIFRecruitQueueChip : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetupChip(int32 InEntryId, const FText& UnitName, UTexture2D* IconTexture, const UIFUIStyleDataAsset* InStyle);

	FOnIFRecruitQueueChipCancel OnChipCancel;

	int32 GetEntryId() const { return EntryId; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> ChipButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ChipFrameBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ChipOutlineBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> UnitIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> UnitLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CancelText;

private:
	UFUNCTION()
	void HandleClicked();

	void RefreshVisuals();

	int32 EntryId = 0;
	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
};
