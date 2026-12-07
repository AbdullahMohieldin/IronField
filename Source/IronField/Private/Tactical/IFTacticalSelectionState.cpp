#include "Tactical/IFTacticalSelectionState.h"

#include "AI/IFSoldierAIController.h"
#include "Castle/IFStructure.h"
#include "Character/IFSoldierCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Economy/IFWorker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

bool FIFTacticalSelectionState::ClearSelection(TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	const bool bHadSelection = !SelectedSoldiers.IsEmpty();

	for (const TWeakObjectPtr<AIFSoldierCharacter>& SoldierPtr : SelectedSoldiers)
	{
		if (AIFSoldierCharacter* const Soldier = SoldierPtr.Get())
		{
			UnbindDeath(Soldier);
			Soldier->SetTacticalSelected(false, false);
		}
	}

	SelectedSoldiers.Reset();
	return bHadSelection;
}

void FIFTacticalSelectionState::ReplaceSelection(
	const TArray<AIFSoldierCharacter*>& NewSoldiers,
	bool bShowRingsNow,
	TFunctionRef<void(AIFSoldierCharacter*)> BindDeath,
	TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	for (const TWeakObjectPtr<AIFSoldierCharacter>& SoldierPtr : SelectedSoldiers)
	{
		if (AIFSoldierCharacter* const Soldier = SoldierPtr.Get())
		{
			if (!NewSoldiers.Contains(Soldier))
			{
				UnbindDeath(Soldier);
				Soldier->SetTacticalSelected(false, false);
			}
		}
	}

	SelectedSoldiers.Reset();
	for (AIFSoldierCharacter* const Soldier : NewSoldiers)
	{
		if (IsValid(Soldier) && Soldier->IsAlive())
		{
			const bool bAlreadyAdded = SelectedSoldiers.ContainsByPredicate(
				[Soldier](const TWeakObjectPtr<AIFSoldierCharacter>& Ptr) { return Ptr.Get() == Soldier; });
			if (!bAlreadyAdded)
			{
				SelectedSoldiers.Add(Soldier);
			}
			BindDeath(Soldier);
			Soldier->SetTacticalSelected(true, bShowRingsNow);
		}
	}
}

bool FIFTacticalSelectionState::AddToSelection(
	const TArray<AIFSoldierCharacter*>& SoldiersToAdd,
	bool bShowRingsNow,
	TFunctionRef<void(AIFSoldierCharacter*)> BindDeath)
{
	bool bChanged = false;
	for (AIFSoldierCharacter* const Soldier : SoldiersToAdd)
	{
		if (!IsValid(Soldier) || !Soldier->IsAlive())
		{
			continue;
		}

		const bool bAlreadySelected = SelectedSoldiers.ContainsByPredicate(
			[Soldier](const TWeakObjectPtr<AIFSoldierCharacter>& Ptr) { return Ptr.Get() == Soldier; });
		if (!bAlreadySelected)
		{
			SelectedSoldiers.Add(Soldier);
			BindDeath(Soldier);
			Soldier->SetTacticalSelected(true, bShowRingsNow);
			bChanged = true;
		}
	}
	return bChanged;
}

bool FIFTacticalSelectionState::ToggleSoldierInSelection(
	AIFSoldierCharacter* Soldier,
	bool bShowRingsNow,
	TFunctionRef<void(AIFSoldierCharacter*)> BindDeath,
	TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	if (!IsValid(Soldier) || !Soldier->IsAlive())
	{
		return false;
	}

	const int32 ExistingIndex = SelectedSoldiers.IndexOfByPredicate(
		[Soldier](const TWeakObjectPtr<AIFSoldierCharacter>& Ptr) { return Ptr.Get() == Soldier; });
	if (ExistingIndex != INDEX_NONE)
	{
		UnbindDeath(Soldier);
		Soldier->SetTacticalSelected(false, false);
		SelectedSoldiers.RemoveAt(ExistingIndex);
	}
	else
	{
		SelectedSoldiers.Add(Soldier);
		BindDeath(Soldier);
		Soldier->SetTacticalSelected(true, bShowRingsNow);
	}

	return true;
}

bool FIFTacticalSelectionState::HandleSelectedSoldierDied(
	AIFSoldierCharacter* DeadSoldier,
	TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	if (!IsValid(DeadSoldier))
	{
		return false;
	}

	UnbindDeath(DeadSoldier);
	DeadSoldier->SetTacticalSelected(false, false);

	const int32 Removed = SelectedSoldiers.RemoveAll(
		[DeadSoldier](const TWeakObjectPtr<AIFSoldierCharacter>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == DeadSoldier;
		});

	return Removed > 0;
}

bool FIFTacticalSelectionState::PruneInvalidSoldiers(TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	const int32 PrevCount = SelectedSoldiers.Num();
	SelectedSoldiers.RemoveAll(
		[&UnbindDeath](const TWeakObjectPtr<AIFSoldierCharacter>& Ptr)
		{
			AIFSoldierCharacter* const Soldier = Ptr.Get();
			if (!IsValid(Soldier) || !Soldier->IsAlive())
			{
				if (IsValid(Soldier))
				{
					UnbindDeath(Soldier);
					Soldier->SetTacticalSelected(false, false);
				}
				return true;
			}
			return false;
		});

	return SelectedSoldiers.Num() != PrevCount;
}

void FIFTacticalSelectionState::SetSelectedSoldierRingsVisible(bool bVisible)
{
	for (const TWeakObjectPtr<AIFSoldierCharacter>& SoldierPtr : SelectedSoldiers)
	{
		if (AIFSoldierCharacter* const Soldier = SoldierPtr.Get())
		{
			Soldier->SetSelectionRingDisplayVisible(bVisible);
		}
	}
}

int32 FIFTacticalSelectionState::GetSelectedSoldierCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFSoldierCharacter>& SoldierPtr : SelectedSoldiers)
	{
		if (const AIFSoldierCharacter* const Soldier = SoldierPtr.Get())
		{
			if (Soldier->IsAlive())
			{
				++Count;
			}
		}
	}
	return Count;
}

void FIFTacticalSelectionState::GatherAliveSelectedSquad(
	TArray<AIFSoldierCharacter*>& OutSquad,
	TArray<FVector>& OutLocations,
	FVector& OutCentroid) const
{
	OutSquad.Reset();
	OutLocations.Reset();
	OutCentroid = FVector::ZeroVector;

	for (const TWeakObjectPtr<AIFSoldierCharacter>& SoldierPtr : SelectedSoldiers)
	{
		AIFSoldierCharacter* const Soldier = SoldierPtr.Get();
		if (IsValid(Soldier) && Soldier->IsAlive() && IsValid(Soldier->GetSoldierController()))
		{
			const FVector Loc = Soldier->GetActorLocation();
			OutSquad.Add(Soldier);
			OutLocations.Add(Loc);
			OutCentroid += Loc;
		}
	}

	if (!OutSquad.IsEmpty())
	{
		OutCentroid /= static_cast<float>(OutSquad.Num());
	}
}

void FIFTacticalSelectionState::GatherSoldiersInMarqueeBox(
	UWorld* World,
	const APlayerController* PC,
	const APawn* PlayerPawn,
	const FVector2D& StartPos,
	const FVector2D& EndPos,
	TArray<AIFSoldierCharacter*>& OutSoldiers)
{
	OutSoldiers.Reset();
	if (!IsValid(World) || !IsValid(PC) || !IsValid(PlayerPawn))
	{
		return;
	}

	const FVector2D BoxMin(FMath::Min(StartPos.X, EndPos.X), FMath::Min(StartPos.Y, EndPos.Y));
	const FVector2D BoxMax(FMath::Max(StartPos.X, EndPos.X), FMath::Max(StartPos.Y, EndPos.Y));
	const FBox2D SelectionBox(BoxMin, BoxMax);

	for (TActorIterator<AIFSoldierCharacter> It(World); It; ++It)
	{
		AIFSoldierCharacter* const Soldier = *It;
		if (!IsValid(Soldier) || !Soldier->IsAlive() || !IFTeamUtils::AreFriendly(PlayerPawn, Soldier))
		{
			continue;
		}

		FVector2D CenterScreen = FVector2D::ZeroVector;
		FVector2D BaseScreen = FVector2D::ZeroVector;
		const bool bCenterInside = PC->ProjectWorldLocationToScreen(Soldier->GetActorLocation(), CenterScreen, true)
			&& SelectionBox.IsInside(CenterScreen);
		const bool bBaseInside = !bCenterInside
			&& PC->ProjectWorldLocationToScreen(Soldier->GetActorLocation() - FVector(0.f, 0.f, 50.f), BaseScreen, true)
			&& SelectionBox.IsInside(BaseScreen);

		if (bCenterInside || bBaseInside)
		{
			OutSoldiers.Add(Soldier);
		}
	}
}

void FIFTacticalSelectionState::SetHighlightedHostileTarget(
	AIFSoldierCharacter* HostileSoldier,
	TFunctionRef<void(AIFSoldierCharacter*)> BindDeath,
	TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	if (HighlightedHostileTarget.Get() == HostileSoldier)
	{
		if (IsValid(HostileSoldier) && HostileSoldier->IsAlive())
		{
			HostileSoldier->SetHostileTargetHighlighted(true);
		}
		return;
	}

	ClearHighlightedHostileTarget(UnbindDeath);

	if (!IsValid(HostileSoldier) || !HostileSoldier->IsAlive())
	{
		return;
	}

	HighlightedHostileTarget = HostileSoldier;
	BindDeath(HostileSoldier);
	HostileSoldier->SetHostileTargetHighlighted(true);
}

void FIFTacticalSelectionState::ClearHighlightedHostileTarget(TFunctionRef<void(AIFSoldierCharacter*)> UnbindDeath)
{
	if (AIFSoldierCharacter* const Hostile = HighlightedHostileTarget.Get())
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
