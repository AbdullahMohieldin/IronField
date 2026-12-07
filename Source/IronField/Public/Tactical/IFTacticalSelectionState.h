#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

class AIFUnitCharacter;
class AIFStructure;
class AIFWorker;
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

	void GatherAliveSelectedSquad(
		TArray<AIFUnitCharacter*>& OutSquad,
		TArray<FVector>& OutLocations,
		FVector& OutCentroid) const;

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

	// Worker selection (kept cleanly separate from SelectedUnits so selection, rings, and orders never collide).
	bool ClearWorkerSelection(TFunctionRef<void(AIFWorker*)> UnbindDeath);

	void ReplaceWorkerSelection(
		const TArray<AIFWorker*>& NewWorkers,
		bool bShowRingsNow,
		TFunctionRef<void(AIFWorker*)> BindDeath,
		TFunctionRef<void(AIFWorker*)> UnbindDeath);

	bool AddWorkersToSelection(
		const TArray<AIFWorker*>& WorkersToAdd,
		bool bShowRingsNow,
		TFunctionRef<void(AIFWorker*)> BindDeath);

	bool ToggleWorkerInSelection(
		AIFWorker* Worker,
		bool bShowRingsNow,
		TFunctionRef<void(AIFWorker*)> BindDeath,
		TFunctionRef<void(AIFWorker*)> UnbindDeath);

	bool HandleSelectedWorkerDied(
		AIFWorker* DeadWorker,
		TFunctionRef<void(AIFWorker*)> UnbindDeath);

	bool PruneInvalidWorkers(TFunctionRef<void(AIFWorker*)> UnbindDeath);
	void SetSelectedWorkerRingsVisible(bool bVisible);
	int32 GetSelectedWorkerCount() const;
	bool HasSelectedWorkers() const { return !SelectedWorkers.IsEmpty(); }
	void GatherAliveSelectedWorkers(TArray<AIFWorker*>& OutWorkers) const;

	static void GatherWorkersInMarqueeBox(
		UWorld* World,
		const APlayerController* PC,
		const APawn* PlayerPawn,
		const FVector2D& StartPos,
		const FVector2D& EndPos,
		TArray<AIFWorker*>& OutWorkers);

	bool IsSelectPressed() const { return bIsSelectPressed; }
	bool IsMarqueeDragging() const { return bIsMarqueeDragging; }
	const FVector2D& GetMarqueeStartScreenPos() const { return MarqueeStartScreenPos; }
	const FVector2D& GetMarqueeCurrentScreenPos() const { return MarqueeCurrentScreenPos; }

private:
	TArray<TWeakObjectPtr<AIFUnitCharacter>> SelectedUnits;
	TArray<TWeakObjectPtr<AIFWorker>> SelectedWorkers;
	TWeakObjectPtr<AIFUnitCharacter> HighlightedHostileTarget;
	TWeakObjectPtr<AIFStructure> HighlightedHostileStructure;

	FVector2D MarqueeStartScreenPos = FVector2D::ZeroVector;
	FVector2D MarqueeCurrentScreenPos = FVector2D::ZeroVector;
	bool bIsSelectPressed = false;
	bool bIsMarqueeDragging = false;
};
