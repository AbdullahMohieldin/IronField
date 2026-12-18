#include "Castle/IFTerritory.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameMode.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

namespace
{
	void ConfigureCosmeticMesh(UStaticMeshComponent* MeshComp)
	{
		if (!IsValid(MeshComp))
		{
			return;
		}
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		MeshComp->SetGenerateOverlapEvents(false);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->SetCastShadow(false);
		MeshComp->bReceivesDecals = false;
	}
}

AIFTerritory::AIFTerritory()
{
	PrimaryActorTick.bCanEverTick = false;

	TerritoryRoot = CreateDefaultSubobject<USceneComponent>(TEXT("TerritoryRoot"));
	SetRootComponent(TerritoryRoot);

	BorderNorth = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderNorth"));
	BorderNorth->SetupAttachment(TerritoryRoot);
	ConfigureCosmeticMesh(BorderNorth);

	BorderSouth = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderSouth"));
	BorderSouth->SetupAttachment(TerritoryRoot);
	ConfigureCosmeticMesh(BorderSouth);

	BorderEast = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderEast"));
	BorderEast->SetupAttachment(TerritoryRoot);
	ConfigureCosmeticMesh(BorderEast);

	BorderWest = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderWest"));
	BorderWest->SetupAttachment(TerritoryRoot);
	ConfigureCosmeticMesh(BorderWest);

	FlagCaptureZone = CreateDefaultSubobject<USphereComponent>(TEXT("FlagCaptureZone"));
	FlagCaptureZone->SetupAttachment(TerritoryRoot);
	FlagCaptureZone->InitSphereRadius(FlagCaptureRadius);
	// Use ECC_PhysicsBody (QueryOnly) so MOVE_NavWalking units (which ignore WorldStatic/WorldDynamic)
	// still generate clean Begin/EndOverlap events without polluting Pawn/Damageable combat queries.
	FlagCaptureZone->SetCollisionObjectType(ECC_PhysicsBody);
	FlagCaptureZone->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	FlagCaptureZone->SetCollisionResponseToAllChannels(ECR_Ignore);
	FlagCaptureZone->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	FlagCaptureZone->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Overlap);
	FlagCaptureZone->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Overlap);
	FlagCaptureZone->SetCollisionResponseToChannel(IFCollision::PawnTeamC, ECR_Overlap);
	FlagCaptureZone->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	FlagCaptureZone->SetGenerateOverlapEvents(true);
	FlagCaptureZone->SetCanEverAffectNavigation(false);

	FlagPoleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlagPole"));
	FlagPoleMesh->SetupAttachment(FlagCaptureZone);
	ConfigureCosmeticMesh(FlagPoleMesh);

	FlagBannerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlagBanner"));
	FlagBannerMesh->SetupAttachment(FlagPoleMesh);
	ConfigureCosmeticMesh(FlagBannerMesh);

	FlagZoneRingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlagZoneRing"));
	FlagZoneRingMesh->SetupAttachment(FlagCaptureZone);
	ConfigureCosmeticMesh(FlagZoneRingMesh);

	UpdatePerimeterGeometry();
}

void AIFTerritory::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdatePerimeterGeometry();
	ApplyFactionVisuals();
}

void AIFTerritory::BeginPlay()
{
	Super::BeginPlay();

	InitialTeamID = TeamID;
	UpdatePerimeterGeometry();

	if (UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			GS->RegisterTerritory(this);
		}
	}

	if (IsValid(FlagCaptureZone))
	{
		// Enforce runtime collision responses in case a placed Blueprint instance holds stale serialized channels.
		FlagCaptureZone->SetCollisionObjectType(ECC_PhysicsBody);
		FlagCaptureZone->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		FlagCaptureZone->SetCollisionResponseToAllChannels(ECR_Ignore);
		FlagCaptureZone->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		FlagCaptureZone->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Overlap);
		FlagCaptureZone->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Overlap);
		FlagCaptureZone->SetCollisionResponseToChannel(IFCollision::PawnTeamC, ECR_Overlap);
		FlagCaptureZone->SetGenerateOverlapEvents(true);

		FlagCaptureZone->OnComponentBeginOverlap.AddUniqueDynamic(this, &AIFTerritory::HandleFlagZoneBeginOverlap);
		FlagCaptureZone->OnComponentEndOverlap.AddUniqueDynamic(this, &AIFTerritory::HandleFlagZoneEndOverlap);

		// Seed any characters already standing inside the flag zone at BeginPlay.
		TArray<AActor*> InitialOverlaps;
		FlagCaptureZone->GetOverlappingActors(InitialOverlaps, AIFBaseCharacter::StaticClass());
		for (AActor* const OverlapActor : InitialOverlaps)
		{
			if (AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OverlapActor); IsValid(Char) && Char->IsAlive())
			{
				OverlappingCharacters.Add(Char);
			}
		}
		if (!OverlappingCharacters.IsEmpty())
		{
			StartCaptureTimer();
		}
	}

	DiscoverPrePlacedStructures();
	RequestTerritoryAssets();
	ApplyFactionVisuals();
}

void AIFTerritory::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopCaptureTimer();

	if (TerritoryAssetsLoadHandle.IsValid())
	{
		TerritoryAssetsLoadHandle->CancelHandle();
		TerritoryAssetsLoadHandle.Reset();
	}

	if (IsValid(FlagCaptureZone))
	{
		FlagCaptureZone->OnComponentBeginOverlap.RemoveDynamic(this, &AIFTerritory::HandleFlagZoneBeginOverlap);
		FlagCaptureZone->OnComponentEndOverlap.RemoveDynamic(this, &AIFTerritory::HandleFlagZoneEndOverlap);
	}

	for (const TWeakObjectPtr<AIFStructure>& StructPtr : OwnedStructures)
	{
		if (AIFStructure* const Structure = StructPtr.Get())
		{
			Structure->OnStructureDestroyed.RemoveDynamic(this, &AIFTerritory::HandleRegisteredStructureDestroyed);
		}
	}
	OwnedStructures.Reset();
	ActiveKeep.Reset();
	OverlappingCharacters.Reset();

	if (UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			GS->UnregisterTerritory(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

bool AIFTerritory::ContainsPoint2D(const FVector& WorldLocation) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(WorldLocation);
	return FMath::Abs(Local.X) <= TerritoryHalfExtent.X && FMath::Abs(Local.Y) <= TerritoryHalfExtent.Y;
}

bool AIFTerritory::ContainsOrientedBox2D(const FVector& WorldCenter, const FVector2D& HalfExtents, float YawDegrees) const
{
	const float Rad = FMath::DegreesToRadians(YawDegrees);
	const float CosY = FMath::Cos(Rad);
	const float SinY = FMath::Sin(Rad);

	const FVector AxisX(CosY, SinY, 0.f);
	const FVector AxisY(-SinY, CosY, 0.f);

	const FVector Corners[4] = {
		WorldCenter + AxisX * HalfExtents.X + AxisY * HalfExtents.Y,
		WorldCenter + AxisX * HalfExtents.X - AxisY * HalfExtents.Y,
		WorldCenter - AxisX * HalfExtents.X + AxisY * HalfExtents.Y,
		WorldCenter - AxisX * HalfExtents.X - AxisY * HalfExtents.Y
	};

	for (const FVector& Corner : Corners)
	{
		if (!ContainsPoint2D(Corner))
		{
			return false;
		}
	}
	return true;
}

bool AIFTerritory::HasFriendlyBuildPresence(FGenericTeamId CheckTeamId, const AActor* OptionalExplicitHero) const
{
	const uint8 TargetTeamRaw = CheckTeamId.GetId();
	if (TargetTeamRaw == IFTeamIds::Neutral || TargetTeamRaw == FGenericTeamId::NoTeam.GetId())
	{
		return false;
	}

	if (const AIFBaseCharacter* const ExplicitHero = Cast<AIFBaseCharacter>(OptionalExplicitHero);
		IsValid(ExplicitHero)
		&& ExplicitHero->IsAlive()
		&& ExplicitHero->GetGenericTeamId().GetId() == TargetTeamRaw
		&& ContainsPoint2D(ExplicitHero->GetActorLocation()))
	{
		return true;
	}

	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	TArray<AIFBaseCharacter*> TeamCharacters;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		Registry->GetCharactersForTeam(CheckTeamId, TeamCharacters);
	}

	for (const AIFBaseCharacter* const Char : TeamCharacters)
	{
		if (IsValid(Char)
			&& Char->IsAlive()
			&& Char->GetGenericTeamId().GetId() == TargetTeamRaw
			&& ContainsPoint2D(Char->GetActorLocation()))
		{
			return true;
		}
	}
	return false;
}

FVector AIFTerritory::GetFlagWorldLocation() const
{
	return IsValid(FlagCaptureZone)
		? FlagCaptureZone->GetComponentLocation()
		: GetActorTransform().TransformPosition(FlagLocalOffset);
}

FTransform AIFTerritory::GetHeroRespawnTransform() const
{
	auto IsClearOfOwnedStructures = [this](const FVector& Point) -> bool
	{
		for (const TWeakObjectPtr<AIFStructure>& Ptr : OwnedStructures)
		{
			if (const AIFStructure* const Struct = Ptr.Get(); IsValid(Struct) && Struct->IsStructureAlive())
			{
				if (Struct->GetHorizontalSurfaceDistance(Point) <= 60.f)
				{
					return false;
				}
			}
		}
		return true;
	};

	const FTransform ActorXf = GetActorTransform();
	FVector SelectedPoint = ActorXf.TransformPosition(HeroRespawnLocalOffset);

	if (!IsClearOfOwnedStructures(SelectedPoint))
	{
		const FVector FlagCenter = GetFlagWorldLocation();
		const float Radii[] = { 350.f, 520.f };
		bool bFoundClear = false;
		for (float Radius : Radii)
		{
			for (int32 i = 0; i < 8; ++i)
			{
				const float AngleRad = FMath::DegreesToRadians(i * 45.f);
				const FVector Candidate(
					FlagCenter.X + FMath::Cos(AngleRad) * Radius,
					FlagCenter.Y + FMath::Sin(AngleRad) * Radius,
					SelectedPoint.Z);
				if (ContainsPoint2D(Candidate) && IsClearOfOwnedStructures(Candidate))
				{
					SelectedPoint = Candidate;
					bFoundClear = true;
					break;
				}
			}
			if (bFoundClear)
			{
				break;
			}
		}
	}

	if (const UNavigationSystemV1* const NavSys = UNavigationSystemV1::GetCurrent(GetWorld()))
	{
		FNavLocation Projected;
		if (NavSys->ProjectPointToNavigation(SelectedPoint, Projected, FVector(150.f, 150.f, 200.f)))
		{
			SelectedPoint.X = Projected.Location.X;
			SelectedPoint.Y = Projected.Location.Y;
			SelectedPoint.Z = FMath::Max(SelectedPoint.Z, Projected.Location.Z + 95.f);
		}
	}

	return FTransform(GetActorRotation(), SelectedPoint);
}

bool AIFTerritory::HasActiveKeep() const
{
	const AIFStructure* const Keep = ActiveKeep.Get();
	return IsValid(Keep) && Keep->IsStructureAlive();
}

void AIFTerritory::RegisterStructure(AIFStructure* Structure)
{
	if (!IsValid(Structure) || !Structure->IsStructureAlive())
	{
		return;
	}

	const bool bAlreadyRegistered = OwnedStructures.ContainsByPredicate(
		[Structure](const TWeakObjectPtr<AIFStructure>& Ptr) { return Ptr.Get() == Structure; });
	if (!bAlreadyRegistered)
	{
		OwnedStructures.Add(Structure);
	}

	Structure->SetOwningTerritory(this);
	Structure->OnStructureDestroyed.AddUniqueDynamic(this, &AIFTerritory::HandleRegisteredStructureDestroyed);

	if (Structure->IsKeep())
	{
		ActiveKeep = Structure;
	}
}

void AIFTerritory::UnregisterStructure(AIFStructure* Structure)
{
	if (!IsValid(Structure))
	{
		return;
	}

	Structure->OnStructureDestroyed.RemoveDynamic(this, &AIFTerritory::HandleRegisteredStructureDestroyed);
	OwnedStructures.RemoveAll([Structure](const TWeakObjectPtr<AIFStructure>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Structure;
	});

	if (ActiveKeep.Get() == Structure)
	{
		ActiveKeep.Reset();
	}
}

void AIFTerritory::GetOwnedStructures(TArray<AIFStructure*>& OutStructures) const
{
	OutStructures.Reset();
	for (const TWeakObjectPtr<AIFStructure>& Ptr : OwnedStructures)
	{
		if (AIFStructure* const Structure = Ptr.Get(); IsValid(Structure) && Structure->IsStructureAlive())
		{
			OutStructures.Add(Structure);
		}
	}
}

void AIFTerritory::SetTerritoryOwner(FGenericTeamId NewTeamID, bool bPreserveStructures)
{
	const FGenericTeamId PreviousTeam = TeamID;
	if (PreviousTeam == NewTeamID && bPreserveStructures)
	{
		return;
	}

	TeamID = NewTeamID;

	if (bPreserveStructures)
	{
		for (const TWeakObjectPtr<AIFStructure>& StructPtr : OwnedStructures)
		{
			if (AIFStructure* const Structure = StructPtr.Get(); IsValid(Structure) && Structure->IsStructureAlive())
			{
				Structure->SetGenericTeamId(NewTeamID);
			}
		}
	}

	ApplyFactionVisuals();

	UE_LOG(LogIronField, Log, TEXT("[IF-Territory] %s ownership changed: %u -> %u (preserve=%d)."),
		*GetName(), PreviousTeam.GetId(), NewTeamID.GetId(), bPreserveStructures ? 1 : 0);

	OnTerritoryOwnershipChanged.Broadcast(this, PreviousTeam.GetId(), NewTeamID.GetId());

	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->RefreshAllTeamNetRates();
		}
	}
}

void AIFTerritory::AssignMatchStartOwner(FGenericTeamId NewTeamID)
{
	InitialTeamID = NewTeamID;
	SetTerritoryOwner(NewTeamID, false);
}

void AIFTerritory::SetGenericTeamId(const FGenericTeamId& InTeamID)
{
	SetTerritoryOwner(InTeamID, true);
}

ETeamAttitude::Type AIFTerritory::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(TeamID, IFTeamUtils::GetActorTeamId(&Other));
}

void AIFTerritory::HandleFlagZoneBeginOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32,
	bool,
	const FHitResult&)
{
	AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OtherActor);
	if (!IsValid(Char) || Char->IsDead())
	{
		return;
	}

	OverlappingCharacters.Add(Char);
	StartCaptureTimer();
}

void AIFTerritory::HandleFlagZoneEndOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32)
{
	if (AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OtherActor))
	{
		OverlappingCharacters.Remove(Char);
	}
}

void AIFTerritory::HandleRegisteredStructureDestroyed(AIFStructure* DestroyedStructure, AActor* KillerActor)
{
	// Re-entrancy guard during Keep scorched-earth collapse.
	if (bIsCollapsingTerritory || !IsValid(DestroyedStructure))
	{
		return;
	}

	const bool bWasKeep = DestroyedStructure->IsKeep() || (ActiveKeep.Get() == DestroyedStructure);
	UnregisterStructure(DestroyedStructure);

	if (!bWasKeep)
	{
		return;
	}

	const FGenericTeamId LostKeepTeam = (TeamID.GetId() != IFTeamIds::Neutral)
		? TeamID
		: DestroyedStructure->GetGenericTeamId();

	// Method B — Violent Keep Destruction: snapshot OwnedStructures and guard re-entrancy because
	// CollapseStructure() fires EndPlay -> UnregisterStructure() while iterating.
	bIsCollapsingTerritory = true;

	const TArray<TWeakObjectPtr<AIFStructure>> Snapshot = OwnedStructures;
	OwnedStructures.Reset();
	ActiveKeep.Reset();

	for (const TWeakObjectPtr<AIFStructure>& StructPtr : Snapshot)
	{
		if (AIFStructure* const Remaining = StructPtr.Get(); IsValid(Remaining) && Remaining->IsStructureAlive())
		{
			Remaining->OnStructureDestroyed.RemoveDynamic(this, &AIFTerritory::HandleRegisteredStructureDestroyed);
			Remaining->CollapseStructure(KillerActor);
		}
	}

	bIsCollapsingTerritory = false;

	FGenericTeamId KillerTeam = IFTeamUtils::GetActorTeamId(KillerActor);
	if (KillerTeam == FGenericTeamId::NoTeam || KillerTeam == TeamID)
	{
		KillerTeam = FGenericTeamId(IFTeamIds::Neutral);
	}

	CaptureProgress = 0.f;
	CapturingTeamID = FGenericTeamId(IFTeamIds::Neutral);
	SetCaptureState(EIFTerritoryCaptureState::Idle);
	OnCaptureProgressChanged.Broadcast(this, CaptureState, CapturingTeamID.GetId(), CaptureProgress);
	SetTerritoryOwner(KillerTeam, /*bPreserveStructures*/ false);

	if (UWorld* const World = GetWorld())
	{
		if (AIFGameMode* const GM = World->GetAuthGameMode<AIFGameMode>())
		{
			GM->NotifyKeepDestroyed(LostKeepTeam);
		}
	}
}

void AIFTerritory::StartCaptureTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	if (!World->GetTimerManager().IsTimerActive(CaptureTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			CaptureTimerHandle,
			this,
			&AIFTerritory::TickFlagCapture,
			FMath::Max(0.02f, CaptureTickIntervalSeconds),
			true);
	}
}

void AIFTerritory::StopCaptureTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CaptureTimerHandle);
	}
}

void AIFTerritory::TickFlagCapture()
{
	// Prune invalid or dead characters so corpses never capture or contest.
	TMap<uint8, int32> CountsByTeam;
	for (auto It = OverlappingCharacters.CreateIterator(); It; ++It)
	{
		const AIFBaseCharacter* const Char = It->Get();
		if (!IsValid(Char) || Char->IsDead())
		{
			It.RemoveCurrent();
			continue;
		}

		const uint8 CharTeam = Char->GetGenericTeamId().GetId();
		if (CharTeam == IFTeamIds::Neutral)
		{
			continue;
		}
		int32& TeamCount = CountsByTeam.FindOrAdd(CharTeam);
		++TeamCount;
	}

	int32 Top1Count = 0;
	int32 Top2Count = 0;
	uint8 TopTeamRaw = IFTeamIds::Neutral;
	for (const TPair<uint8, int32>& Pair : CountsByTeam)
	{
		if (Pair.Value > Top1Count)
		{
			Top2Count = Top1Count;
			Top1Count = Pair.Value;
			TopTeamRaw = Pair.Key;
		}
		else if (Pair.Value > Top2Count)
		{
			Top2Count = Pair.Value;
		}
	}

	const float Dt = FMath::Max(0.02f, CaptureTickIntervalSeconds);
	const float PrevProgress = CaptureProgress;
	const EIFTerritoryCaptureState PrevState = CaptureState;
	const FGenericTeamId PrevCapturingTeam = CapturingTeamID;

	// Dominant-Side Majority Rule:
	// - Equal non-zero counts -> Contested (progress frozen, dominant color kept visible).
	// - Strictly greater count -> Dominant team drains rival progress to 0 first, then fills.
	// - Empty -> Decays back to 0 and shuts down timer (Zero Idle Tick).
	if (Top1Count > 0 && Top1Count == Top2Count)
	{
		SetCaptureState(EIFTerritoryCaptureState::Contested);
		if (CaptureState != PrevState)
		{
			UpdateFlagRingMaterial();
			OnCaptureProgressChanged.Broadcast(this, CaptureState, CapturingTeamID.GetId(), CaptureProgress);
		}
		return;
	}

	FGenericTeamId DominantTeam = FGenericTeamId(IFTeamIds::Neutral);
	if (Top1Count > Top2Count)
	{
		DominantTeam = FGenericTeamId(TopTeamRaw);
	}

	const bool bIsHostileDominant = (DominantTeam != FGenericTeamId::NoTeam) && (DominantTeam != TeamID);
	if (bIsHostileDominant)
	{
		const float FillRate = 1.f / FMath::Max(1.f, FlagCaptureDurationSeconds);

		// Drain rival team's partial progress to 0 before filling for the new dominant team.
		if (CaptureProgress > 0.f && CapturingTeamID != DominantTeam)
		{
			CaptureProgress = FMath::Max(0.f, CaptureProgress - (FillRate * Dt));
			SetCaptureState(EIFTerritoryCaptureState::Decaying);
			if (CaptureProgress <= KINDA_SMALL_NUMBER)
			{
				CaptureProgress = 0.f;
				CapturingTeamID = DominantTeam;
			}
		}
		else
		{
			CapturingTeamID = DominantTeam;
			CaptureProgress = FMath::Clamp(CaptureProgress + (FillRate * Dt), 0.f, 1.f);
			SetCaptureState(EIFTerritoryCaptureState::Capturing);

			if (CaptureProgress >= 1.f - KINDA_SMALL_NUMBER)
			{
				CaptureProgress = 0.f;
				CapturingTeamID = FGenericTeamId(IFTeamIds::Neutral);
				SetCaptureState(EIFTerritoryCaptureState::Idle);
				// Method A — Peaceful Flag Capture: preserves all surviving structures intact.
				SetTerritoryOwner(DominantTeam, /*bPreserveStructures*/ true);
				UpdateFlagRingMaterial();
				OnCaptureProgressChanged.Broadcast(this, CaptureState, CapturingTeamID.GetId(), CaptureProgress);
				if (OverlappingCharacters.IsEmpty())
				{
					StopCaptureTimer();
				}
				return;
			}
		}
	}
	else if (CaptureProgress > 0.f)
	{
		CaptureProgress = FMath::Max(0.f, CaptureProgress - (FlagDecayRatePerSecond * Dt));
		if (CaptureProgress <= KINDA_SMALL_NUMBER)
		{
			CaptureProgress = 0.f;
			CapturingTeamID = FGenericTeamId(IFTeamIds::Neutral);
			SetCaptureState(EIFTerritoryCaptureState::Idle);
		}
		else
		{
			SetCaptureState(EIFTerritoryCaptureState::Decaying);
		}
	}
	else
	{
		CapturingTeamID = FGenericTeamId(IFTeamIds::Neutral);
		SetCaptureState(EIFTerritoryCaptureState::Idle);
	}

	if (!FMath::IsNearlyEqual(PrevProgress, CaptureProgress)
		|| PrevState != CaptureState
		|| PrevCapturingTeam != CapturingTeamID)
	{
		UpdateFlagRingMaterial();
		OnCaptureProgressChanged.Broadcast(this, CaptureState, CapturingTeamID.GetId(), CaptureProgress);
	}

	// Zero Idle Tick: shut down timer when zone is empty and no progress remains.
	if (OverlappingCharacters.IsEmpty() && CaptureProgress <= 0.f)
	{
		StopCaptureTimer();
	}
}

void AIFTerritory::SetCaptureState(EIFTerritoryCaptureState NewState)
{
	CaptureState = NewState;
}

void AIFTerritory::UpdatePerimeterGeometry()
{
	const float HX = FMath::Max(100.f, TerritoryHalfExtent.X);
	const float HY = FMath::Max(100.f, TerritoryHalfExtent.Y);
	const float ThicknessScale = FMath::Max(0.05f, BorderThickness / 100.f);
	const float BorderHeightScale = 0.06f;
	const float BorderZ = 3.f;

	if (IsValid(BorderNorth))
	{
		BorderNorth->SetRelativeLocation(FVector(HX, 0.f, BorderZ));
		BorderNorth->SetRelativeScale3D(FVector(ThicknessScale, (HY * 2.f) / 100.f, BorderHeightScale));
		BorderNorth->SetVisibility(bShowSquareBorderBars);
		BorderNorth->SetHiddenInGame(!bShowSquareBorderBars);
	}
	if (IsValid(BorderSouth))
	{
		BorderSouth->SetRelativeLocation(FVector(-HX, 0.f, BorderZ));
		BorderSouth->SetRelativeScale3D(FVector(ThicknessScale, (HY * 2.f) / 100.f, BorderHeightScale));
		BorderSouth->SetVisibility(bShowSquareBorderBars);
		BorderSouth->SetHiddenInGame(!bShowSquareBorderBars);
	}
	if (IsValid(BorderEast))
	{
		BorderEast->SetRelativeLocation(FVector(0.f, HY, BorderZ));
		BorderEast->SetRelativeScale3D(FVector((HX * 2.f) / 100.f, ThicknessScale, BorderHeightScale));
		BorderEast->SetVisibility(bShowSquareBorderBars);
		BorderEast->SetHiddenInGame(!bShowSquareBorderBars);
	}
	if (IsValid(BorderWest))
	{
		BorderWest->SetRelativeLocation(FVector(0.f, -HY, BorderZ));
		BorderWest->SetRelativeScale3D(FVector((HX * 2.f) / 100.f, ThicknessScale, BorderHeightScale));
		BorderWest->SetVisibility(bShowSquareBorderBars);
		BorderWest->SetHiddenInGame(!bShowSquareBorderBars);
	}

	if (IsValid(FlagCaptureZone))
	{
		FlagCaptureZone->SetRelativeLocation(FlagLocalOffset);
		FlagCaptureZone->SetSphereRadius(FlagCaptureRadius);
	}

	if (IsValid(FlagZoneRingMesh))
	{
		const float RingScale = FMath::Max(0.5f, (FlagCaptureRadius * 2.f) / 100.f);
		FlagZoneRingMesh->SetRelativeLocation(FVector(0.f, 0.f, 4.f));
		FlagZoneRingMesh->SetRelativeScale3D(FVector(RingScale, RingScale, 0.04f));
	}
}

void AIFTerritory::ApplyFactionVisuals()
{
	UMaterialInterface* BorderMat = nullptr;
	UMaterialInterface* FlagMat = nullptr;

	if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
	{
		const FIFFactionConfig& Config = Registry->GetFactionConfig(TeamID);
		BorderMat = Config.TerritoryBorderMaterial.Get();
		FlagMat = Config.TerritoryFlagMaterial.Get();
	}

	if (IsValid(BorderMat))
	{
		UStaticMeshComponent* const BorderMeshes[] = { BorderNorth, BorderSouth, BorderEast, BorderWest };
		for (UStaticMeshComponent* const MeshComp : BorderMeshes)
		{
			if (IsValid(MeshComp))
			{
				MeshComp->SetMaterial(0, BorderMat);
			}
		}
	}

	UMaterialInterface* const ResolvedFlagMat = IsValid(FlagMat) ? FlagMat : BorderMat;
	if (IsValid(FlagBannerMesh) && IsValid(ResolvedFlagMat))
	{
		FlagBannerMesh->SetMaterial(0, ResolvedFlagMat);
	}

	EnsureFlagRingMID();
	if (IsValid(FlagRingMID))
	{
		UpdateFlagRingMaterial();
	}
	else if (IsValid(FlagZoneRingMesh) && IsValid(BorderMat))
	{
		FlagZoneRingMesh->SetMaterial(0, BorderMat);
	}
}

void AIFTerritory::EnsureFlagRingMID()
{
	if (IsValid(FlagRingMID) || !IsValid(FlagZoneRingMesh))
	{
		return;
	}

	UMaterialInterface* RingMat = FlagCaptureRingMaterial.Get();
	if (!IsValid(RingMat))
	{
		RingMat = FlagZoneRingMesh->GetMaterial(0);
	}

	if (UMaterialInstanceDynamic* const ExistingMID = Cast<UMaterialInstanceDynamic>(RingMat))
	{
		FlagRingMID = ExistingMID;
		return;
	}

	if (IsValid(RingMat))
	{
		FlagRingMID = UMaterialInstanceDynamic::Create(RingMat, this);
		if (IsValid(FlagRingMID))
		{
			FlagZoneRingMesh->SetMaterial(0, FlagRingMID);
		}
	}
}

void AIFTerritory::UpdateFlagRingMaterial()
{
	EnsureFlagRingMID();
	if (!IsValid(FlagRingMID))
	{
		return;
	}

	const FLinearColor OwnerColor = GetTeamRingColor(TeamID);
	const FLinearColor FillColor = (CapturingTeamID != FGenericTeamId::NoTeam)
		? GetTeamRingColor(CapturingTeamID)
		: OwnerColor;

	FlagRingMID->SetScalarParameterValue(TEXT("CaptureProgress"), FMath::Clamp(CaptureProgress, 0.f, 1.f));
	FlagRingMID->SetVectorParameterValue(TEXT("BaseRingColor"), OwnerColor);
	FlagRingMID->SetVectorParameterValue(TEXT("FillRingColor"), FillColor);
	FlagRingMID->SetScalarParameterValue(TEXT("IsContested"), (CaptureState == EIFTerritoryCaptureState::Contested) ? 1.f : 0.f);
}

FLinearColor AIFTerritory::GetTeamRingColor(FGenericTeamId InTeamID) const
{
	if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
	{
		return Registry->GetFactionConfig(InTeamID).TerritoryRingColor;
	}
	return FallbackRingColor;
}

void AIFTerritory::RequestTerritoryAssets()
{
	TArray<FSoftObjectPath> AssetPaths;
	if (!FlagCaptureRingMaterial.IsNull())
	{
		AssetPaths.AddUnique(FlagCaptureRingMaterial.ToSoftObjectPath());
	}

	if (AssetPaths.IsEmpty())
	{
		return;
	}

	TerritoryAssetsLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetPaths,
		FStreamableDelegate::CreateUObject(this, &AIFTerritory::HandleTerritoryAssetsLoaded));
}

void AIFTerritory::HandleTerritoryAssetsLoaded()
{
	ApplyFactionVisuals();
}

void AIFTerritory::DiscoverPrePlacedStructures()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	for (TActorIterator<AIFStructure> It(World); It; ++It)
	{
		AIFStructure* const Structure = *It;
		if (IsValid(Structure) && Structure->IsStructureAlive() && ContainsPoint2D(Structure->GetActorLocation()))
		{
			if (Structure->GetGenericTeamId() != TeamID)
			{
				UE_LOG(LogIronField, Warning, TEXT("[IF-Territory] Pre-placed %s (Team %u) inside %s (Team %u) has mismatched team."),
					*Structure->GetName(), Structure->GetGenericTeamId().GetId(), *GetName(), TeamID.GetId());
			}
			RegisterStructure(Structure);
		}
	}
}
