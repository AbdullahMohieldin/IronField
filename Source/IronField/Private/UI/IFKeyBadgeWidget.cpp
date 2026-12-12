#include "UI/IFKeyBadgeWidget.h"

#include "Components/TextBlock.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "InputCoreTypes.h"

void UIFKeyBadgeWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BindSubsystemDelegate();
	RefreshKeyText();
}

void UIFKeyBadgeWidget::NativeDestruct()
{
	if (UEnhancedInputLocalPlayerSubsystem* const Subsystem = BoundSubsystem.Get())
	{
		Subsystem->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &UIFKeyBadgeWidget::HandleControlMappingsRebuilt);
	}
	BoundSubsystem.Reset();
	Super::NativeDestruct();
}

void UIFKeyBadgeWidget::SetInputAction(UInputAction* InAction)
{
	InputAction = InAction;
	RefreshKeyText();
}

UEnhancedInputLocalPlayerSubsystem* UIFKeyBadgeWidget::ResolveSubsystem() const
{
	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	return IsValid(LocalPlayer) ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
}

void UIFKeyBadgeWidget::BindSubsystemDelegate()
{
	UEnhancedInputLocalPlayerSubsystem* const Subsystem = ResolveSubsystem();
	if (!IsValid(Subsystem))
	{
		return;
	}
	BoundSubsystem = Subsystem;
	Subsystem->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &UIFKeyBadgeWidget::HandleControlMappingsRebuilt);
}

void UIFKeyBadgeWidget::HandleControlMappingsRebuilt()
{
	RefreshKeyText();
}

void UIFKeyBadgeWidget::RefreshKeyText()
{
	if (!IsValid(KeyText) || !IsValid(InputAction))
	{
		return;
	}

	UEnhancedInputLocalPlayerSubsystem* const Subsystem = BoundSubsystem.Get();
	if (!IsValid(Subsystem))
	{
		BindSubsystemDelegate();
	}

	const TArray<FKey> Keys = IsValid(BoundSubsystem.Get())
		? BoundSubsystem->QueryKeysMappedToAction(InputAction)
		: TArray<FKey>();
	if (Keys.IsEmpty())
	{
		KeyText->SetText(FText::GetEmpty());
		return;
	}

	FString DisplayText = Keys[0].GetDisplayName(false).ToString();
	DisplayText.ToUpperInline();
	KeyText->SetText(FText::FromString(DisplayText));
}
