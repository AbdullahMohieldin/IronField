#include "Castle/IFGateDoor.h"

#include "AI/NavigationSystemBase.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFGameTypes.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "NavAreas/NavArea_Null.h"
#include "TimerManager.h"

AIFGateDoor::AIFGateDoor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(BoundsCollision);
	InteractionBox->InitBoxExtent(FVector(100.f, 75.f, 115.f));
	InteractionBox->SetRelativeLocation(FVector(0.f, 0.f, 115.f));
	InteractionBox->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	InteractionBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionBox->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Overlap);
	InteractionBox->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Overlap);
	InteractionBox->SetGenerateOverlapEvents(true);
	InteractionBox->SetCanEverAffectNavigation(false);
	InteractionBox->bDynamicObstacle = false;

	LeftDoorPivot = CreateDefaultSubobject<USceneComponent>(TEXT("LeftDoorPivot"));
	LeftDoorPivot->SetupAttachment(VisualRoot);
	LeftDoorPivot->SetRelativeLocation(FVector(-87.5f, 0.f, 0.f));

	LeftDoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftDoorMesh"));
	LeftDoorMesh->SetupAttachment(LeftDoorPivot);
	LeftDoorMesh->SetRelativeLocation(FVector(87.5f, 0.f, 0.f));
	LeftDoorMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	LeftDoorMesh->SetGenerateOverlapEvents(false);
	LeftDoorMesh->SetCanEverAffectNavigation(false);

	RightDoorPivot = CreateDefaultSubobject<USceneComponent>(TEXT("RightDoorPivot"));
	RightDoorPivot->SetupAttachment(VisualRoot);
	RightDoorPivot->SetRelativeLocation(FVector(87.5f, 0.f, 0.f));

	RightDoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightDoorMesh"));
	RightDoorMesh->SetupAttachment(RightDoorPivot);
	RightDoorMesh->SetRelativeLocation(FVector(-87.5f, 0.f, 0.f));
	RightDoorMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	RightDoorMesh->SetGenerateOverlapEvents(false);
	RightDoorMesh->SetCanEverAffectNavigation(false);
}

void AIFGateDoor::BeginPlay()
{
	Super::BeginPlay();

	ApplyDoorLeafYaw(bIsGateOpen ? 1.f : 0.f);
	ApplyGatePassability(bIsGateOpen);
}

void AIFGateDoor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CloseRetryTimerHandle);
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

void AIFGateDoor::ToggleGateOpen()
{
	SetGateOpen(!bIsGateOpen);
}

void AIFGateDoor::SetGateOpen(bool bNewOpen)
{
	if (!IsStructureAlive())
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

	const FCollisionObjectQueryParams PawnParams = IFCollision::MakePawnObjectQueryParams();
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
			FCollisionShape::MakeBox(Box->GetUnscaledBoxExtent()),
			QueryParams);
	};

	if (!FootprintCollisionBoxes.IsEmpty())
	{
		for (const UBoxComponent* const Box : FootprintCollisionBoxes)
		{
			if (CheckBox(Box))
			{
				return true;
			}
		}
		return false;
	}

	return CheckBox(BoundsCollision);
}

void AIFGateDoor::ApplyGatePassability(bool bOpen)
{
	const bool bShouldBlock = !bOpen && IsStructureAlive();

	auto ConfigureDoorLeafVisual = [](UStaticMeshComponent* LeafMesh)
	{
		if (!IsValid(LeafMesh))
		{
			return;
		}
		LeafMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		LeafMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		LeafMesh->SetGenerateOverlapEvents(false);
		LeafMesh->SetCanEverAffectNavigation(false);
	};

	auto ConfigureGateBlockerBox = [](UBoxComponent* Box, bool bBlock)
	{
		if (!IsValid(Box))
		{
			return;
		}
		if (!bBlock)
		{
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->bDynamicObstacle = false;
			Box->SetAreaClassOverride(nullptr);
			Box->SetCanEverAffectNavigation(false);
		}
		else
		{
			Box->SetCollisionObjectType(IFCollision::Damageable);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			Box->bDynamicObstacle = true;
			Box->SetAreaClassOverride(UNavArea_Null::StaticClass());
			Box->SetCanEverAffectNavigation(true);
		}
	};

	// Door leaf meshes stay purely visual so swinging them open never obstructs the archway or NavMesh.
	ConfigureDoorLeafVisual(LeftDoorMesh);
	ConfigureDoorLeafVisual(RightDoorMesh);

	if (!FootprintCollisionBoxes.IsEmpty())
	{
		ConfigureGateBlockerBox(BoundsCollision, false);
		for (UBoxComponent* const Box : FootprintCollisionBoxes)
		{
			ConfigureGateBlockerBox(Box, bShouldBlock);
		}
	}
	else
	{
		ConfigureGateBlockerBox(BoundsCollision, bShouldBlock);
	}

	FNavigationSystem::UpdateActorAndComponentData(*this);
}

bool AIFGateDoor::CanInteract(AActor* Interactor) const
{
	if (!IsStructureAlive() || !IsValid(Interactor))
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
		? NSLOCTEXT("IronFieldTactical", "PromptCloseGate", "[E] Close Gate")
		: NSLOCTEXT("IronFieldTactical", "PromptOpenGate", "[E] Open Gate");
}

void AIFGateDoor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const float Rate = 1.f / FMath::Max(0.05f, SwingDurationSeconds);
	CurrentOpenAlpha = FMath::FInterpConstantTo(CurrentOpenAlpha, TargetOpenAlpha, DeltaSeconds, Rate);

	const float EasedAlpha = FMath::InterpEaseInOut(0.f, 1.f, CurrentOpenAlpha, 2.f);
	ApplyDoorLeafYaw(EasedAlpha);

	if (FMath::IsNearlyEqual(CurrentOpenAlpha, TargetOpenAlpha, 0.001f))
	{
		CurrentOpenAlpha = TargetOpenAlpha;
		ApplyDoorLeafYaw(TargetOpenAlpha);
		SetActorTickEnabled(false);
	}
}

void AIFGateDoor::ApplyDoorLeafYaw(float Alpha)
{
	const float YawAngle = OpenAngleDegrees * Alpha;
	if (IsValid(LeftDoorPivot))
	{
		LeftDoorPivot->SetRelativeRotation(FRotator(0.f, YawAngle, 0.f));
	}
	if (IsValid(RightDoorPivot))
	{
		RightDoorPivot->SetRelativeRotation(FRotator(0.f, -YawAngle, 0.f));
	}
}

void AIFGateDoor::OnStructureDestroyedFeedback()
{
	SetActorTickEnabled(false);
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CloseRetryTimerHandle);
	}
	if (IsValid(InteractionBox))
	{
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		InteractionBox->SetGenerateOverlapEvents(false);
	}
	if (IsValid(LeftDoorMesh))
	{
		LeftDoorMesh->SetVisibility(false, true);
	}
	if (IsValid(RightDoorMesh))
	{
		RightDoorMesh->SetVisibility(false, true);
	}
}
