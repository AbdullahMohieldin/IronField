#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"

class AActor;

namespace IFTeamIds
{
	constexpr uint8 TeamA = 0;
	constexpr uint8 TeamB = 1;
	constexpr uint8 TeamC = 2;
	constexpr uint8 NeutralGarrison = 3;
	constexpr uint8 Neutral = 255;
}

namespace IFTeamUtils
{
	IRONFIELD_API ETeamAttitude::Type SolveAttitude(FGenericTeamId TeamA, FGenericTeamId TeamB);
	IRONFIELD_API FGenericTeamId GetActorTeamId(const AActor* Actor);
	IRONFIELD_API ETeamAttitude::Type GetAttitudeTowards(const AActor* SourceActor, const AActor* TargetActor);
	IRONFIELD_API bool AreHostile(const AActor* SourceActor, const AActor* TargetActor);
	IRONFIELD_API bool AreFriendly(const AActor* SourceActor, const AActor* TargetActor);
}