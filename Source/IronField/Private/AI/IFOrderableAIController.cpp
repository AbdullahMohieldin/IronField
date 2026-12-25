#include "AI/IFOrderableAIController.h"

#include "AI/IFUnitCrowdSubsystem.h"
#include "Combat/IFTeamTypes.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "VisualLogger/VisualLoggerTypes.h"

namespace
{
	FString OrderTypeToString(EIFOrderType Type)
	{
		if (const UEnum* const Enum = StaticEnum<EIFOrderType>())
		{
			return Enum->GetNameStringByValue(static_cast<int64>(Type));
		}
		return TEXT("Unknown");
	}
}

AIFOrderableAIController::AIFOrderableAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void AIFOrderableAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (UWorld* const World = GetWorld())
	{
		CrowdSubsystem = World->GetSubsystem<UIFUnitCrowdSubsystem>();
	}

	if (const IGenericTeamAgentInterface* const TeamAgent = Cast<IGenericTeamAgentInterface>(InPawn))
	{
		SetGenericTeamId(TeamAgent->GetGenericTeamId());
	}
	else if (IsValid(InPawn))
	{
		SetGenericTeamId(IFTeamUtils::GetActorTeamId(InPawn));
	}

	ResetActiveOrder();
	SyncNavigationRevision();
}

void AIFOrderableAIController::OnUnPossess()
{
	ResetActiveOrder();
	CrowdSubsystem.Reset();
	Super::OnUnPossess();
}

FGenericTeamId AIFOrderableAIController::GetGenericTeamId() const
{
	if (const APawn* const PossessedPawn = GetPawn())
	{
		if (const IGenericTeamAgentInterface* const TeamAgent = Cast<IGenericTeamAgentInterface>(PossessedPawn))
		{
			return TeamAgent->GetGenericTeamId();
		}
	}
	return Super::GetGenericTeamId();
}

ETeamAttitude::Type AIFOrderableAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

bool AIFOrderableAIController::CanAcceptOrder(const FIFTacticalOrder& Order) const
{
	return false;
}

void AIFOrderableAIController::ReceiveOrder(const FIFTacticalOrder& Order)
{
	ActiveOrder = Order;
}

FName AIFOrderableAIController::GetCurrentAIStateName() const
{
	return NAME_None;
}

void AIFOrderableAIController::SetStaggeredTimer(FTimerHandle& Handle, FTimerDelegate Delegate, float IntervalSeconds) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const float SafeInterval = FMath::Max(0.05f, IntervalSeconds);
	const uint32 Salt = IsValid(GetPawn()) ? GetPawn()->GetUniqueID() : GetUniqueID();
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	Params.FirstDelay = SafeInterval * static_cast<float>(1 + (Salt % 16)) / 16.f;
	World->GetTimerManager().SetTimer(Handle, MoveTemp(Delegate), SafeInterval, Params);
}

uint32 AIFOrderableAIController::GetCurrentNavigationRevision() const
{
	const UIFUnitCrowdSubsystem* const Crowd = CrowdSubsystem.Get();
	return IsValid(Crowd) ? Crowd->GetNavigationRevision() : 0;
}

bool AIFOrderableAIController::HasNavigationRevisionChanged() const
{
	return ActiveNavRevision != GetCurrentNavigationRevision();
}

void AIFOrderableAIController::SyncNavigationRevision()
{
	ActiveNavRevision = GetCurrentNavigationRevision();
}

void AIFOrderableAIController::ResetActiveOrder()
{
	ActiveOrder = FIFTacticalOrder();
}

void AIFOrderableAIController::DrawUnitDebugText(const FString& ExtraText) const
{
	static IConsoleVariable* const ShowDebugCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("if.ai.ShowUnitDebugText"));
	if (!ShowDebugCVar || !ShowDebugCVar->GetBool())
	{
		return;
	}

	UWorld* const World = GetWorld();
	const APawn* const ControlledPawn = GetPawn();
	if (!IsValid(World) || !IsValid(ControlledPawn))
	{
		return;
	}

	FString Text = FString::Printf(
		TEXT("[%s] #%u %s"),
		*GetCurrentAIStateName().ToString(),
		ActiveOrder.OrderId,
		*OrderTypeToString(ActiveOrder.Type));
	if (!ExtraText.IsEmpty())
	{
		Text += TEXT(" | ");
		Text += ExtraText;
	}

	DrawDebugString(World, ControlledPawn->GetActorLocation() + FVector(0.f, 0.f, 140.f), Text, nullptr, FColor::Yellow, 0.25f, true);
}

#if ENABLE_VISUAL_LOG
void AIFOrderableAIController::GrabDebugSnapshot(FVisualLogEntry* Snapshot) const
{
	Super::GrabDebugSnapshot(Snapshot);
	if (!Snapshot)
	{
		return;
	}

	FVisualLogStatusCategory Category;
	Category.Category = TEXT("IronFieldAI");
	Category.Add(TEXT("State"), GetCurrentAIStateName().ToString());
	Category.Add(TEXT("OrderId"), FString::FromInt(static_cast<int32>(ActiveOrder.OrderId)));
	Category.Add(TEXT("OrderType"), OrderTypeToString(ActiveOrder.Type));
	Category.Add(TEXT("TeamId"), FString::FromInt(static_cast<int32>(GetGenericTeamId().GetId())));
	Category.Add(TEXT("NavRev"), FString::Printf(TEXT("%u/%u"), ActiveNavRevision, GetCurrentNavigationRevision()));
	Snapshot->Status.Add(MoveTemp(Category));
}
#endif
