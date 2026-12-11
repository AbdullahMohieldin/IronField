#include "IFDockButton.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ButtonSlot.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"

UIFDockButton* UIFDockButton::Create(UWidgetTree& Tree, FName Name, const FText& Label, FSimpleDelegate Action)
{
	UIFDockButton* const Button = Tree.ConstructWidget<UIFDockButton>(StaticClass(),
		MakeUniqueObjectName(&Tree, StaticClass(), Name));
	Button->InitIsFocusable(false);
	Button->LabelWidget = Tree.ConstructWidget<UTextBlock>();
	Button->LabelWidget->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11));
	Button->LabelWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	Button->LabelWidget->SetText(Label);
	if (UButtonSlot* const ButtonSlot = Cast<UButtonSlot>(Button->AddChild(Button->LabelWidget)))
	{
		ButtonSlot->SetPadding(FMargin(8.f, 3.f));
	}
	Button->ClickAction = MoveTemp(Action);
	Button->OnClicked.AddDynamic(Button, &UIFDockButton::HandleClick);
	return Button;
}

void UIFDockButton::HandleClick()
{
	ClickAction.ExecuteIfBound();
}
