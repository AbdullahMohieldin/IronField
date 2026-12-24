#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "IFDebrisSinkComponent.generated.h"

/**
 * Lightweight zero-idle-tick helper attached to transient Chaos debris actors.
 * Stays dormant while rubble rests, then ticks smoothly for SinkDurationSeconds
 * to sink collision-disabled debris into the ground before destroying the actor.
 */
UCLASS()
class IRONFIELD_API UIFDebrisSinkComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UIFDebrisSinkComponent();

	void StartSink(float DurationSeconds = 1.2f, float SinkSpeedCmPerSec = 130.f);
	void StartDelayedSink(float RestDurationSeconds, float DurationSeconds = 1.2f, float SinkSpeedCmPerSec = 130.f);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandleSinkDelayElapsed();

	FTimerHandle SinkDelayHandle;
	float SinkDurationSeconds = 1.2f;
	float SinkSpeedCmPerSec = 130.f;
	float ElapsedSeconds = 0.f;
};
