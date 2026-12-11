#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

class AIFUnitCharacter;
class AIFStructure;
class APawn;
class APlayerController;
class UWorld;

/**
 * Value-type tactical selection and marquee state owned by UIFTacticalCommandComponent.
 * Stores only TWeakObjectPtr and value types; delegate binding/unbinding is routed through callbacks.
 */
struct IRONFIELD_API FIFTacticalSelectionState
{
	bool ClearSelection(TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);

	void ReplaceSelection(
		const TArray<AIFUnitCharacter*>& NewUnits,
		bool bShowRingsNow,
		TFunctionRef<void(AIFUnitCharacter*)> BindDeath,
		TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);

	bool AddToSelection(
		const TArray<AIFUnitCharacter*>& UnitsToAdd,
		bool bShowRingsNow,
		TFunctionRef<void(AIFUnitCharacter*)> BindDeath);

	bool ToggleUnitInSelection(
		AIFUnitCharacter* Unit,
		bool bShowRingsNow,
		TFunctionRef<void(AIFUnitCharacter*)> BindDeath,
		TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);

	bool HandleSelectedUnitDied(
		AIFUnitCharacter* DeadUnit,
		TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);

	bool PruneInvalidUnits(TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);

	void SetSelectedUnitRingsVisible(bool bVisible);

	int32 GetSelectedUnitCount() const;
	bool IsSelectionEmpty() const { return SelectedUnits.IsEmpty(); }
	const TArray<TWeakObjectPtr<AIFUnitCharacter>>& GetSelectedUnits() const { return SelectedUnits; }

	FVector GatherAliveSelectedSquad(TArray<AIFUnitCharacter*>& OutSquad) const;

	static void GatherUnitsInMarqueeBox(
		UWorld* World,
		const APlayerController* PC,
		const APawn* PlayerPawn,
		const FVector2D& StartPos,
		const FVector2D& EndPos,
		TArray<AIFUnitCharacter*>& OutUnits);

	void SetHighlightedHostileTarget(
		AIFUnitCharacter* HostileUnit,
		TFunctionRef<void(AIFUnitCharacter*)> BindDeath,
		TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);

	void ClearHighlightedHostileTarget(TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath);
	AIFUnitCharacter* GetHighlightedHostileTarget() const { return HighlightedHostileTarget.Get(); }

	void SetHighlightedHostileStructure(
		AIFStructure* HostileStructure,
		TFunctionRef<void(AIFStructure*)> BindDestroyed,
		TFunctionRef<void(AIFStructure*)> UnbindDestroyed);

	void ClearHighlightedHostileStructure(TFunctionRef<void(AIFStructure*)> UnbindDestroyed);
	AIFStructure* GetHighlightedHostileStructure() const { return HighlightedHostileStructure.Get(); }

	void BeginMarqueePress(const FVector2D& ScreenPos);
	bool UpdateMarqueeDrag(const FVector2D& ScreenPos, float DragThresholdPixels);
	void CancelMarquee();

	bool IsSelectPressed() const { return bIsSelectPressed; }
	bool IsMarqueeDragging() const { return bIsMarqueeDragging; }
	const FVector2D& GetMarqueeStartScreenPos() const { return MarqueeStartScreenPos; }
	const FVector2D& GetMarqueeCurrentScreenPos() const { return MarqueeCurrentScreenPos; }

private:
	TArray<TWeakObjectPtr<AIFUnitCharacter>> SelectedUnits;
	TWeakObjectPtr<AIFUnitCharacter> HighlightedHostileTarget;
	TWeakObjectPtr<AIFStructure> HighlightedHostileStructure;

	FVector2D MarqueeStartScreenPos = FVector2D::ZeroVector;
	FVector2D MarqueeCurrentScreenPos = FVector2D::ZeroVector;
	bool bIsSelectPressed = false;
	bool bIsMarqueeDragging = false;
};
