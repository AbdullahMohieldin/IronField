#include "Tactical/IFTacticalSelectionState.h"

#include "AI/IFUnitAIController.h"
#include "Castle/IFStructure.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Economy/IFWorker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

bool FIFTacticalSelectionState::ClearSelection(TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	const bool bHadSelection = !SelectedUnits.IsEmpty();

	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		if (AIFUnitCharacter* const Unit = UnitPtr.Get())
		{
			UnbindDeath(Unit);
			Unit->SetTacticalSelected(false, false);
		}
	}

	SelectedUnits.Reset();
	return bHadSelection;
}

void FIFTacticalSelectionState::ReplaceSelection(
	const TArray<AIFUnitCharacter*>& NewUnits,
	bool bShowRingsNow,
	TFunctionRef<void(AIFUnitCharacter*)> BindDeath,
	TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		if (AIFUnitCharacter* const Unit = UnitPtr.Get())
		{
			if (!NewUnits.Contains(Unit))
			{
				UnbindDeath(Unit);
				Unit->SetTacticalSelected(false, false);
			}
		}
	}

	SelectedUnits.Reset();
	for (AIFUnitCharacter* const Unit : NewUnits)
	{
		if (IsValid(Unit) && Unit->IsAlive())
		{
			const bool bAlreadyAdded = SelectedUnits.ContainsByPredicate(
				[Unit](const TWeakObjectPtr<AIFUnitCharacter>& Ptr) { return Ptr.Get() == Unit; });
			if (!bAlreadyAdded)
			{
				SelectedUnits.Add(Unit);
			}
			BindDeath(Unit);
			Unit->SetTacticalSelected(true, bShowRingsNow);
		}
	}
}

bool FIFTacticalSelectionState::AddToSelection(
	const TArray<AIFUnitCharacter*>& UnitsToAdd,
	bool bShowRingsNow,
	TFunctionRef<void(AIFUnitCharacter*)> BindDeath)
{
	bool bChanged = false;
	for (AIFUnitCharacter* const Unit : UnitsToAdd)
	{
		if (!IsValid(Unit) || !Unit->IsAlive())
		{
			continue;
		}

		const bool bAlreadySelected = SelectedUnits.ContainsByPredicate(
			[Unit](const TWeakObjectPtr<AIFUnitCharacter>& Ptr) { return Ptr.Get() == Unit; });
		if (!bAlreadySelected)
		{
			SelectedUnits.Add(Unit);
			BindDeath(Unit);
			Unit->SetTacticalSelected(true, bShowRingsNow);
			bChanged = true;
		}
	}
	return bChanged;
}

bool FIFTacticalSelectionState::ToggleUnitInSelection(
	AIFUnitCharacter* Unit,
	bool bShowRingsNow,
	TFunctionRef<void(AIFUnitCharacter*)> BindDeath,
	TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	if (!IsValid(Unit) || !Unit->IsAlive())
	{
		return false;
	}

	const int32 ExistingIndex = SelectedUnits.IndexOfByPredicate(
		[Unit](const TWeakObjectPtr<AIFUnitCharacter>& Ptr) { return Ptr.Get() == Unit; });
	if (ExistingIndex != INDEX_NONE)
	{
		UnbindDeath(Unit);
		Unit->SetTacticalSelected(false, false);
		SelectedUnits.RemoveAt(ExistingIndex);
	}
	else
	{
		SelectedUnits.Add(Unit);
		BindDeath(Unit);
		Unit->SetTacticalSelected(true, bShowRingsNow);
	}

	return true;
}

bool FIFTacticalSelectionState::HandleSelectedUnitDied(
	AIFUnitCharacter* DeadUnit,
	TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	if (!IsValid(DeadUnit))
	{
		return false;
	}

	UnbindDeath(DeadUnit);
	DeadUnit->SetTacticalSelected(false, false);

	const int32 Removed = SelectedUnits.RemoveAll(
		[DeadUnit](const TWeakObjectPtr<AIFUnitCharacter>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == DeadUnit;
		});

	return Removed > 0;
}

bool FIFTacticalSelectionState::PruneInvalidUnits(TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	const int32 PrevCount = SelectedUnits.Num();
	SelectedUnits.RemoveAll(
		[&UnbindDeath](const TWeakObjectPtr<AIFUnitCharacter>& Ptr)
		{
			AIFUnitCharacter* const Unit = Ptr.Get();
			if (!IsValid(Unit) || !Unit->IsAlive())
			{
				if (IsValid(Unit))
				{
					UnbindDeath(Unit);
					Unit->SetTacticalSelected(false, false);
				}
				return true;
			}
			return false;
		});

	return SelectedUnits.Num() != PrevCount;
}

void FIFTacticalSelectionState::SetSelectedUnitRingsVisible(bool bVisible)
{
	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		if (AIFUnitCharacter* const Unit = UnitPtr.Get())
		{
			Unit->SetSelectionRingDisplayVisible(bVisible);
		}
	}
}

int32 FIFTacticalSelectionState::GetSelectedUnitCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		if (const AIFUnitCharacter* const Unit = UnitPtr.Get())
		{
			if (Unit->IsAlive())
			{
				++Count;
			}
		}
	}
	return Count;
}

void FIFTacticalSelectionState::GatherAliveSelectedSquad(
	TArray<AIFUnitCharacter*>& OutSquad,
	TArray<FVector>& OutLocations,
	FVector& OutCentroid) const
{
	OutSquad.Reset();
	OutLocations.Reset();
	OutCentroid = FVector::ZeroVector;

	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		AIFUnitCharacter* const Unit = UnitPtr.Get();
		if (IsValid(Unit) && Unit->IsAlive() && IsValid(Unit->GetUnitController()))
		{
			const FVector Loc = Unit->GetActorLocation();
			OutSquad.Add(Unit);
			OutLocations.Add(Loc);
			OutCentroid += Loc;
		}
	}

	if (!OutSquad.IsEmpty())
	{
		OutCentroid /= static_cast<float>(OutSquad.Num());
	}
}

void FIFTacticalSelectionState::GatherUnitsInMarqueeBox(
	UWorld* World,
	const APlayerController* PC,
	const APawn* PlayerPawn,
	const FVector2D& StartPos,
	const FVector2D& EndPos,
	TArray<AIFUnitCharacter*>& OutUnits)
{
	OutUnits.Reset();
	if (!IsValid(World) || !IsValid(PC) || !IsValid(PlayerPawn))
	{
		return;
	}

	const FVector2D BoxMin(FMath::Min(StartPos.X, EndPos.X), FMath::Min(StartPos.Y, EndPos.Y));
	const FVector2D BoxMax(FMath::Max(StartPos.X, EndPos.X), FMath::Max(StartPos.Y, EndPos.Y));
	const FBox2D SelectionBox(BoxMin, BoxMax);

	for (TActorIterator<AIFUnitCharacter> It(World); It; ++It)
	{
		AIFUnitCharacter* const Unit = *It;
		if (!IsValid(Unit) || !Unit->IsAlive() || !IFTeamUtils::AreFriendly(PlayerPawn, Unit))
		{
			continue;
		}

		FVector2D CenterScreen = FVector2D::ZeroVector;
		FVector2D BaseScreen = FVector2D::ZeroVector;
		const bool bCenterInside = PC->ProjectWorldLocationToScreen(Unit->GetActorLocation(), CenterScreen, true)
			&& SelectionBox.IsInside(CenterScreen);
		const bool bBaseInside = !bCenterInside
			&& PC->ProjectWorldLocationToScreen(Unit->GetActorLocation() - FVector(0.f, 0.f, 50.f), BaseScreen, true)
			&& SelectionBox.IsInside(BaseScreen);

		if (bCenterInside || bBaseInside)
		{
			OutUnits.Add(Unit);
		}
	}
}

void FIFTacticalSelectionState::SetHighlightedHostileTarget(
	AIFUnitCharacter* HostileUnit,
	TFunctionRef<void(AIFUnitCharacter*)> BindDeath,
	TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	if (HighlightedHostileTarget.Get() == HostileUnit)
	{
		if (IsValid(HostileUnit) && HostileUnit->IsAlive())
		{
			HostileUnit->SetHostileTargetHighlighted(true);
		}
		return;
	}

	ClearHighlightedHostileTarget(UnbindDeath);

	if (!IsValid(HostileUnit) || !HostileUnit->IsAlive())
	{
		return;
	}

	HighlightedHostileTarget = HostileUnit;
	BindDeath(HostileUnit);
	HostileUnit->SetHostileTargetHighlighted(true);
}

void FIFTacticalSelectionState::ClearHighlightedHostileTarget(TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath)
{
	if (AIFUnitCharacter* const Hostile = HighlightedHostileTarget.Get())
	{
		UnbindDeath(Hostile);
		Hostile->SetHostileTargetHighlighted(false);
	}
	HighlightedHostileTarget.Reset();
}

void FIFTacticalSelectionState::SetHighlightedHostileStructure(
	AIFStructure* HostileStructure,
	TFunctionRef<void(AIFStructure*)> BindDestroyed,
	TFunctionRef<void(AIFStructure*)> UnbindDestroyed)
{
	if (HighlightedHostileStructure.Get() == HostileStructure)
	{
		if (IsValid(HostileStructure) && HostileStructure->IsStructureAlive())
		{
			HostileStructure->SetHostileTargetHighlighted(true);
		}
		return;
	}

	ClearHighlightedHostileStructure(UnbindDestroyed);

	if (!IsValid(HostileStructure) || !HostileStructure->IsStructureAlive())
	{
		return;
	}

	HighlightedHostileStructure = HostileStructure;
	BindDestroyed(HostileStructure);
	HostileStructure->SetHostileTargetHighlighted(true);
}

void FIFTacticalSelectionState::ClearHighlightedHostileStructure(TFunctionRef<void(AIFStructure*)> UnbindDestroyed)
{
	if (AIFStructure* const Structure = HighlightedHostileStructure.Get())
	{
		UnbindDestroyed(Structure);
		Structure->SetHostileTargetHighlighted(false);
	}
	HighlightedHostileStructure.Reset();
}

void FIFTacticalSelectionState::BeginMarqueePress(const FVector2D& ScreenPos)
{
	bIsSelectPressed = true;
	bIsMarqueeDragging = false;
	MarqueeStartScreenPos = ScreenPos;
	MarqueeCurrentScreenPos = ScreenPos;
}

bool FIFTacticalSelectionState::UpdateMarqueeDrag(const FVector2D& ScreenPos, float DragThresholdPixels)
{
	MarqueeCurrentScreenPos = ScreenPos;
	if (!bIsMarqueeDragging && FVector2D::Distance(MarqueeStartScreenPos, MarqueeCurrentScreenPos) >= DragThresholdPixels)
	{
		bIsMarqueeDragging = true;
	}
	return bIsMarqueeDragging;
}

void FIFTacticalSelectionState::CancelMarquee()
{
	bIsSelectPressed = false;
	bIsMarqueeDragging = false;
	MarqueeStartScreenPos = FVector2D::ZeroVector;
	MarqueeCurrentScreenPos = FVector2D::ZeroVector;
}

bool FIFTacticalSelectionState::ClearWorkerSelection(TFunctionRef<void(AIFWorker*)> UnbindDeath)
{
	const bool bHadSelection = !SelectedWorkers.IsEmpty();

	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : SelectedWorkers)
	{
		if (AIFWorker* const Worker = WorkerPtr.Get())
		{
			UnbindDeath(Worker);
			Worker->SetTacticalSelected(false, false);
		}
	}

	SelectedWorkers.Reset();
	return bHadSelection;
}

void FIFTacticalSelectionState::ReplaceWorkerSelection(
	const TArray<AIFWorker*>& NewWorkers,
	bool bShowRingsNow,
	TFunctionRef<void(AIFWorker*)> BindDeath,
	TFunctionRef<void(AIFWorker*)> UnbindDeath)
{
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : SelectedWorkers)
	{
		if (AIFWorker* const Worker = WorkerPtr.Get())
		{
			if (!NewWorkers.Contains(Worker))
			{
				UnbindDeath(Worker);
				Worker->SetTacticalSelected(false, false);
			}
		}
	}

	SelectedWorkers.Reset();
	for (AIFWorker* const Worker : NewWorkers)
	{
		if (IsValid(Worker) && Worker->IsAlive())
		{
			const bool bAlreadyAdded = SelectedWorkers.ContainsByPredicate(
				[Worker](const TWeakObjectPtr<AIFWorker>& Ptr) { return Ptr.Get() == Worker; });
			if (!bAlreadyAdded)
			{
				SelectedWorkers.Add(Worker);
			}
			BindDeath(Worker);
			Worker->SetTacticalSelected(true, bShowRingsNow);
		}
	}
}

bool FIFTacticalSelectionState::AddWorkersToSelection(
	const TArray<AIFWorker*>& WorkersToAdd,
	bool bShowRingsNow,
	TFunctionRef<void(AIFWorker*)> BindDeath)
{
	bool bChanged = false;
	for (AIFWorker* const Worker : WorkersToAdd)
	{
		if (!IsValid(Worker) || !Worker->IsAlive())
		{
			continue;
		}

		const bool bAlreadySelected = SelectedWorkers.ContainsByPredicate(
			[Worker](const TWeakObjectPtr<AIFWorker>& Ptr) { return Ptr.Get() == Worker; });
		if (!bAlreadySelected)
		{
			SelectedWorkers.Add(Worker);
			BindDeath(Worker);
			Worker->SetTacticalSelected(true, bShowRingsNow);
			bChanged = true;
		}
	}
	return bChanged;
}

bool FIFTacticalSelectionState::ToggleWorkerInSelection(
	AIFWorker* Worker,
	bool bShowRingsNow,
	TFunctionRef<void(AIFWorker*)> BindDeath,
	TFunctionRef<void(AIFWorker*)> UnbindDeath)
{
	if (!IsValid(Worker) || !Worker->IsAlive())
	{
		return false;
	}

	const int32 ExistingIndex = SelectedWorkers.IndexOfByPredicate(
		[Worker](const TWeakObjectPtr<AIFWorker>& Ptr) { return Ptr.Get() == Worker; });
	if (ExistingIndex != INDEX_NONE)
	{
		UnbindDeath(Worker);
		Worker->SetTacticalSelected(false, false);
		SelectedWorkers.RemoveAt(ExistingIndex);
	}
	else
	{
		SelectedWorkers.Add(Worker);
		BindDeath(Worker);
		Worker->SetTacticalSelected(true, bShowRingsNow);
	}

	return true;
}

bool FIFTacticalSelectionState::HandleSelectedWorkerDied(
	AIFWorker* DeadWorker,
	TFunctionRef<void(AIFWorker*)> UnbindDeath)
{
	if (!IsValid(DeadWorker))
	{
		return false;
	}

	UnbindDeath(DeadWorker);
	DeadWorker->SetTacticalSelected(false, false);

	const int32 Removed = SelectedWorkers.RemoveAll(
		[DeadWorker](const TWeakObjectPtr<AIFWorker>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == DeadWorker;
		});

	return Removed > 0;
}

bool FIFTacticalSelectionState::PruneInvalidWorkers(TFunctionRef<void(AIFWorker*)> UnbindDeath)
{
	const int32 PrevCount = SelectedWorkers.Num();
	SelectedWorkers.RemoveAll(
		[&UnbindDeath](const TWeakObjectPtr<AIFWorker>& Ptr)
		{
			AIFWorker* const Worker = Ptr.Get();
			if (!IsValid(Worker) || !Worker->IsAlive())
			{
				if (IsValid(Worker))
				{
					UnbindDeath(Worker);
					Worker->SetTacticalSelected(false, false);
				}
				return true;
			}
			return false;
		});

	return SelectedWorkers.Num() != PrevCount;
}

void FIFTacticalSelectionState::SetSelectedWorkerRingsVisible(bool bVisible)
{
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : SelectedWorkers)
	{
		if (AIFWorker* const Worker = WorkerPtr.Get())
		{
			Worker->SetSelectionRingDisplayVisible(bVisible);
		}
	}
}

int32 FIFTacticalSelectionState::GetSelectedWorkerCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : SelectedWorkers)
	{
		if (const AIFWorker* const Worker = WorkerPtr.Get(); IsValid(Worker) && Worker->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

void FIFTacticalSelectionState::GatherAliveSelectedWorkers(TArray<AIFWorker*>& OutWorkers) const
{
	OutWorkers.Reset();
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : SelectedWorkers)
	{
		if (AIFWorker* const Worker = WorkerPtr.Get(); IsValid(Worker) && Worker->IsAlive())
		{
			OutWorkers.Add(Worker);
		}
	}
}

void FIFTacticalSelectionState::GatherWorkersInMarqueeBox(
	UWorld* World,
	const APlayerController* PC,
	const APawn* PlayerPawn,
	const FVector2D& StartPos,
	const FVector2D& EndPos,
	TArray<AIFWorker*>& OutWorkers)
{
	OutWorkers.Reset();
	if (!IsValid(World) || !IsValid(PC) || !IsValid(PlayerPawn))
	{
		return;
	}

	const FVector2D BoxMin(FMath::Min(StartPos.X, EndPos.X), FMath::Min(StartPos.Y, EndPos.Y));
	const FVector2D BoxMax(FMath::Max(StartPos.X, EndPos.X), FMath::Max(StartPos.Y, EndPos.Y));
	const FBox2D SelectionBox(BoxMin, BoxMax);

	for (TActorIterator<AIFWorker> It(World); It; ++It)
	{
		AIFWorker* const Worker = *It;
		if (!IsValid(Worker) || !Worker->IsAlive() || !IFTeamUtils::AreFriendly(PlayerPawn, Worker))
		{
			continue;
		}

		FVector2D CenterScreen = FVector2D::ZeroVector;
		FVector2D BaseScreen = FVector2D::ZeroVector;
		const bool bCenterInside = PC->ProjectWorldLocationToScreen(Worker->GetActorLocation(), CenterScreen, true)
			&& SelectionBox.IsInside(CenterScreen);
		const bool bBaseInside = !bCenterInside
			&& PC->ProjectWorldLocationToScreen(Worker->GetActorLocation() - FVector(0.f, 0.f, 50.f), BaseScreen, true)
			&& SelectionBox.IsInside(BaseScreen);

		if (bCenterInside || bBaseInside)
		{
			OutWorkers.Add(Worker);
		}
	}
}
