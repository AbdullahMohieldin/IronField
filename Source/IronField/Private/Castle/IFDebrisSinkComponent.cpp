#include "Castle/IFDebrisSinkComponent.h"

#include "GameFramework/Actor.h"

UIFDebrisSinkComponent::UIFDebrisSinkComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetComponentTickEnabled(false);
}

void UIFDebrisSinkComponent::StartSink(float InDurationSeconds, float InSinkSpeedCmPerSec)
{
	SinkDurationSeconds = FMath::Max(0.1f, InDurationSeconds);
	SinkSpeedCmPerSec = InSinkSpeedCmPerSec;
	ElapsedSeconds = 0.f;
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
