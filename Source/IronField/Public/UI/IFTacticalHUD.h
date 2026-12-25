#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "IFTacticalHUD.generated.h"

/**
 * Lightweight HUD holding marquee visual defaults for Tactical Command Mode.
 * Marquee selection is painted in Slate via UIFTacticalHUDWidget::NativePaint;
 * formation facing indicators are 3D ground decals (MI_IF_SlotPreview).
 */
UCLASS()
class IRONFIELD_API AIFTacticalHUD : public AHUD
{
	GENERATED_BODY()

public:
	const FLinearColor& GetMarqueeFillColor() const { return MarqueeFillColor; }
	const FLinearColor& GetMarqueeBorderColor() const { return MarqueeBorderColor; }
	float GetMarqueeBorderThickness() const { return MarqueeBorderThickness; }

	virtual void DrawHUD() override;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD")
	FLinearColor MarqueeFillColor = FLinearColor(0.10f, 0.72f, 1.0f, 0.22f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD")
	FLinearColor MarqueeBorderColor = FLinearColor(0.28f, 0.88f, 1.0f, 0.95f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD", meta = (ClampMin = "0.5"))
	float MarqueeBorderThickness = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD")
	FLinearColor FormationFacingArrowColor = FLinearColor(0.30f, 0.78f, 1.f, 0.40f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD", meta = (ClampMin = "0.5"))
	float FormationFacingArrowThickness = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD", meta = (ClampMin = "10.0"))
	float FormationFacingArrowWorldLength = 54.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|HUD", meta = (ClampMin = "2.0"))
	float FormationFacingChevronScreenSize = 6.f;
};
