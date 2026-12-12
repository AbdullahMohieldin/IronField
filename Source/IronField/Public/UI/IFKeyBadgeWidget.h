#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFKeyBadgeWidget.generated.h"

class UInputAction;
class UTextBlock;
class UEnhancedInputLocalPlayerSubsystem;

/**
 * Reusable live Enhanced Input keycap (WBP_KeyBadge). Zero tick: resolves the bound key
 * on construct and refreshes on ControlMappingsRebuilt. Falls back to the Designer-authored
 * default text when no local player/subsystem is available (editor preview).
 */
UCLASS()
class IRONFIELD_API UIFKeyBadgeWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Input")
	void RefreshKeyText();

	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Input")
	void SetInputAction(UInputAction* InAction);

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Input")
	UInputAction* GetInputAction() const { return InputAction; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Input")
	TObjectPtr<UInputAction> InputAction;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> KeyText;

private:
	UFUNCTION()
	void HandleControlMappingsRebuilt();

	UEnhancedInputLocalPlayerSubsystem* ResolveSubsystem() const;
	void BindSubsystemDelegate();

	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> BoundSubsystem;
};
