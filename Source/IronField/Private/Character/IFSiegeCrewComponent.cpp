#include "Character/IFSiegeCrewComponent.h"

#include "AI/IFUnitAIController.h"
#include "AI/IFWorkerAIController.h"
#include "AIController.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Siege/IFSiegeEngine.h"
#include "TimerManager.h"

UIFSiegeCrewComponent::UIFSiegeCrewComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// Default 4 open-air push slots in 1 neat symmetric row behind the rear push-bar (facing +X).
	LocalCrewSlotOffsets = {
		FVector(-265.f, -120.f, 0.f),
		FVector(-265.f,  -40.f, 0.f),
		FVector(-265.f,   40.f, 0.f),
		FVector(-265.f,  120.f, 0.f)
	};
}

void UIFSiegeCrewComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseAllCrew();
	Super::EndPlay(EndPlayReason);
}

bool UIFSiegeCrewComponent::IsEligibleCrewUnit(const AIFUnitCharacter* Unit) const
{
	const AActor* const Owner = GetOwner();
	if (!IsValid(Owner) || !IsValid(Unit) || !Unit->IsAlive() || Unit == Owner)
	{
		return false;
	}
	if (!IFTeamUtils::AreFriendly(Owner, Unit))
	{
		return false;
	}
	// Strictly Melee-only infantry may operate siege engines.
	return Unit->GetUnitRole() == EIFUnitRole::Melee;
}

int32 UIFSiegeCrewComponent::FindFirstOpenSlotIndex() const
{
	for (int32 SlotIdx = 0; SlotIdx < LocalCrewSlotOffsets.Num(); ++SlotIdx)
	{
		const bool bTaken = AssignedCrew.ContainsByPredicate([SlotIdx](const FCrewSlotAssignment& Entry)
		{
			return Entry.SlotIndex == SlotIdx && Entry.Unit.IsValid();
		});
		if (!bTaken)
		{
			return SlotIdx;
		}
	}
	return INDEX_NONE;
}

bool UIFSiegeCrewComponent::HasOpenSlot() const
{
	return FindFirstOpenSlotIndex() != INDEX_NONE;
}

bool UIFSiegeCrewComponent::IsUnitAssigned(const AIFUnitCharacter* Unit) const
{
	if (!Unit)
	{
		return false;
	}
	return AssignedCrew.ContainsByPredicate([Unit](const FCrewSlotAssignment& Entry)
	{
		return Entry.Unit.Get() == Unit;
	});
}

bool UIFSiegeCrewComponent::AssignCrewUnit(AIFUnitCharacter* Unit)
{
	PruneInvalidCrew();
	if (!IsEligibleCrewUnit(Unit))
	{
		return false;
	}
	if (IsUnitAssigned(Unit))
	{
		return true;
	}

	const int32 SlotIdx = FindFirstOpenSlotIndex();
	if (SlotIdx == INDEX_NONE)
	{
		return false;
	}

	// Detach cleanly from any previous siege engine first.
	Unit->DetachFromSiegeCrew();

	FCrewSlotAssignment Entry;
	Entry.Unit = Unit;
	Entry.SlotIndex = SlotIdx;
	Entry.bIsBoarded = false;
	AssignedCrew.Add(Entry);

	Unit->SetAssignedSiegeCrew(this);

	// Allow only this assigned crew soldier to pass around the solid hull while approaching its rear slot.
	if (AActor* const Owner = GetOwner(); IsValid(Owner))
	{
		if (UCapsuleComponent* const UnitCap = Unit->GetCapsuleComponent())
		{
			UnitCap->IgnoreActorWhenMoving(Owner, true);
		}
		if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Owner))
		{
			if (UStaticMeshComponent* const Hull = Engine->GetHullMesh())
			{
				Hull->IgnoreActorWhenMoving(Unit, true);
			}
		}
	}

	// Suspend unit AI timers so IFUnitAIController does not override crew approach steering.
	if (AIFUnitAIController* const UnitAI = Unit->GetUnitController())
	{
		UnitAI->SuspendForSiegeCrew();
	}
	else if (AIFWorkerAIController* const WorkerAI = Unit->GetWorkerController())
	{
		WorkerAI->StopMovement();
	}

	StartCrewTimer();
	UpdateCrewSteering();
	return true;
}

void UIFSiegeCrewComponent::RemoveCrewUnit(AIFUnitCharacter* Unit)
{
	if (!Unit)
	{
		return;
	}

	bool bWasBoarded = false;
	bool bFound = false;
	for (int32 i = AssignedCrew.Num() - 1; i >= 0; --i)
	{
		if (AssignedCrew[i].Unit.Get() == Unit)
		{
			bWasBoarded = AssignedCrew[i].bIsBoarded;
			bFound = true;
			AssignedCrew.RemoveAt(i);
		}
	}

	if (bFound)
	{
		if (Unit->GetAssignedSiegeCrew() == this)
		{
			Unit->SetAssignedSiegeCrew(nullptr);
		}
		DetachUnitFromSlot(Unit, bWasBoarded);
	}

	if (AssignedCrew.IsEmpty())
	{
		StopCrewTimer();
	}
}

void UIFSiegeCrewComponent::ReleaseAllCrew()
{
	StopCrewTimer();
	TArray<FCrewSlotAssignment> Copy = MoveTemp(AssignedCrew);
	AssignedCrew.Reset();

	for (const FCrewSlotAssignment& Entry : Copy)
	{
		if (AIFUnitCharacter* const Unit = Entry.Unit.Get(); IsValid(Unit))
		{
			if (Unit->GetAssignedSiegeCrew() == this)
			{
				Unit->SetAssignedSiegeCrew(nullptr);
			}
			DetachUnitFromSlot(Unit, Entry.bIsBoarded);
		}
	}
}

int32 UIFSiegeCrewComponent::GetAssignedCrewCount() const
{
	int32 Count = 0;
	for (const FCrewSlotAssignment& Entry : AssignedCrew)
	{
		if (const AIFUnitCharacter* const Unit = Entry.Unit.Get(); IsValid(Unit) && Unit->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

int32 UIFSiegeCrewComponent::GetActivePushingCrewCount() const
{
	if (!IsValid(GetOwner()))
	{
		return 0;
	}

	const float ReachSq = FMath::Square(SlotReachCm);
	int32 Active = 0;
	for (const FCrewSlotAssignment& Entry : AssignedCrew)
	{
		const AIFUnitCharacter* const Unit = Entry.Unit.Get();
		if (!IsValid(Unit) || !Unit->IsAlive() || !LocalCrewSlotOffsets.IsValidIndex(Entry.SlotIndex))
		{
			continue;
		}
		if (Entry.bIsBoarded)
		{
			++Active;
			continue;
		}
		const FVector SlotWorld = GetWorldSlotLocation(Entry.SlotIndex);
		if (FVector::DistSquared2D(Unit->GetActorLocation(), SlotWorld) <= ReachSq)
		{
			++Active;
		}
	}
	return Active;
}

float UIFSiegeCrewComponent::GetCrewSpeedMultiplier() const
{
	const int32 Active = GetActivePushingCrewCount();
	if (Active < MinCrewToOperate)
	{
		return 0.f;
	}

	const int32 MaxSlots = LocalCrewSlotOffsets.Num();
	if (MaxSlots > 4 && Active < MaxSlots)
	{
		const float Alpha = static_cast<float>(Active - MinCrewToOperate)
			/ static_cast<float>(FMath::Max(1, MaxSlots - MinCrewToOperate));
		return FMath::Clamp(FMath::Lerp(0.60f, 1.00f, Alpha), 0.60f, 1.00f);
	}

	if (Active == 2) return 0.60f;
	if (Active == 3) return 0.80f;
	return 1.00f;
}

FVector UIFSiegeCrewComponent::GetWorldSlotLocation(int32 SlotIndex) const
{
	const AActor* const Owner = GetOwner();
	if (!IsValid(Owner) || !LocalCrewSlotOffsets.IsValidIndex(SlotIndex))
	{
		return FVector::ZeroVector;
	}
	return Owner->GetActorTransform().TransformPosition(LocalCrewSlotOffsets[SlotIndex]);
}

void UIFSiegeCrewComponent::StartCrewTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(CrewUpdateTimerHandle))
	{
		return;
	}
	World->GetTimerManager().SetTimer(
		CrewUpdateTimerHandle,
		this,
		&UIFSiegeCrewComponent::UpdateCrewSteering,
		CrewUpdateIntervalSeconds,
		true,
		CrewUpdateIntervalSeconds);
}

void UIFSiegeCrewComponent::StopCrewTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CrewUpdateTimerHandle);
	}
}

void UIFSiegeCrewComponent::BoardUnitIntoSlot(FCrewSlotAssignment& Entry)
{
	const AActor* const Owner = GetOwner();
	AIFUnitCharacter* const Unit = Entry.Unit.Get();
	if (!IsValid(Owner) || !IsValid(Unit) || !Unit->IsAlive() || !LocalCrewSlotOffsets.IsValidIndex(Entry.SlotIndex))
	{
		return;
	}

	if (AAIController* const AI = Cast<AAIController>(Unit->GetController()))
	{
		AI->StopMovement();
	}

	// Ground-align the boarded soldier's feet flush with the engine floor plane (AIFSiegeEngine root is at Z = 0).
	FVector WorldSlot = GetWorldSlotLocation(Entry.SlotIndex);
	float GroundZ = Owner->GetActorLocation().Z;
	if (const UWorld* const World = GetWorld())
	{
		FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(IFSiegeCrewGround), false, Owner);
		GroundParams.AddIgnoredActor(Unit);
		FHitResult GroundHit;
		if (World->LineTraceSingleByObjectType(
			GroundHit,
			FVector(WorldSlot.X, WorldSlot.Y, GroundZ + 140.f),
			FVector(WorldSlot.X, WorldSlot.Y, GroundZ - 220.f),
			FCollisionObjectQueryParams(ECC_WorldStatic),
			GroundParams))
		{
			GroundZ = GroundHit.ImpactPoint.Z;
		}
	}

	float UnitHalfHeight = 88.f;
	if (UCapsuleComponent* const UnitCap = Unit->GetCapsuleComponent())
	{
		UnitHalfHeight = UnitCap->GetScaledCapsuleHalfHeight();
		// Ignore pawn-to-pawn blocking while boarded so crew never shoves the engine or sibling crew,
		// while preserving ObjectType == ECC_Pawn and Damageable for separate HP and cursor selection.
		UnitCap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}
	WorldSlot.Z = GroundZ + UnitHalfHeight;

	if (UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}

	const FRotator FacingRot(0.f, Owner->GetActorRotation().Yaw, 0.f);
	Unit->SetActorLocationAndRotation(WorldSlot, FacingRot, false, nullptr, ETeleportType::TeleportPhysics);
	Unit->AttachToActor(const_cast<AActor*>(Owner), FAttachmentTransformRules::KeepWorldTransform);
	Entry.bIsBoarded = true;
}

void UIFSiegeCrewComponent::DetachUnitFromSlot(AIFUnitCharacter* Unit, bool bWasBoarded) const
{
	if (!IsValid(Unit))
	{
		return;
	}

	if (AActor* const Owner = GetOwner(); IsValid(Owner))
	{
		if (UCapsuleComponent* const UnitCap = Unit->GetCapsuleComponent())
		{
			UnitCap->IgnoreActorWhenMoving(Owner, false);
		}
		if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Owner))
		{
			if (UStaticMeshComponent* const Hull = Engine->GetHullMesh())
			{
				Hull->IgnoreActorWhenMoving(Unit, false);
			}
		}
	}

	if (bWasBoarded || Unit->GetAttachParentActor() == GetOwner())
	{
		Unit->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}

	if (Unit->IsAlive())
	{
		if (UCapsuleComponent* const UnitCap = Unit->GetCapsuleComponent())
		{
			UnitCap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		}

		// Project cleanly onto NavMesh before restoring walking movement.
		if (UWorld* const World = GetWorld())
		{
			if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
			{
				FNavLocation Projected;
				if (NavSys->ProjectPointToNavigation(Unit->GetActorLocation(), Projected, FVector(220.f, 220.f, 250.f)))
				{
					const float HalfHeight = IsValid(Unit->GetCapsuleComponent())
						? Unit->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
						: 88.f;
					Unit->SetActorLocation(
						FVector(Projected.Location.X, Projected.Location.Y, Projected.Location.Z + HalfHeight),
						false, nullptr, ETeleportType::TeleportPhysics);
				}
			}
		}

		if (UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement())
		{
			if (Movement->MovementMode == MOVE_None)
			{
				Movement->SetMovementMode(MOVE_Walking);
			}
		}

		if (AIFUnitAIController* const UnitAI = Unit->GetUnitController())
		{
			UnitAI->ResumeFromSiegeCrew();
		}
	}
}

void UIFSiegeCrewComponent::PruneInvalidCrew()
{
	for (int32 i = AssignedCrew.Num() - 1; i >= 0; --i)
	{
		const FCrewSlotAssignment Entry = AssignedCrew[i];
		AIFUnitCharacter* const Unit = Entry.Unit.Get();
		if (!IsValid(Unit) || !Unit->IsAlive() || Unit->GetAssignedSiegeCrew() != this || !IFTeamUtils::AreFriendly(GetOwner(), Unit))
		{
			AssignedCrew.RemoveAt(i);
			if (IsValid(Unit))
			{
				if (Unit->GetAssignedSiegeCrew() == this)
				{
					Unit->SetAssignedSiegeCrew(nullptr);
				}
				DetachUnitFromSlot(Unit, Entry.bIsBoarded);
			}
		}
	}

	if (AssignedCrew.IsEmpty())
	{
		StopCrewTimer();
	}
}

void UIFSiegeCrewComponent::UpdateCrewSteering()
{
	PruneInvalidCrew();
	const AActor* const Owner = GetOwner();
	if (!IsValid(Owner) || AssignedCrew.IsEmpty())
	{
		return;
	}

	for (FCrewSlotAssignment& Entry : AssignedCrew)
	{
		AIFUnitCharacter* const Unit = Entry.Unit.Get();
		if (!IsValid(Unit) || !Unit->IsAlive() || !LocalCrewSlotOffsets.IsValidIndex(Entry.SlotIndex))
		{
			continue;
		}

		if (Entry.bIsBoarded)
		{
			// Attached 1:1 to siege engine; keep facing aligned (+X) and grounded on terrain slopes.
			if (Unit->GetAttachParentActor() != Owner)
			{
				BoardUnitIntoSlot(Entry);
			}
			else if (Owner->GetVelocity().SizeSquared2D() > 25.f)
			{
				FVector SlotWorld = GetWorldSlotLocation(Entry.SlotIndex);
				float GroundZ = Owner->GetActorLocation().Z;
				if (const UWorld* const World = GetWorld())
				{
					FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(IFSiegeCrewGround), false, Owner);
					GroundParams.AddIgnoredActor(Unit);
					FHitResult GroundHit;
					if (World->LineTraceSingleByObjectType(
						GroundHit,
						FVector(SlotWorld.X, SlotWorld.Y, GroundZ + 140.f),
						FVector(SlotWorld.X, SlotWorld.Y, GroundZ - 220.f),
						FCollisionObjectQueryParams(ECC_WorldStatic),
						GroundParams))
					{
						GroundZ = GroundHit.ImpactPoint.Z;
					}
				}
				const float UnitHalfHeight = IsValid(Unit->GetCapsuleComponent())
					? Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
					: 88.f;
				SlotWorld.Z = GroundZ + UnitHalfHeight;
				const FRotator FacingRot(0.f, Owner->GetActorRotation().Yaw, 0.f);
				Unit->SetActorLocationAndRotation(SlotWorld, FacingRot, false, nullptr, ETeleportType::TeleportPhysics);
			}
			continue;
		}

		const FVector WorldSlot = GetWorldSlotLocation(Entry.SlotIndex);
		const float DistToSlot = FVector::Dist2D(Unit->GetActorLocation(), WorldSlot);

		// Teleport-to-Slot Boarding strictly by distance to the rear WorldSlot so units never snap through the front hull.
		if (DistToSlot <= BoardSnapDistanceCm)
		{
			BoardUnitIntoSlot(Entry);
			continue;
		}

		if (AAIController* const AI = Cast<AAIController>(Unit->GetController()); IsValid(AI))
		{
			const bool bNeedNewOrder = !Entry.bHasOrderedGoal
				|| AI->GetMoveStatus() == EPathFollowingStatus::Idle
				|| FVector::Dist2D(WorldSlot, Entry.LastOrderedGoal) > 80.f;
			if (bNeedNewOrder)
			{
				Entry.LastOrderedGoal = WorldSlot;
				Entry.bHasOrderedGoal = true;
				AI->MoveToLocation(WorldSlot, 40.f, false, true, true, false);
			}
		}
	}
}
