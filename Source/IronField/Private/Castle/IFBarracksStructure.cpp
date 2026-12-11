#include "Castle/IFBarracksStructure.h"

#include "Components/SceneComponent.h"

AIFBarracksStructure::AIFBarracksStructure()
{
	PrimaryActorTick.bCanEverTick = false;

	RecruitSpawnPoint = CreateDefaultSubobject<USceneComponent>(TEXT("RecruitSpawnPoint"));
	RecruitSpawnPoint->SetupAttachment(StructureRoot);
	// Courtyard center just outside the archway (mesh front faces actor +Y), facing outward.
	// BP_Structure_Barracks may reposition this in the Blueprint viewport.
	RecruitSpawnPoint->SetRelativeLocation(FVector(0.f, 120.f, 92.f));
	RecruitSpawnPoint->SetRelativeRotation(FRotator(0.f, 90.f, 0.f));
}

FTransform AIFBarracksStructure::GetRecruitSpawnWorldTransform() const
{
	return IsValid(RecruitSpawnPoint) ? RecruitSpawnPoint->GetComponentTransform() : GetActorTransform();
}
