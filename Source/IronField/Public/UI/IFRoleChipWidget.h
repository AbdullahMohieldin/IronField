#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFRoleChipWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;
class UIFTacticalCommandComponent;
class UIFUIStyleDataAsset;
enum class EIFUnitRole : uint8;

DECLARE_DELEGATE_OneParam(FOnIFRoleChipSelected, EIFUnitRole);

/**
 * Pooled squad role chip (WBP_RoleChip) replacing the old generated dock strip.
 * Shows the role glyph, label, and selected count; clicking narrows the selection to that role.
 * Click-only (IsFocusable=false) so it never steals WASD/Tab focus in Tactical Command Mode.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFRoleChipWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetupChip(EIFUnitRole InRole, const UIFUIStyleDataAsset* InStyle);
	void SetCount(int32 InCount);
	void SetChipActive(bool bInActive);

	EIFUnitRole GetRole() const { return Role; }

	FOnIFRoleChipSelected OnRoleSelected;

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
	TObjectPtr<UImage> RoleIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RoleLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CountText;

private:
	UFUNCTION()
	void HandleClicked();

	void RefreshVisuals();

	EIFUnitRole Role = static_cast<EIFUnitRole>(0);
	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	int32 Count = 0;
	bool bIsActive = false;
};
