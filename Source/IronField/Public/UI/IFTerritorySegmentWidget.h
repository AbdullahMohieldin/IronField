#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFTerritorySegmentWidget.generated.h"

class UImage;
class UTexture2D;
class UWidgetAnimation;

/**
 * Pooled proportional segment of the territory bar (WBP_TerritorySegment). Tint and emblem
 * are pushed in by UIFTerritoryBarWidget; the gain-pulse animation is Designer-authored.
 */
UCLASS()
class IRONFIELD_API UIFTerritorySegmentWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Territory")
	void SetSegmentData(uint8 TeamId, float FillFraction, const FLinearColor& FillTintColor, const FLinearColor& EmblemTintColor, UTexture2D* EmblemTexture, bool bEliminated);

	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Territory")
	void PlayGainPulse();

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Territory")
	uint8 GetTeamId() const { return CurrentTeamId; }

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Territory")
	bool IsEliminated() const { return bSegmentEliminated; }

protected:
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> FillImage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> EmblemImage;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> GainPulseAnimation;

private:
	uint8 CurrentTeamId = 0;
	float CurrentFillFraction = 0.f;
	bool bSegmentEliminated = false;
};
