#include "Castle/IFDebrisSinkComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

UIFDebrisSinkComponent::UIFDebrisSinkComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetComponentTickEnabled(false);
}

void UIFDebrisSinkComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SinkDelayHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UIFDebrisSinkComponent::StartSink(float InDurationSeconds, float InSinkSpeedCmPerSec)
{
	SinkDurationSeconds = FMath::Max(0.1f, InDurationSeconds);
	SinkSpeedCmPerSec = InSinkSpeedCmPerSec;
	ElapsedSeconds = 0.f;
	SetComponentTickEnabled(true);
}

void UIFDebrisSinkComponent::StartDelayedSink(float RestDurationSeconds, float InDurationSeconds, float InSinkSpeedCmPerSec)
{
	SinkDurationSeconds = FMath::Max(0.1f, InDurationSeconds);
	SinkSpeedCmPerSec = InSinkSpeedCmPerSec;
	ElapsedSeconds = 0.f;

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		SinkDelayHandle,
		this,
		&UIFDebrisSinkComponent::HandleSinkDelayElapsed,
		FMath::Max(0.1f, RestDurationSeconds),
		false);
}

void UIFDebrisSinkComponent::HandleSinkDelayElapsed()
{
	AActor* const Owner = GetOwner();
	if (!IsValid(Owner))
	{
		return;
	}

	if (UPrimitiveComponent* const Prim = Owner->FindComponentByClass<UPrimitiveComponent>())
	{
		Prim->SetSimulatePhysics(false);
		Prim->SetEnableGravity(false);
		Prim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	SetComponentTickEnabled(true);
}

void UIFDebrisSinkComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* const Owner = GetOwner();
	if (!IsValid(Owner))
	{
		SetComponentTickEnabled(false);
		return;
	}

	Owner->AddActorWorldOffset(FVector(0.f, 0.f, -SinkSpeedCmPerSec * DeltaTime), false);
	ElapsedSeconds += DeltaTime;
	if (ElapsedSeconds >= SinkDurationSeconds)
	{
		SetComponentTickEnabled(false);
		Owner->Destroy();
	}
}
