#include "Castle/IFBuildingComponent.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFBuildingSnapInternal.h"
#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFGuardTower.h"
#include "Castle/IFPlacementGhost.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFStructurePlacementService.h"
#include "Castle/IFTerritory.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Core/IFPlayerController.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInterface.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "Tactical/IFTacticalCursorQuery.h"

UIFBuildingComponent::UIFBuildingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UIFBuildingComponent::BeginPlay()
{
	Super::BeginPlay();
}

void UIFBuildingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelBuildPlacement();
	ClearSelectedStructure();

	if (IsValid(PlacementGhost))
	{
		PlacementGhost->Destroy();
		PlacementGhost = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

UIFStructureDataAsset* UIFBuildingComponent::GetBuildableStructureByType(EIFStructureType StructureType) const
{
	for (const TObjectPtr<UIFStructureDataAsset>& HardData : BuildableStructuresHard)
	{
		if (IsValid(HardData) && HardData->StructureType == StructureType)
		{
			return HardData;
		}
	}

	return nullptr;
}

bool UIFBuildingComponent::BeginBuildPlacement(UIFStructureDataAsset* StructureData)
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const UIFTacticalCommandComponent* const Tactical = IsValid(PC) ? PC->GetTacticalCommandComponent() : nullptr;
	if (!IsValid(Tactical) || !Tactical->IsTacticalModeActive() || !IsValid(StructureData))
	{
		return false;
	}

	ClearSelectedStructure();
	FreeYawIndex = 0;
	return BeginBuildPlacementInternal(StructureData, nullptr);
}

bool UIFBuildingComponent::BeginBuildPlacementByType(EIFStructureType StructureType)
{
	UIFStructureDataAsset* const Data = GetBuildableStructureByType(StructureType);
	if (!IsValid(Data))
	{
		UE_LOG(LogIronField, Warning, TEXT("[IF-Build] No UIFStructureDataAsset configured for StructureType=%d."), static_cast<int32>(StructureType));
		return false;
	}

	if (IsInBuildPlacementMode() && !IsRelocatingStructure() && ActiveBuildData.Get() == Data)
	{
		CancelBuildPlacement();
		return false;
	}

	return BeginBuildPlacement(Data);
}

AIFStructure* UIFBuildingComponent::TryGetSelectedFriendlyStructure(bool bAllowKeep) const
{
	AIFStructure* const TargetStructure = SelectedStructure.Get();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const UIFTacticalCommandComponent* const Tactical = IsValid(PC) ? PC->GetTacticalCommandComponent() : nullptr;
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;

	if (!IsValid(Tactical) || !Tactical->IsTacticalModeActive()
		|| !IsValid(TargetStructure) || !TargetStructure->IsStructureAlive())
	{
		return nullptr;
	}
	if (!bAllowKeep && TargetStructure->IsKeep())
	{
		return nullptr;
	}
	if (!IsValid(PlayerPawn) || !IFTeamUtils::AreFriendly(PlayerPawn, TargetStructure))
	{
		return nullptr;
	}
	return TargetStructure;
}

bool UIFBuildingComponent::BeginRelocateSelectedStructure()
{
	AIFStructure* const TargetStructure = TryGetSelectedFriendlyStructure(/*bAllowKeep=*/true);
	if (!IsValid(TargetStructure))
	{
		return false;
	}

	UIFStructureDataAsset* const Data = TargetStructure->GetStructureData();
	if (!IsValid(Data))
	{
		return false;
	}

	FreeYawIndex = FMath::RoundToInt(FRotator::NormalizeAxis(TargetStructure->GetActorRotation().Yaw) / 90.f);
	FreeYawIndex = ((FreeYawIndex % 4) + 4) % 4;
	ClearSelectedStructure();
	return BeginBuildPlacementInternal(Data, TargetStructure);
}

bool UIFBuildingComponent::DemolishSelectedStructure()
{
	AIFStructure* const TargetStructure = TryGetSelectedFriendlyStructure(/*bAllowKeep=*/false);
	if (!IsValid(TargetStructure))
	{
		return false;
	}

	const FVector DemolishLocation = TargetStructure->GetActorLocation();
	ClearSelectedStructure();
	TargetStructure->DemolishStructure();
	OnStructureActionCompleted.Broadcast(EIFTacticalOrderType::DemolishStructure, DemolishLocation);
	return true;
}

bool UIFBuildingComponent::RepairSelectedStructure()
{
	AIFStructure* const TargetStructure = TryGetSelectedFriendlyStructure(/*bAllowKeep=*/true);
	if (!IsValid(TargetStructure) || !TargetStructure->StartRepair())
	{
		return false;
	}

	OnStructureActionCompleted.Broadcast(EIFTacticalOrderType::RepairStructure, TargetStructure->GetActorLocation());
	return true;
}

AIFGateDoor* UIFBuildingComponent::ResolveGateDoorForStructure(AIFStructure* TargetStructure) const
{
	if (!IsValid(TargetStructure) || !TargetStructure->IsStructureAlive())
	{
		return nullptr;
	}

	return Cast<AIFGateDoor>(TargetStructure);
}

void UIFBuildingComponent::UnbindRelocatingStructureDelegate()
{
	if (AIFStructure* const PrevRelocating = RelocatingStructure.Get(); IsValid(PrevRelocating))
	{
		PrevRelocating->OnStructureDestroyed.RemoveDynamic(this, &UIFBuildingComponent::HandleRelocatingStructureDestroyed);
	}
}

bool UIFBuildingComponent::BeginBuildPlacementInternal(UIFStructureDataAsset* StructureData, AIFStructure* InRelocatingStructure)
{
	if (!IsValid(StructureData))
	{
		return false;
	}

	UnbindRelocatingStructureDelegate();

	ActiveBuildData = StructureData;
	RelocatingStructure = InRelocatingStructure;
	bIsRelocatingMode = IsValid(InRelocatingStructure);
	bIsInBuildPlacementMode = true;
	bIsCurrentPlacementValid = false;
	bHasBroadcastValidity = false;
	bIsCurrentlySnapped = false;
	ConnectorFlipIndex = 0;
	LastInvalidReason = EIFPlacementInvalidReason::None;
	CurrentSnapState = EIFPlacementSnapState::Free;
	LastSnapHostStructure.Reset();
	LastValidBuildTerritory.Reset();
	LastGroundActor.Reset();

	if (bIsRelocatingMode && IsValid(InRelocatingStructure))
	{
		InRelocatingStructure->OnStructureDestroyed.AddUniqueDynamic(this, &UIFBuildingComponent::HandleRelocatingStructureDestroyed);
	}

	if (AIFPlacementGhost* const Ghost = EnsurePlacementGhostSpawned())
	{
		if (const AIFPlayerController* const PC = GetOwningPlayerController())
		{
			if (const UIFTacticalCommandComponent* const Tactical = PC->GetTacticalCommandComponent())
			{
				if (AActor* const CameraRig = Tactical->GetTacticalCameraRigActor())
				{
					// Pair CameraRig tick prerequisite with TG_PostUpdateWork so mouse deprojection uses the current frame's camera transform.
					Ghost->AddTickPrerequisiteActor(CameraRig);
				}
			}
		}
		float GuardTowerRangeRadiusCm = 0.f;
		if (StructureData->StructureType == EIFStructureType::GuardTower && IsValid(StructureData->StructureClassHard))
		{
			if (const AIFGuardTower* const TowerDefaults = Cast<AIFGuardTower>(StructureData->StructureClassHard->GetDefaultObject()))
			{
				GuardTowerRangeRadiusCm = TowerDefaults->GetAttackRange();
			}
		}
		Ghost->BeginPreview(
			StructureData,
			FallbackGhostCubeMeshHard.Get(),
			PlacementGhostValidMaterialHard.Get(),
			PlacementGhostInvalidMaterialHard.Get(),
			GuardTowerRangeRingDecalMaterialHard.Get(),
			GuardTowerRangeRadiusCm);
	}

	OnBuildPlacementModeChanged.Broadcast(true, StructureData);
	UpdateBonusPadHighlights(StructureData);
	UpdatePlacementPreview();
	return true;
}

void UIFBuildingComponent::UpdateBonusPadHighlights(const UIFStructureDataAsset* ActiveData) const
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	EIFResourceType DesiredResource = EIFResourceType::Supplies;
	const bool bHighlightEconomyPads = IsValid(ActiveData)
		&& IFBuildingSnapInternal::TryResolveEconomyStructureResource(ActiveData->StructureType, DesiredResource);

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	const FGenericTeamId BuilderTeamId = ResolveBuilderTeamId();

	TArray<AIFEconomyBonusZone*> BonusZones;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		Registry->GetBonusZones(BonusZones);
	}

	for (AIFEconomyBonusZone* const Pad : BonusZones)
	{
		if (!IsValid(Pad))
		{
			continue;
		}

		if (!bHighlightEconomyPads)
		{
			Pad->SetPlacementHighlightState(EIFBonusPadHighlightState::Normal);
			continue;
		}

		const bool bResourceMatches = (Pad->GetResourceType() == DesiredResource);
		bool bInOwnedTerritory = true;
		if (IsValid(GS) && BuilderTeamId != FGenericTeamId::NoTeam)
		{
			const AIFTerritory* const PadTerritory = GS->FindTerritoryAtLocation(Pad->GetActorLocation());
			bInOwnedTerritory = IsValid(PadTerritory) && PadTerritory->GetGenericTeamId() == BuilderTeamId;
		}
		const bool bOccupied = Pad->IsOccupiedByEconomyStructure(World, RelocatingStructure.Get());

		Pad->SetPlacementHighlightState((bResourceMatches && bInOwnedTerritory && !bOccupied)
			? EIFBonusPadHighlightState::Highlighted
			: EIFBonusPadHighlightState::Dimmed);
	}
}

void UIFBuildingComponent::CancelBuildPlacement()
{
	const bool bWasActive = bIsInBuildPlacementMode || bIsRelocatingMode || ActiveBuildData.IsValid() || RelocatingStructure.IsValid();

	UnbindRelocatingStructureDelegate();

	bIsInBuildPlacementMode = false;
	bIsRelocatingMode = false;
	bIsCurrentPlacementValid = false;
	bHasBroadcastValidity = false;
	bIsCurrentlySnapped = false;
	ConnectorFlipIndex = 0;
	LastInvalidReason = EIFPlacementInvalidReason::None;
	CurrentSnapState = EIFPlacementSnapState::Free;
	ActiveBuildData.Reset();
	RelocatingStructure.Reset();
	LastSnapHostStructure.Reset();
	LastValidBuildTerritory.Reset();
	LastGroundActor.Reset();

	if (IsValid(PlacementGhost))
	{
		PlacementGhost->EndPreview();
	}

	UpdateBonusPadHighlights(nullptr);

	if (bWasActive)
	{
		OnBuildPlacementModeChanged.Broadcast(false, nullptr);
	}
}

void UIFBuildingComponent::RotateBuildPreview(bool bReverse)
{
	if (!IsInBuildPlacementMode())
	{
		return;
	}

	const UIFStructureDataAsset* const Data = ActiveBuildData.Get();
	if (!IsValid(Data))
	{
		return;
	}

	if (bIsCurrentlySnapped)
	{
		const int32 ConnectorCount = IFStructureBounds::GetConnectorCount(Data);
		if (ConnectorCount >= 2)
		{
			ConnectorFlipIndex = (ConnectorFlipIndex + (bReverse ? ConnectorCount - 1 : 1)) % ConnectorCount;
			UpdatePlacementPreview();
		}
		return;
	}

	FreeYawIndex = (FreeYawIndex + (bReverse ? 3 : 1)) % 4;
	UpdatePlacementPreview();
}

void UIFBuildingComponent::UpdatePlacementPreview()
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const UIFTacticalCommandComponent* const Tactical = IsValid(PC) ? PC->GetTacticalCommandComponent() : nullptr;
	if (!IsValid(Tactical) || !Tactical->IsTacticalModeActive() || !IsInBuildPlacementMode())
	{
		CancelBuildPlacement();
		return;
	}

	if (bIsRelocatingMode)
	{
		const AIFStructure* const MovingStruct = RelocatingStructure.Get();
		if (!IsValid(MovingStruct) || !MovingStruct->IsStructureAlive())
		{
			CancelBuildPlacement();
			return;
		}
	}

	const UIFStructureDataAsset* const Data = ActiveBuildData.Get();
	UWorld* const World = GetWorld();
	if (!IsValid(Data) || !IsValid(PC) || !IsValid(World))
	{
		return;
	}

	FVector RayOrigin = FVector::ZeroVector;
	FVector RayDir = FVector::ForwardVector;
	if (!PC->DeprojectMousePositionToWorld(RayOrigin, RayDir))
	{
		return;
	}

	const AActor* const CameraRig = Tactical->GetTacticalCameraRigActor();
	FHitResult GroundHit;
	const bool bHitGround = FIFTacticalCursorQuery::TraceGroundUnderCursor(
		World,
		RayOrigin,
		RayDir,
		GroundTraceDistance,
		CameraRig,
		GroundHit,
		&GroundTraceScratchHits);

	if (!bHitGround)
	{
		bIsCurrentPlacementValid = false;
		LastValidBuildTerritory.Reset();
		LastGroundActor.Reset();

		if (IsValid(PlacementGhost))
		{
			PlacementGhost->SetPreviewMeshVisible(false);
		}

		if (!bHasBroadcastValidity || LastInvalidReason != EIFPlacementInvalidReason::InvalidLocation)
		{
			bHasBroadcastValidity = true;
			LastInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
			OnBuildPlacementValidityChanged.Broadcast(false, LastInvalidReason);
		}
		return;
	}

	LastGroundNormal = GroundHit.ImpactNormal;
	LastGroundActor = GroundHit.GetActor();

	const FGenericTeamId BuilderTeamId = ResolveBuilderTeamId();
	FIFBuildingSnapSolver::GatherAliveStructures(
		World,
		BuilderTeamId,
		RelocatingStructure.Get(),
		SolverScratch.AllAliveStructures,
		SolverScratch.FriendlyStructures);

	FIFSnapQuery SnapQuery;
	SnapQuery.World = World;
	SnapQuery.Data = Data;
	SnapQuery.CursorGroundLocation = GroundHit.ImpactPoint;
	SnapQuery.FreeYawIndex = FreeYawIndex;
	SnapQuery.ConnectorFlipIndex = ConnectorFlipIndex;
	SnapQuery.SnapRadiusCm = SnapRadiusCm;
	SnapQuery.BonusPadSnapRadiusCm = BonusPadSnapRadiusCm;
	SnapQuery.BuilderTeamId = BuilderTeamId;
	SnapQuery.PreviousSnapHost = LastSnapHostStructure.Get();
	SnapQuery.IgnoredStructure = RelocatingStructure.Get();
	SnapQuery.bIsRelocating = bIsRelocatingMode;

	CachedSnapResult = FIFBuildingSnapSolver::SolvePlacementTransform(
		SnapQuery,
		SolverScratch.FriendlyStructures,
		SolverScratch);

	const EIFPlacementSnapState PrevSnapState = CurrentSnapState;
	const bool PrevValidState = bIsCurrentPlacementValid;
	const bool bWasSnapped = bIsCurrentlySnapped;
	bIsCurrentlySnapped = CachedSnapResult.bSnapped;
	if (bWasSnapped && !bIsCurrentlySnapped)
	{
		ConnectorFlipIndex = 0;
	}
	CurrentSnapState = CachedSnapResult.bSnapped ? CachedSnapResult.SnapState : EIFPlacementSnapState::Free;
	CurrentPreviewLocation = CachedSnapResult.Location;
	CurrentPreviewYaw = CachedSnapResult.YawDegrees;

	FIFPlacementValidationContext ValidationCtx;
	ValidationCtx.World = World;
	ValidationCtx.Data = Data;
	ValidationCtx.Candidate = &CachedSnapResult;
	ValidationCtx.PlayerPawn = PC->GetPawn();
	ValidationCtx.GroundActor = LastGroundActor.Get();
	ValidationCtx.GroundComponent = GroundHit.GetComponent();
	ValidationCtx.GroundNormal = LastGroundNormal;
	ValidationCtx.MaxPlacementSlopeDegrees = MaxPlacementSlopeDegrees;
	ValidationCtx.BuilderTeamId = BuilderTeamId;
	ValidationCtx.bRequireHeroInTerritory = bRequireHeroInTerritory;
	ValidationCtx.RelocatingStructure = RelocatingStructure.Get();
	ValidationCtx.PlacementGhost = PlacementGhost;

	AIFTerritory* ValidTerritory = nullptr;
	EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
	bool bIsValidPlacement = FIFBuildingSnapSolver::ValidatePlacement(
		ValidationCtx,
		SolverScratch.AllAliveStructures,
		SolverScratch,
		ValidTerritory,
		InvalidReason);

	if (bIsValidPlacement && !bIsRelocatingMode)
	{
		if (const UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>())
		{
			const FIFResourceBundle BaseCost = EconomySubsystem->ResolveStructureCost(Data->StructureType, Data);
			const FIFResourceBundle NetCost = IFBuildingSnapInternal::ComputeWallToGateSwapNetCost(
				EconomySubsystem,
				Data,
				CachedSnapResult,
				BuilderTeamId,
				BaseCost);
			if (!EconomySubsystem->CanAffordBundle(BuilderTeamId.GetId(), NetCost))
			{
				bIsValidPlacement = false;
				InvalidReason = EIFPlacementInvalidReason::InsufficientResources;
			}
		}
	}

	bIsCurrentPlacementValid = bIsValidPlacement;
	LastSnapHostStructure = CachedSnapResult.HostStructure;
	LastValidBuildTerritory = ValidTerritory;

	if (IsValid(PlacementGhost))
	{
		PlacementGhost->UpdatePreviewTransformAndValidity(CurrentPreviewLocation, CurrentPreviewYaw, bIsValidPlacement);
	}

	if (!bHasBroadcastValidity
		|| LastInvalidReason != InvalidReason
		|| PrevValidState != bIsValidPlacement
		|| PrevSnapState != CurrentSnapState)
	{
		bHasBroadcastValidity = true;
		LastInvalidReason = InvalidReason;
		OnBuildPlacementValidityChanged.Broadcast(bIsValidPlacement, InvalidReason);
	}
}

bool UIFBuildingComponent::TryConfirmPlacement()
{
	UpdatePlacementPreview();

	if (bIsRelocatingMode)
	{
		AIFStructure* const MovingStruct = RelocatingStructure.Get();
		if (!IsValid(MovingStruct) || !MovingStruct->IsStructureAlive())
		{
			CancelBuildPlacement();
			return false;
		}
	}

	if (!bIsCurrentPlacementValid || !ActiveBuildData.IsValid())
	{
		OnBuildPlacementRejected.Broadcast(LastInvalidReason);
		return false;
	}

	UWorld* const World = GetWorld();
	UIFStructureDataAsset* const Data = ActiveBuildData.Get();
	AIFTerritory* const Territory = LastValidBuildTerritory.Get();
	if (!IsValid(World) || !IsValid(Data))
	{
		return false;
	}
	if (Data->StructureType == EIFStructureType::Keep && !IsValid(Territory))
	{
		return false;
	}

	if (bIsRelocatingMode)
	{
		AIFStructure* const MovingStruct = RelocatingStructure.Get();
		if (!IsValid(MovingStruct) || !MovingStruct->IsStructureAlive())
		{
			CancelBuildPlacement();
			return false;
		}

		const AIFPlayerController* const RelocatePC = GetOwningPlayerController();
		FIFStructurePlacementService::NudgeFriendlyPawnsOutOfFootprint(
			World,
			ResolveBuilderTeamId(),
			Data,
			CurrentPreviewLocation,
			CurrentPreviewYaw,
			IsValid(RelocatePC) ? RelocatePC->GetPawn() : nullptr);

		MovingStruct->RelocateStructure(CurrentPreviewLocation, CurrentPreviewYaw, Territory);
		MovingStruct->SetSupportWall(nullptr);
		CancelBuildPlacement();
		SelectFriendlyStructure(MovingStruct);
		OnStructureActionCompleted.Broadcast(EIFTacticalOrderType::RelocateStructure, CurrentPreviewLocation);
		return true;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	FIFStructurePlacementRequest Request;
	Request.World = World;
	Request.TeamId = ResolveBuilderTeamId();
	Request.StructureData = Data;
	Request.Location = CurrentPreviewLocation;
	Request.YawDegrees = CurrentPreviewYaw;
	Request.PreSolvedSnap = &CachedSnapResult;
	Request.GroundActor = LastGroundActor.Get();
	Request.GroundNormal = LastGroundNormal;
	Request.PlacementGhost = PlacementGhost;
	Request.PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	Request.bRequireHeroInTerritory = bRequireHeroInTerritory;
	Request.MaxPlacementSlopeDegrees = MaxPlacementSlopeDegrees;
	// Already validated in UpdatePlacementPreview() above; skip duplicate full validation in the same frame.
	Request.PreValidatedTerritory = Territory;

	EIFPlacementInvalidReason PlaceInvalidReason = EIFPlacementInvalidReason::None;
	AIFStructure* const NewStructure = FIFStructurePlacementService::TryPlaceStructureForTeam(Request, PlaceInvalidReason);
	if (!IsValid(NewStructure))
	{
		LastInvalidReason = PlaceInvalidReason;
		OnBuildPlacementRejected.Broadcast(PlaceInvalidReason);
		return false;
	}

	OnStructureActionCompleted.Broadcast(EIFTacticalOrderType::BuildStructure, CurrentPreviewLocation);

	if (Data->bContinuousPlacement)
	{
		ConnectorFlipIndex = 0;
		UpdatePlacementPreview();
	}
	else
	{
		CancelBuildPlacement();
	}

	return true;
}

void UIFBuildingComponent::SelectFriendlyStructure(AIFStructure* Structure)
{
	if (!IsValid(Structure) || !Structure->IsStructureAlive())
	{
		ClearSelectedStructure();
		return;
	}

	if (SelectedStructure.Get() == Structure)
	{
		Structure->SetFriendlySelected(true);
		OnSelectedStructureChanged.Broadcast(Structure);
		return;
	}

	ClearSelectedStructure();

	SelectedStructure = Structure;
	Structure->OnStructureDestroyed.AddUniqueDynamic(this, &UIFBuildingComponent::HandleSelectedStructureDestroyed);
	if (AIFTerritory* const Territory = Structure->GetOwningTerritory(); IsValid(Territory))
	{
		SelectedStructureTerritory = Territory;
		Territory->OnTerritoryOwnershipChanged.AddUniqueDynamic(this, &UIFBuildingComponent::HandleSelectedTerritoryOwnershipChanged);
	}
	Structure->SetFriendlySelected(true);
	OnSelectedStructureChanged.Broadcast(Structure);
}

void UIFBuildingComponent::ClearSelectedStructure()
{
	if (AIFTerritory* const PrevTerritory = SelectedStructureTerritory.Get(); IsValid(PrevTerritory))
	{
		PrevTerritory->OnTerritoryOwnershipChanged.RemoveDynamic(this, &UIFBuildingComponent::HandleSelectedTerritoryOwnershipChanged);
	}
	SelectedStructureTerritory.Reset();

	AIFStructure* const PrevSelected = SelectedStructure.Get();
	if (IsValid(PrevSelected))
	{
		PrevSelected->OnStructureDestroyed.RemoveDynamic(this, &UIFBuildingComponent::HandleSelectedStructureDestroyed);
		PrevSelected->SetFriendlySelected(false);
	}

	const bool bHadSelected = (PrevSelected != nullptr);
	SelectedStructure.Reset();

	if (bHadSelected)
	{
		OnSelectedStructureChanged.Broadcast(nullptr);
	}
}

void UIFBuildingComponent::HandleSelectedStructureDestroyed(AIFStructure* DestroyedStructure, AActor*)
{
	if (SelectedStructure.Get() == DestroyedStructure)
	{
		ClearSelectedStructure();
	}
}

void UIFBuildingComponent::HandleSelectedTerritoryOwnershipChanged(AIFTerritory*, uint8, uint8)
{
	if (const AIFStructure* const Selected = SelectedStructure.Get();
		!IsValid(Selected) || !Selected->IsStructureAlive() || !IFTeamUtils::AreFriendly(GetOwner(), Selected))
	{
		ClearSelectedStructure();
	}
}

void UIFBuildingComponent::HandleRelocatingStructureDestroyed(AIFStructure* DestroyedStructure, AActor*)
{
	if (RelocatingStructure.Get() == DestroyedStructure)
	{
		CancelBuildPlacement();
	}
}

AIFPlacementGhost* UIFBuildingComponent::EnsurePlacementGhostSpawned()
{
	if (IsValid(PlacementGhost))
	{
		return PlacementGhost;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	PlacementGhost = World->SpawnActor<AIFPlacementGhost>(AIFPlacementGhost::StaticClass(), FTransform::Identity, SpawnParams);
	if (IsValid(PlacementGhost))
	{
		PlacementGhost->SetOwningBuildingComponent(this);
	}
	return PlacementGhost;
}

FGenericTeamId UIFBuildingComponent::ResolveBuilderTeamId() const
{
	if (const AIFPlayerController* const PC = GetOwningPlayerController())
	{
		if (const APawn* const PlayerPawn = PC->GetPawn())
		{
			const FGenericTeamId PawnTeam = IFTeamUtils::GetActorTeamId(PlayerPawn);
			if (PawnTeam != FGenericTeamId::NoTeam)
			{
				return PawnTeam;
			}
		}
		const FGenericTeamId ControllerTeam = IFTeamUtils::GetActorTeamId(PC);
		if (ControllerTeam != FGenericTeamId::NoTeam)
		{
			return ControllerTeam;
		}
	}
	return FGenericTeamId::NoTeam;
}

AIFPlayerController* UIFBuildingComponent::GetOwningPlayerController() const
{
	return Cast<AIFPlayerController>(GetOwner());
}
