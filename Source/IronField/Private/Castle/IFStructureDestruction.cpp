#include "Castle/IFStructure.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/NavigationSystemBase.h"
#include "AIController.h"
#include "Castle/IFDebrisSinkComponent.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFWallRuinTopology.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GeometryCollection/GeometryCollectionActor.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Stats/IFHealthComponent.h"

void AIFStructure::HandleHealthDepleted(AActor*)
{
	HandleStructureDestroyedInternal(LastDamageInstigator.Get());
}

void AIFStructure::HandleStructureDestroyedInternal(AActor* KillerActor)
{
	if (!IsStructureAlive())
	{
		return;
	}

	SetSiegeTowerAssaultDocked(false);
	CancelRepair();
	if (AIFStructure* const Host = HostStructure.Get(); IsValid(Host))
	{
		Host->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
		Host->DependentAttachedStructures.Remove(this);
	}
	HostStructure.Reset();

	// Mark Destroyed, hide overhead bar, and tear down collision/NavMesh BEFORE broadcasting so Keep collapse,
	// SupportWall auto-collapse chains, and AI retargeting observe consistent dead state synchronously.
	SetStructureState(EIFStructureState::Destroyed);
	SetActorTickEnabled(false);
	if (IsValid(HealthComponent) && !HealthComponent->IsDead())
	{
		HealthComponent->ApplyDamage(HealthComponent->GetCurrentHealth(), KillerActor);
	}
	HideOverheadWidgetImmediately();

	OnStructureDeactivated();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterStructure(this);
		}
	}

	bHostileRingHighlighted = false;
	bFriendlySelected = false;
	RefreshSelectionRingVisual();

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->UnregisterFromPerceptionSystem();
	}

	DisplaceUnitsOnCollapsingDeck(KillerActor);

	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		if (IsValid(Box))
		{
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->bDynamicObstacle = false;
			Box->SetAreaClassOverride(nullptr);
			Box->SetCanEverAffectNavigation(false);
			FNavigationSystem::UpdateComponentData(*Box);
		}
	}

	if (IsValid(StructureMesh))
	{
		StructureMesh->SetOverlayMaterial(nullptr);
		StructureMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		StructureMesh->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}

	// Copy and clear dependent list before collapsing attached structures (e.g. WallStairs supported by this wall).
	TArray<TWeakObjectPtr<AIFStructure>> DependentsCopy = MoveTemp(DependentAttachedStructures);
	DependentAttachedStructures.Reset();

	const bool bEnterBreachedRubble = IsValid(BreachedMeshHard) && IsValid(StructureMesh);
	// Spawn fractured debris while StructureMesh still holds the intact mesh and live faction overrides.
	SpawnFracturedDestructionDebris(KillerActor);

	if (bEnterBreachedRubble)
	{
		EnterBreachedRubbleState();
	}
	else
	{
		FNavigationSystem::UpdateActorAndComponentData(*this);
		if (IsValid(VisualRoot))
		{
			VisualRoot->SetVisibility(false, true);
		}
	}

	OnStructureDestroyedFeedback();
	OnStructureDestroyed.Broadcast(this, KillerActor);
	for (const TWeakObjectPtr<AIFStructure>& DepWeak : DependentsCopy)
	{
		if (AIFStructure* const Dep = DepWeak.Get(); IsValid(Dep) && Dep->IsStructureAlive())
		{
			Dep->CollapseStructure(KillerActor);
		}
	}

	if (!bEnterBreachedRubble)
	{
		Destroy();
	}
}

void AIFStructure::DisplaceUnitsOnCollapsingDeck(AActor* /*KillerActor*/) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld())
	{
		return;
	}

	FBox DeckBounds(ForceInit);
	bool bHasWalkableDeck = false;
	for (const UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		if (!IsValid(Box))
		{
			continue;
		}
		const EIFCollisionRole BoxRole = ResolveCollisionBoxRole(Box);
		if (BoxRole == EIFCollisionRole::WalkableDeck || BoxRole == EIFCollisionRole::WalkableRamp)
		{
			DeckBounds += Box->Bounds.GetBox();
			bHasWalkableDeck = true;
		}
	}
	if (!bHasWalkableDeck)
	{
		return;
	}

	const float DeckMinZ = DeckBounds.Min.Z;
	DeckBounds.Max.Z += 220.f;

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFCollapseDeckOverlap), false);
	QueryParams.AddIgnoredActor(this);
	if (!World->OverlapMultiByObjectType(
		Overlaps,
		DeckBounds.GetCenter(),
		FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeBox(DeckBounds.GetExtent()),
		QueryParams))
	{
		return;
	}

	TSet<ACharacter*> ProcessedCharacters;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		ACharacter* const Character = Cast<ACharacter>(Overlap.GetActor());
		if (!IsValid(Character) || ProcessedCharacters.Contains(Character))
		{
			continue;
		}
		ProcessedCharacters.Add(Character);

		const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
		const float HalfHeight = IsValid(Capsule) ? Capsule->GetScaledCapsuleHalfHeight() : 88.f;
		const float FeetZ = Character->GetActorLocation().Z - HalfHeight;
		if (FeetZ < DeckMinZ - 25.f)
		{
			continue;
		}

		// Pause active NavMesh MoveTo so path-following does not fight gravity while falling off a collapsed deck.
		if (AAIController* const AIController = Cast<AAIController>(Character->GetController()))
		{
			const FAIRequestID ActiveMoveId = AIController->GetCurrentMoveRequestID();
			if (ActiveMoveId.IsValid())
			{
				AIController->PauseMove(ActiveMoveId);
			}
			else
			{
				AIController->StopMovement();
			}
		}

		if (UCharacterMovementComponent* const MoveComp = Character->GetCharacterMovement())
		{
			MoveComp->SetMovementMode(MOVE_Falling);
		}
	}
}

UStaticMesh* AIFStructure::ResolveRuinMeshForState(EIFWallRuinType RuinType, int32 MiddleVariantSeed) const
{
	if (IsValid(StructureData))
	{
		switch (RuinType)
		{
		case EIFWallRuinType::Isolated:
			if (IsValid(StructureData->IsolatedRuinMesh))
			{
				return StructureData->IsolatedRuinMesh;
			}
			break;
		case EIFWallRuinType::RunStart:
			if (IsValid(StructureData->RunStartRuinMesh))
			{
				return StructureData->RunStartRuinMesh;
			}
			break;
		case EIFWallRuinType::RunMiddle:
			if (!StructureData->RunMiddleRuinMeshes.IsEmpty())
			{
				const int32 Count = StructureData->RunMiddleRuinMeshes.Num();
				const int32 SafeIdx = ((MiddleVariantSeed % Count) + Count) % Count;
				if (IsValid(StructureData->RunMiddleRuinMeshes[SafeIdx]))
				{
					return StructureData->RunMiddleRuinMeshes[SafeIdx];
				}
			}
			break;
		case EIFWallRuinType::RunEnd:
			if (IsValid(StructureData->RunEndRuinMesh))
			{
				return StructureData->RunEndRuinMesh;
			}
			break;
		}
	}

	return BreachedMeshHard.Get();
}

void AIFStructure::ApplyRuinVisualForTopology(EIFWallRuinType NewRuinType, int32 MiddleVariantSeed)
{
	WallRuinType = NewRuinType;

	if (!IsValid(StructureMesh))
	{
		return;
	}

	UStaticMesh* const TargetRuinMesh = ResolveRuinMeshForState(NewRuinType, MiddleVariantSeed);
	if (IsValid(TargetRuinMesh))
	{
		if (StructureMesh->GetStaticMesh() != TargetRuinMesh)
		{
			StructureMesh->SetStaticMesh(TargetRuinMesh);
		}
		ApplyTeamMaterialPalette();
	}
	StructureMesh->SetHiddenInGame(false, true);
	StructureMesh->SetVisibility(true, true);

	StructureMesh->SetCollisionObjectType(ECC_WorldStatic);
	StructureMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	StructureMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	StructureMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	StructureMesh->SetGenerateOverlapEvents(false);
	StructureMesh->CanCharacterStepUpOn = ECB_Yes;
	const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Default, 0.f);
	StructureMesh->SetWalkableSlopeOverride(SlopeOverride);
	StructureMesh->SetCanEverAffectNavigation(true);
	FNavigationSystem::UpdateComponentData(*StructureMesh);
	FNavigationSystem::UpdateActorAndComponentData(*this);
}

void AIFStructure::RefreshBreachRunTopology()
{
	IFWallRuinTopology::RefreshStructureAndNeighbors(this);
}

void AIFStructure::EnterBreachedRubbleState()
{
	bIsBreachedRubble = true;

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterBreachedStructure(this);
		}
	}

	if (IsValid(VisualRoot))
	{
		VisualRoot->SetVisibility(true, true);
	}

	ApplyRuinVisualForTopology(EIFWallRuinType::Isolated, 0);
	RefreshBreachRunTopology();
}

void AIFStructure::SpawnFracturedDestructionDebris(AActor* KillerActor) const
{
	if (!IsValid(FracturedGeometryCollection) || !IsValid(StructureMesh))
	{
		return;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld())
	{
		return;
	}

	FTransform SpawnTransform = StructureMesh->GetComponentTransform();
	// Slightly inset X/Y and lift +18 cm Z so buried foundation skirts do not wedge inside Landscape on frame 0.
	SpawnTransform.SetScale3D(SpawnTransform.GetScale3D() * FVector(0.98f, 0.98f, 1.0f));
	SpawnTransform.AddToTranslation(FVector(0.f, 0.f, 18.f));

	// Capture live faction materials from StructureMesh via DA_FactionRegistry.StructureSlotMaterials (exact slot-name lookup).
	const UStaticMesh* const IntactStaticMesh = StructureMesh->GetStaticMesh();
	const TArray<FStaticMaterial>* const StaticMatsPtr = IsValid(IntactStaticMesh)
		? &IntactStaticMesh->GetStaticMaterials()
		: nullptr;
	const UIFFactionRegistryDataAsset* const FactionRegistry = AIFGameState::ResolveFactionRegistry(World);
	const FIFFactionConfig* const FactionCfg = IsValid(FactionRegistry)
		? &FactionRegistry->GetFactionConfig(TeamID)
		: nullptr;

	TMap<const UMaterialInterface*, FName> MaterialToSlotName;
	if (IsValid(FactionRegistry))
	{
		auto IndexConfig = [&MaterialToSlotName](const FIFFactionConfig& Cfg)
		{
			for (const TPair<FName, TObjectPtr<UMaterialInterface>>& Pair : Cfg.StructureSlotMaterials)
			{
				if (IsValid(Pair.Value))
				{
					MaterialToSlotName.FindOrAdd(Pair.Value.Get(), Pair.Key);
				}
			}
		};
		for (const TPair<uint8, FIFFactionConfig>& FactionPair : FactionRegistry->Factions)
		{
			IndexConfig(FactionPair.Value);
		}
		IndexConfig(FactionRegistry->NeutralConfig);
	}

	const int32 AssetMatCount = FracturedGeometryCollection->Materials.Num();
	TArray<UMaterialInterface*> ResolvedMaterials;
	ResolvedMaterials.SetNumZeroed(AssetMatCount);
	for (int32 DestIdx = 0; DestIdx < AssetMatCount; ++DestIdx)
	{
		UMaterialInterface* const DefaultDestMat = FracturedGeometryCollection->Materials[DestIdx];
		if (!IsValid(DefaultDestMat))
		{
			continue;
		}

		UMaterialInterface* LiveMat = nullptr;
		if (FactionCfg != nullptr)
		{
			if (const FName* const SlotKey = MaterialToSlotName.Find(DefaultDestMat))
			{
				if (const TObjectPtr<UMaterialInterface>* const FoundMat = FactionCfg->StructureSlotMaterials.Find(*SlotKey);
					FoundMat && IsValid(*FoundMat))
				{
					LiveMat = FoundMat->Get();
				}
			}
		}

		if (!IsValid(LiveMat) && StaticMatsPtr != nullptr)
		{
			for (int32 SrcIdx = 0; SrcIdx < StaticMatsPtr->Num(); ++SrcIdx)
			{
				if ((*StaticMatsPtr)[SrcIdx].MaterialInterface == DefaultDestMat)
				{
					LiveMat = StructureMesh->GetMaterial(SrcIdx);
					break;
				}
			}
		}

		ResolvedMaterials[DestIdx] = IsValid(LiveMat) ? LiveMat : DefaultDestMat;
	}

	if (IsValid(DestructionDustNiagara))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			DestructionDustNiagara,
			SpawnTransform.GetLocation(),
			SpawnTransform.Rotator(),
			FVector::OneVector,
			true,
			true);
	}

	AGeometryCollectionActor* const DebrisActor = World->SpawnActorDeferred<AGeometryCollectionActor>(
		AGeometryCollectionActor::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!IsValid(DebrisActor))
	{
		return;
	}

	UGeometryCollectionComponent* const GCComp = DebrisActor->GetGeometryCollectionComponent();
	if (IsValid(GCComp))
	{
		GCComp->SetRestCollection(FracturedGeometryCollection, /*bApplyAssetDefaults=*/false);
		GCComp->SetCastShadow(false);
		GCComp->bCastDynamicShadow = false;
		GCComp->SetCanEverAffectNavigation(false);
		GCComp->SetGenerateOverlapEvents(false);
		GCComp->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		GCComp->SetCollisionObjectType(ECC_PhysicsBody);
		GCComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		GCComp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		GCComp->SetSimulatePhysics(true);
		GCComp->SetEnableGravity(true);
		GCComp->SetLinearDamping(0.08f);
		GCComp->SetAngularDamping(0.15f);
		GCComp->SetNotifyRigidBodyCollision(true);
		GCComp->bEnableDamageFromCollision = true;
	}

	DebrisActor->FinishSpawning(SpawnTransform);

	if (IsValid(GCComp))
	{
		for (int32 DestIdx = 0; DestIdx < ResolvedMaterials.Num(); ++DestIdx)
		{
			if (UMaterialInterface* const Mat = ResolvedMaterials[DestIdx]; IsValid(Mat))
			{
				GCComp->SetMaterial(DestIdx, Mat);
			}
		}
		GCComp->MarkRenderStateDirty();

		GCComp->RemoveAllAnchors();

		const FVector BaseOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 80.f);
		const FVector UpperOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 280.f);
		FVector BaseStrainOrigin = BaseOrigin;
		FVector ImpulseOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 60.f);
		if (IsValid(KillerActor))
		{
			const FVector TowardKiller = (KillerActor->GetActorLocation() - BaseOrigin).GetSafeNormal2D();
			BaseStrainOrigin += TowardKiller * 80.f;
			ImpulseOrigin += TowardKiller * 110.f;
		}

		const float StrainRadius = FMath::Max(380.f, DestructionImpulseRadiusCm * 1.35f);
		GCComp->ApplyExternalStrain(GCComp->GetRootIndex(), BaseStrainOrigin, StrainRadius, 2, 1.f, 750000.f);
		GCComp->ApplyExternalStrain(GCComp->GetRootIndex(), UpperOrigin, StrainRadius, 2, 1.f, 750000.f);

		GCComp->AddRadialImpulse(
			ImpulseOrigin,
			FMath::Max(480.f, DestructionImpulseRadiusCm * 1.45f),
			FMath::Max(0.f, DestructionImpulseVelocity),
			ERadialImpulseFalloff::RIF_Linear,
			true);
	}

	// Single cleanup owner: sink component sinks collision-disabled rubble into the ground and destroys DebrisActor.
	const float TotalLifespan = FMath::Max(1.f, DestructionDebrisLifespanSeconds);
	const float SinkDuration = FMath::Min(1.2f, TotalLifespan * 0.3f);
	const float RestDuration = FMath::Max(0.1f, TotalLifespan - SinkDuration);

	UIFDebrisSinkComponent* const SinkComp = NewObject<UIFDebrisSinkComponent>(DebrisActor);
	if (!IsValid(SinkComp))
	{
		DebrisActor->SetLifeSpan(TotalLifespan);
		return;
	}
	SinkComp->RegisterComponent();
	SinkComp->StartDelayedSink(RestDuration, SinkDuration, 130.f);
}
