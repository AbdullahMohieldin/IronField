#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/EngineTypes.h"
#include "IFGameTypes.generated.h"

namespace IFCollision
{
	constexpr ECollisionChannel Damageable = ECC_GameTraceChannel1;
	constexpr ECollisionChannel PawnTeamA = ECC_GameTraceChannel2;
	constexpr ECollisionChannel PawnTeamB = ECC_GameTraceChannel3;

	inline ECollisionChannel GetTeamPawnChannel(FGenericTeamId TeamId)
	{
		const uint8 RawId = TeamId.GetId();
		if (RawId == IFTeamIds::TeamA)
		{
			return PawnTeamA;
		}
		if (RawId == IFTeamIds::TeamB)
		{
			return PawnTeamB;
		}
		return ECC_Pawn;
	}

	inline FCollisionObjectQueryParams MakePawnObjectQueryParams()
	{
		FCollisionObjectQueryParams Params;
		Params.AddObjectTypesToQuery(ECC_Pawn);
		Params.AddObjectTypesToQuery(PawnTeamA);
		Params.AddObjectTypesToQuery(PawnTeamB);
		return Params;
	}
}

UENUM(BlueprintType)
enum class EIFGameResult : uint8
{
	None,
	Victory,
	Defeat
};

UENUM(BlueprintType)
enum class EIFMatchEndReason : uint8
{
	None,
	KeepDestroyed,
	AllTerritoriesConquered,
	EnemyCommanderSlain,
	PlayerSlainWithoutKeep
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnGameResultChanged, EIFGameResult, NewResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPlayerRespawnCountdownChanged, int32, RemainingSeconds);