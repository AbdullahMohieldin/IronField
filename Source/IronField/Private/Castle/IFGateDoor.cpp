#include "Castle/IFGateDoor.h"

#include "AI/NavigationSystemBase.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFGameTypes.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "NavAreas/NavArea_Null.h"
#include "TimerManager.h"

namespace
{
	const FName TagGateDoorway(TEXT("GateDoorway"));
}

AIFGateDoor::AIFGateDoor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(StructureRoot);
	InteractionBox->InitBoxExtent(FVector(120.f, 110.f, 130.f));
	InteractionBox->SetRelativeLocation(FVector(0.f, 0.f, 130.f));
	InteractionBox->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	InteractionBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionBox->SetGenerateOverlapEvents(true);
	InteractionBox->SetCanEverAffectNavigation(false);
	InteractionBox->bDynamicObstacle = false;

	LeftDoorPivot = CreateDefaultSubobject<USceneComponent>(TEXT("LeftDoorPivot"));
	LeftDoorPivot->SetupAttachment(VisualRoot);
	// Pivot offset (±90 cm closed) and leaf mesh transforms/scales are authored in BP_Structure_Gate.

	LeftDoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftDoorMesh"));
	LeftDoorMesh->SetupAttachment(LeftDoorPivot);
	LeftDoorMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	LeftDoorMesh->SetGenerateOverlapEvents(false);
	LeftDoorMesh->SetCanEverAffectNavigation(false);

	RightDoorPivot = CreateDefaultSubobject<USceneComponent>(TEXT("RightDoorPivot"));
	RightDoorPivot->SetupAttachment(VisualRoot);

	RightDoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightDoorMesh"));
	RightDoorMesh->SetupAttachment(RightDoorPivot);
	RightDoorMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	RightDoorMesh->SetGenerateOverlapEvents(false);
	RightDoorMesh->SetCanEverAffectNavigation(false);
}

void AIFGateDoor::OnConstruction(const FTransform& Transform)
{
	EnsureDoorLeafMeshes();
	Super::OnConstruction(Transform);
	ApplyDoorLeafPose(bIsGateOpen ? 1.f : 0.f);
}

void AIFGateDoor::BeginPlay()
{
	EnsureDoorLeafMeshes();
	Super::BeginPlay();

	CurrentOpenAlpha = TargetOpenAlpha = bIsGateOpen ? 1.f : 0.f;
	ApplyDoorLeafPose(CurrentOpenAlpha);
	ApplyGatePassability(bIsGateOpen);
	if (UIFUnitCrowdSubsystem* Crowd = GetWorld()->GetSubsystem<UIFUnitCrowdSubsystem>())
	{
		Crowd->RegisterGate(this);
	}
}

void AIFGateDoor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CloseRetryTimerHandle);
		if (UIFUnitCrowdSubsystem* Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>())
		{
			Crowd->UnregisterGate(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

bool AIFGateDoor::IsFootprintColliderBox(const UBoxComponent* Box) const
{
	return Box != InteractionBox && Super::IsFootprintColliderBox(Box);
}

bool AIFGateDoor::IsProtectedQueryPrimitive(const UPrimitiveComponent* Prim) const
{
	return Prim == InteractionBox;
}

bool AIFGateDoor::IsAuxiliaryVisualComponent(const UStaticMeshComponent* MeshComp) const
{
	return MeshComp == LeftDoorMesh || MeshComp == RightDoorMesh;
}

void AIFGateDoor::GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const
{
	Super::GatherStructureAssetPaths(OutAssetPaths);
	if (IsValid(DoorLeafMeshHard))
	{
		OutAssetPaths.AddUnique(FSoftObjectPath(DoorLeafMeshHard->GetPathName()));
	}
}

void AIFGateDoor::EnsureDoorLeafMeshes()
{
	UStaticMesh* const LeafAsset = DoorLeafMeshHard;
	if (!IsValid(LeafAsset))
	{
		return;
	}

	if (IsValid(LeftDoorMesh) && LeftDoorMesh->GetStaticMesh() != LeafAsset)
	{
		LeftDoorMesh->SetStaticMesh(LeafAsset);
	}
	if (IsValid(RightDoorMesh) && RightDoorMesh->GetStaticMesh() != LeafAsset)
	{
		RightDoorMesh->SetStaticMesh(LeafAsset);
	}
}

bool AIFGateDoor::IsDoorwayBlockerBox(const UBoxComponent* Box) const
{
	if (!IsValid(Box))
	{
		return false;
	}
	if (Box->ComponentHasTag(TagGateDoorway))
	{
		return true;
	}
	// Fallback for legacy Blueprint-authored boxes without Role tags: center box near X=0 is the doorway.
	return FootprintCollisionBoxes.Num() <= 1 || FMath::Abs(Box->GetRelativeLocation().X) < 30.f;
}

const UBoxComponent* AIFGateDoor::GetDoorwayBox() const
{
	for (const UBoxComponent* Box : FootprintCollisionBoxes)
	{
		if (IsDoorwayBlockerBox(Box))
		{
			return Box;
		}
	}
	return nullptr;
}

void AIFGateDoor::ToggleGateOpen()
{
	SetGateOpen(!bIsGateOpen);
}

void AIFGateDoor::SetGateOpen(bool bNewOpen)
{
	if (!IsStructureAlive() || !IsStructureActive())
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CloseRetryTimerHandle);
	}

	if (bIsGateOpen == bNewOpen)
	{
		return;
	}

	if (!bNewOpen && HasBlockingPawnsInDoorway())
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				CloseRetryTimerHandle,
				this,
				&AIFGateDoor::RetryCloseWhenClear,
				0.2f,
				false);
		}
		return;
	}

	bIsGateOpen = bNewOpen;
	TargetOpenAlpha = bIsGateOpen ? 1.f : 0.f;
	ApplyGatePassability(bIsGateOpen);
	SetActorTickEnabled(true);
}

void AIFGateDoor::RetryCloseWhenClear()
{
	if (IsStructureAlive() && bIsGateOpen)
	{
		SetGateOpen(false);
	}
}

bool AIFGateDoor::HasBlockingPawnsInDoorway() const
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	const FCollisionObjectQueryParams PawnParams(ECC_Pawn);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFGateDoorCloseCheck), false);
	QueryParams.AddIgnoredActor(this);

	auto CheckBox = [&](const UBoxComponent* Box) -> bool
	{
		if (!IsValid(Box))
		{
			return false;
		}
		return World->OverlapAnyTestByObjectType(
			Box->GetComponentLocation(),
			Box->GetComponentQuat(),
			PawnParams,
			FCollisionShape::MakeBox(Box->GetScaledBoxExtent()),
			QueryParams);
	};

	for (const UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		if (IsDoorwayBlockerBox(Box) && CheckBox(Box))
		{
			return true;
		}
	}
	return false;
}

void AIFGateDoor::ApplyGatePassability(bool bOpen)
{
	const bool bAlive = IsStructureAlive();
	const bool bShouldBlockDoorway = !bOpen && bAlive;

	auto ConfigureDoorLeafCollision = [](UStaticMeshComponent* LeafMesh, bool bBlock)
	{
		if (!IsValid(LeafMesh))
		{
			return;
		}
		if (!bBlock)
		{
			LeafMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			LeafMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			LeafMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			LeafMesh->SetGenerateOverlapEvents(false);
			LeafMesh->SetCanEverAffectNavigation(false);
		}
		else
		{
			LeafMesh->SetCollisionObjectType(IFCollision::Damageable);
			LeafMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			LeafMesh->SetCollisionResponseToAllChannels(ECR_Block);
			LeafMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			LeafMesh->SetGenerateOverlapEvents(false);
			LeafMesh->SetCanEverAffectNavigation(true);
		}
		FNavigationSystem::UpdateComponentData(*LeafMesh);
	};

	auto ConfigureDoorwayNavBox = [](UBoxComponent* Box, bool bBlockNav)
	{
		if (!IsValid(Box))
		{
			return;
		}
		// Never block Pawn/WorldStatic movement physics with legacy FootprintBox_*; use purely for NavMesh seal + doorway queries.
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Box->SetGenerateOverlapEvents(false);
		Box->bDynamicObstacle = bBlockNav;
		Box->SetAreaClassOverride(bBlockNav ? UNavArea_Null::StaticClass() : nullptr);
		Box->SetCanEverAffectNavigation(bBlockNav);
		FNavigationSystem::UpdateComponentData(*Box);
	};

	// Door leaf UCX meshes block the gate tunnel when closed and clear completely when open.
	ConfigureDoorLeafCollision(LeftDoorMesh, bShouldBlockDoorway);
	ConfigureDoorLeafCollision(RightDoorMesh, bShouldBlockDoorway);

	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		const bool bBlockDoorwayNav = IsDoorwayBlockerBox(Box) && bShouldBlockDoorway;
		ConfigureDoorwayNavBox(Box, bBlockDoorwayNav);
	}

	FNavigationSystem::UpdateActorAndComponentData(*this);
}

bool AIFGateDoor::CanInteract(AActor* Interactor) const
{
	if (!IsStructureAlive() || !IsStructureActive() || !IsValid(Interactor))
	{
		return false;
	}

	if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(Interactor); IsValid(BaseChar) && BaseChar->IsDead())
	{
		return false;
	}

	return IFTeamUtils::AreFriendly(Interactor, this);
}

void AIFGateDoor::Interact(AActor* Interactor)
{
	if (CanInteract(Interactor))
	{
		ToggleGateOpen();
	}
}

FText AIFGateDoor::GetInteractPromptText(AActor*) const
{
	return bIsGateOpen
		? NSLOCTEXT("IronFieldTactical", "PromptCloseGate", "Close Gate")
		: NSLOCTEXT("IronFieldTactical", "PromptOpenGate", "Open Gate");
}

void AIFGateDoor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const float Rate = 1.f / FMath::Max(0.05f, SlideDurationSeconds);
	CurrentOpenAlpha = FMath::FInterpConstantTo(CurrentOpenAlpha, TargetOpenAlpha, DeltaSeconds, Rate);

	const float EasedAlpha = FMath::InterpEaseInOut(0.f, 1.f, CurrentOpenAlpha, 2.f);
	ApplyDoorLeafPose(EasedAlpha);

	if (FMath::IsNearlyEqual(CurrentOpenAlpha, TargetOpenAlpha, 0.001f))
	{
		CurrentOpenAlpha = TargetOpenAlpha;
		ApplyDoorLeafPose(TargetOpenAlpha);
		if (!WantsActorTick())
		{
			SetActorTickEnabled(false);
		}
	}
}

void AIFGateDoor::ApplyDoorLeafPose(float Alpha)
{
	if (bUseHingedSwing)
	{
		const float SwingYaw = OpenSwingAngleDegrees * Alpha;
		if (IsValid(LeftDoorPivot))
		{
			LeftDoorPivot->SetRelativeLocation(FVector(-DoorHingeOffsetXCm, DoorPivotOffsetYCm, 0.f));
			LeftDoorPivot->SetRelativeRotation(FRotator(0.f, -SwingYaw, 0.f));
		}
		if (IsValid(RightDoorPivot))
		{
			RightDoorPivot->SetRelativeLocation(FVector(DoorHingeOffsetXCm, DoorPivotOffsetYCm, 0.f));
			RightDoorPivot->SetRelativeRotation(FRotator(0.f, SwingYaw, 0.f));
		}
		return;
	}

	const float OffsetX = ClosedDoorOffsetXCm + OpenSlideDistanceCm * Alpha;
	if (IsValid(LeftDoorPivot))
	{
		LeftDoorPivot->SetRelativeLocation(FVector(-OffsetX, DoorPivotOffsetYCm, 0.f));
		LeftDoorPivot->SetRelativeRotation(FRotator::ZeroRotator);
	}
	if (IsValid(RightDoorPivot))
	{
		RightDoorPivot->SetRelativeLocation(FVector(OffsetX, DoorPivotOffsetYCm, 0.f));
		RightDoorPivot->SetRelativeRotation(FRotator::ZeroRotator);
	}
}

void AIFGateDoor::OnStructureActivated()
{
	Super::OnStructureActivated();
	ApplyGatePassability(bIsGateOpen);
}

void AIFGateDoor::OnStructureDestroyedFeedback()
{
	SetActorTickEnabled(false);
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CloseRetryTimerHandle);
		if (UIFUnitCrowdSubsystem* Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>())
		{
			Crowd->UnregisterGate(this);
		}
	}
	if (IsValid(InteractionBox))
	{
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		InteractionBox->SetGenerateOverlapEvents(false);
	}
	if (IsValid(LeftDoorMesh))
	{
		LeftDoorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		LeftDoorMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		LeftDoorMesh->SetCanEverAffectNavigation(false);
		LeftDoorMesh->SetVisibility(false, true);
		FNavigationSystem::UpdateComponentData(*LeftDoorMesh);
	}
	if (IsValid(RightDoorMesh))
	{
		RightDoorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		RightDoorMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		RightDoorMesh->SetCanEverAffectNavigation(false);
		RightDoorMesh->SetVisibility(false, true);
		FNavigationSystem::UpdateComponentData(*RightDoorMesh);
	}
	FNavigationSystem::UpdateActorAndComponentData(*this);
}
