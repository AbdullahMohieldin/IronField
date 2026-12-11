#pragma once

#include "Components/Button.h"
#include "IFDockButton.generated.h"

class UTextBlock;
class UWidgetTree;

/** A compact dock button with an action bound to the entry it represents. */
UCLASS()
class UIFDockButton : public UButton
{
	GENERATED_BODY()

public:
	static UIFDockButton* Create(UWidgetTree& Tree, FName Name, const FText& Label, FSimpleDelegate Action);

private:
	UFUNCTION()
	void HandleClick();

	UPROPERTY()
	TObjectPtr<UTextBlock> LabelWidget;

	FSimpleDelegate ClickAction;
};
