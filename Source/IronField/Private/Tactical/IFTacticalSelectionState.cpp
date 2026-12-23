#include "Tactical/IFTacticalSelectionState.h"

#include "AI/IFUnitAIController.h"
#include "AI/IFWorkerAIController.h"
#include "Castle/IFStructure.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Siege/IFSiegeEngine.h"

bool FIFTacticalSelectionState::ClearSelection(
	TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath,
	TFunctionRef<void(AIFSiegeEngine*)> UnbindSiegeDestroyed)
{
	const bool bHadSelection = !SelectedUnits.IsEmpty() || !SelectedSiegeEngines.IsEmpty();

	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		if (AIFUnitCharacter* const Unit = UnitPtr.Get())
		{
			UnbindDeath(Unit);
			Unit->SetTacticalSelected(false, false);
		}
	}

	for (const TWeakObjectPtr<AIFSiegeEngine>& EnginePtr : SelectedSiegeEngines)
	{
		if (AIFSiegeEngine* const Engine = EnginePtr.Get())
		{
			UnbindSiegeDestroyed(Engine);
			Engine->SetTacticalSelected(false, false);
		}
	}

	SelectedUnits.Reset();
	SelectedSiegeEngines.Reset();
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

void FIFTacticalSelectionState::ReplaceSiegeSelection(
	const TArray<AIFSiegeEngine*>& NewEngines,
	bool bShowRingsNow,
	TFunctionRef<void(AIFSiegeEngine*)> BindDestroyed,
	TFunctionRef<void(AIFSiegeEngine*)> UnbindDestroyed)
{
	for (const TWeakObjectPtr<AIFSiegeEngine>& EnginePtr : SelectedSiegeEngines)
	{
		if (AIFSiegeEngine* const Engine = EnginePtr.Get())
		{
			if (!NewEngines.Contains(Engine))
			{
				UnbindDestroyed(Engine);
				Engine->SetTacticalSelected(false, false);
			}
		}
	}

	SelectedSiegeEngines.Reset();
	for (AIFSiegeEngine* const Engine : NewEngines)
	{
		if (IsValid(Engine) && Engine->IsAlive())
		{
			const bool bAlreadyAdded = SelectedSiegeEngines.ContainsByPredicate(
				[Engine](const TWeakObjectPtr<AIFSiegeEngine>& Ptr) { return Ptr.Get() == Engine; });
			if (!bAlreadyAdded)
			{
				SelectedSiegeEngines.Add(Engine);
			}
			BindDestroyed(Engine);
			Engine->SetTacticalSelected(true, bShowRingsNow);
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

bool FIFTacticalSelectionState::AddSiegeToSelection(
	const TArray<AIFSiegeEngine*>& EnginesToAdd,
	bool bShowRingsNow,
	TFunctionRef<void(AIFSiegeEngine*)> BindDestroyed)
{
	bool bChanged = false;
	for (AIFSiegeEngine* const Engine : EnginesToAdd)
	{
		if (!IsValid(Engine) || !Engine->IsAlive())
		{
			continue;
		}

		const bool bAlreadySelected = SelectedSiegeEngines.ContainsByPredicate(
			[Engine](const TWeakObjectPtr<AIFSiegeEngine>& Ptr) { return Ptr.Get() == Engine; });
		if (!bAlreadySelected)
		{
			SelectedSiegeEngines.Add(Engine);
			BindDestroyed(Engine);
			Engine->SetTacticalSelected(true, bShowRingsNow);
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

bool FIFTacticalSelectionState::ToggleSiegeInSelection(
	AIFSiegeEngine* Engine,
	bool bShowRingsNow,
	TFunctionRef<void(AIFSiegeEngine*)> BindDestroyed,
	TFunctionRef<void(AIFSiegeEngine*)> UnbindDestroyed)
{
	if (!IsValid(Engine) || !Engine->IsAlive())
	{
		return false;
	}

	const int32 ExistingIndex = SelectedSiegeEngines.IndexOfByPredicate(
		[Engine](const TWeakObjectPtr<AIFSiegeEngine>& Ptr) { return Ptr.Get() == Engine; });
	if (ExistingIndex != INDEX_NONE)
	{
		UnbindDestroyed(Engine);
		Engine->SetTacticalSelected(false, false);
		SelectedSiegeEngines.RemoveAt(ExistingIndex);
	}
	else
	{
		SelectedSiegeEngines.Add(Engine);
		BindDestroyed(Engine);
		Engine->SetTacticalSelected(true, bShowRingsNow);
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

bool FIFTacticalSelectionState::HandleSelectedSiegeDestroyed(
	AIFSiegeEngine* DestroyedEngine,
	TFunctionRef<void(AIFSiegeEngine*)> UnbindDestroyed)
{
	if (!IsValid(DestroyedEngine))
	{
		return false;
	}

	UnbindDestroyed(DestroyedEngine);
	DestroyedEngine->SetTacticalSelected(false, false);

	const int32 Removed = SelectedSiegeEngines.RemoveAll(
		[DestroyedEngine](const TWeakObjectPtr<AIFSiegeEngine>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == DestroyedEngine;
		});

	return Removed > 0;
}

bool FIFTacticalSelectionState::PruneInvalidUnits(
	TFunctionRef<void(AIFUnitCharacter*)> UnbindDeath,
	TFunctionRef<void(AIFSiegeEngine*)> UnbindSiegeDestroyed)
{
	const int32 PrevCount = SelectedUnits.Num() + SelectedSiegeEngines.Num();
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

	SelectedSiegeEngines.RemoveAll(
		[&UnbindSiegeDestroyed](const TWeakObjectPtr<AIFSiegeEngine>& Ptr)
		{
			AIFSiegeEngine* const Engine = Ptr.Get();
			if (!IsValid(Engine) || !Engine->IsAlive())
			{
				if (IsValid(Engine))
				{
					UnbindSiegeDestroyed(Engine);
					Engine->SetTacticalSelected(false, false);
				}
				return true;
			}
			return false;
		});

	return (SelectedUnits.Num() + SelectedSiegeEngines.Num()) != PrevCount;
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
	for (const TWeakObjectPtr<AIFSiegeEngine>& EnginePtr : SelectedSiegeEngines)
	{
		if (AIFSiegeEngine* const Engine = EnginePtr.Get())
		{
			Engine->SetSelectionRingDisplayVisible(bVisible);
		}
	}
}

int32 FIFTacticalSelectionState::GetSelectedUnitCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		if (const AIFUnitCharacter* const Unit = UnitPtr.Get(); IsValid(Unit) && Unit->IsAlive())
		{
			++Count;
		}
	}
	for (const TWeakObjectPtr<AIFSiegeEngine>& EnginePtr : SelectedSiegeEngines)
	{
		if (const AIFSiegeEngine* const Engine = EnginePtr.Get(); IsValid(Engine) && Engine->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

FVector FIFTacticalSelectionState::GatherAliveSelectedSquad(TArray<AIFUnitCharacter*>& OutSquad) const
{
	OutSquad.Reset(SelectedUnits.Num());
	FVector Centroid = FVector::ZeroVector;

	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectedUnits)
	{
		AIFUnitCharacter* const Unit = UnitPtr.Get();
		if (IsValid(Unit) && Unit->IsAlive() && (IsValid(Unit->GetUnitController()) || IsValid(Unit->GetWorkerController())))
		{
			OutSquad.Add(Unit);
			Centroid += Unit->GetActorLocation();
		}
	}

	return OutSquad.IsEmpty() ? Centroid : Centroid / OutSquad.Num();
}

void FIFTacticalSelectionState::GatherAliveSelectedSiegeEngines(TArray<AIFSiegeEngine*>& OutEngines) const
{
	OutEngines.Reset(SelectedSiegeEngines.Num());
	for (const TWeakObjectPtr<AIFSiegeEngine>& EnginePtr : SelectedSiegeEngines)
	{
		if (AIFSiegeEngine* const Engine = EnginePtr.Get(); IsValid(Engine) && Engine->IsAlive())
		{
			OutEngines.Add(Engine);
		}
	}
}

void FIFTacticalSelectionState::GatherUnitsInMarqueeBox(
	UWorld* World,
	const APlayerController* PC,
	const APawn* PlayerPawn,
	const FVector2D& StartPos,
	const FVector2D& EndPos,
	TArray<AIFUnitCharacter*>& OutUnits,
	TArray<AIFSiegeEngine*>& OutSiegeEngines)
{
	OutUnits.Reset();
	OutSiegeEngines.Reset();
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

	for (TActorIterator<AIFSiegeEngine> It(World); It; ++It)
	{
		AIFSiegeEngine* const Engine = *It;
		if (!IsValid(Engine) || !Engine->IsAlive() || !IFTeamUtils::AreFriendly(PlayerPawn, Engine))
		{
			continue;
		}

		FVector2D BaseScreen = FVector2D::ZeroVector;
		FVector2D MidScreen = FVector2D::ZeroVector;
		const bool bBaseInside = PC->ProjectWorldLocationToScreen(Engine->GetActorLocation(), BaseScreen, true)
			&& SelectionBox.IsInside(BaseScreen);
		const bool bMidInside = !bBaseInside
			&& PC->ProjectWorldLocationToScreen(Engine->GetActorLocation() + FVector(0.f, 0.f, 140.f), MidScreen, true)
			&& SelectionBox.IsInside(MidScreen);

		if (bBaseInside || bMidInside)
		{
			OutSiegeEngines.Add(Engine);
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

void FIFTacticalSelectionState::SetHighlightedHostileSiegeEngine(
	AIFSiegeEngine* HostileEngine,
	TFunctionRef<void(AIFSiegeEngine*)> BindDestroyed,
	TFunctionRef<void(AIFSiegeEngine*)> UnbindDestroyed)
{
	if (HighlightedHostileSiegeEngine.Get() == HostileEngine)
	{
		if (IsValid(HostileEngine) && HostileEngine->IsAlive())
		{
			HostileEngine->SetHostileTargetHighlighted(true);
		}
		return;
	}

	ClearHighlightedHostileSiegeEngine(UnbindDestroyed);

	if (!IsValid(HostileEngine) || !HostileEngine->IsAlive())
	{
		return;
	}

	HighlightedHostileSiegeEngine = HostileEngine;
	BindDestroyed(HostileEngine);
	HostileEngine->SetHostileTargetHighlighted(true);
}

void FIFTacticalSelectionState::ClearHighlightedHostileSiegeEngine(TFunctionRef<void(AIFSiegeEngine*)> UnbindDestroyed)
{
	if (AIFSiegeEngine* const Hostile = HighlightedHostileSiegeEngine.Get())
	{
		UnbindDestroyed(Hostile);
		Hostile->SetHostileTargetHighlighted(false);
	}
	HighlightedHostileSiegeEngine.Reset();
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
