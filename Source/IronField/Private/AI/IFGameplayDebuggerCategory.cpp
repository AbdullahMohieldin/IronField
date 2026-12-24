#include "AI/IFGameplayDebuggerCategory.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "AI/Commander/IFCommanderUtilityBrain.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "AI/IFOrderTypes.h"
#include "AI/IFUnitAIController.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "VisualLogger/VisualLogger.h"

namespace
{
	FString TeamIdToLabel(uint8 TeamId)
	{
		switch (TeamId)
		{
		case IFTeamIds::TeamA:           return TEXT("TeamA (0)");
		case IFTeamIds::TeamB:           return TEXT("TeamB (1)");
		case IFTeamIds::TeamC:           return TEXT("TeamC (2)");
		case IFTeamIds::NeutralGarrison: return TEXT("NeutralGarrison (3)");
		case IFTeamIds::Neutral:         return TEXT("Neutral (255)");
		default:                         return FString::Printf(TEXT("Team (%u)"), TeamId);
		}
	}

	FString ResolveActorStateLabel(const AActor* DebugActor, const AController* Controller, uint32& OutOrderId, FString& OutOrderType)
	{
		OutOrderId = 0;
		OutOrderType = TEXT("None");

		const IIFOrderableAgent* Orderable = Cast<IIFOrderableAgent>(Controller);
		if (!Orderable)
		{
			Orderable = Cast<IIFOrderableAgent>(DebugActor);
		}
		if (Orderable)
		{
			const FIFTacticalOrder& ActiveOrder = Orderable->GetActiveOrder();
			OutOrderId = ActiveOrder.OrderId;
			if (const UEnum* const OrderEnum = StaticEnum<EIFOrderType>())
			{
				OutOrderType = OrderEnum->GetNameStringByValue(static_cast<int64>(ActiveOrder.Type));
			}
			return Orderable->GetCurrentAIStateName().ToString();
		}

		if (const AIFCommanderAIController* const CommanderAI = Cast<AIFCommanderAIController>(Controller))
		{
			return FIFCommanderUtilityBrain::IntentToString(CommanderAI->GetCommittedIntent());
		}

		return TEXT("N/A");
	}
}

FIFGameplayDebuggerCategory::FIFGameplayDebuggerCategory()
{
	bShowOnlyWithDebugActor = false;
	CollectDataInterval = 0.25f;
	SetDataPackReplication<FRepData>(&DataPack);
}

TSharedRef<FGameplayDebuggerCategory> FIFGameplayDebuggerCategory::MakeInstance()
{
	return MakeShareable(new FIFGameplayDebuggerCategory());
}

void FIFGameplayDebuggerCategory::FTeamSummary::Serialize(FArchive& Ar)
{
	Ar << TeamId;
	Ar << Supplies;
	Ar << Power;
	Ar << Food;
	Ar << SuppliesNet;
	Ar << PowerNet;
	Ar << FoodNet;
	Ar << LivingUnits;
	Ar << bStarving;
}

void FIFGameplayDebuggerCategory::FCommanderTelemetry::Serialize(FArchive& Ar)
{
	Ar << TeamId;
	Ar << PresetLabel;
	Ar << ActiveIntent;
	Ar << ReasonTag;
	Ar << ExpandScore;
	Ar << DefendScore;
	Ar << AssaultScore;
	Ar << SiegeScore;
	Ar << SmartRetreatScore;
	Ar << HoldElapsedSeconds;
	Ar << BuildGoalSummary;
}

void FIFGameplayDebuggerCategory::FRepData::Serialize(FArchive& Ar)
{
	Ar << ActorName;
	Ar << TeamLabel;
	Ar << ControllerName;
	Ar << StateLabel;
	Ar << bHasDebugActor;

	int32 NumTeams = Teams.Num();
	Ar << NumTeams;
	if (Ar.IsLoading())
	{
		Teams.SetNum(NumTeams);
	}
	for (int32 Index = 0; Index < NumTeams; ++Index)
	{
		Teams[Index].Serialize(Ar);
	}

	int32 NumCommanders = Commanders.Num();
	Ar << NumCommanders;
	if (Ar.IsLoading())
	{
		Commanders.SetNum(NumCommanders);
	}
	for (int32 Index = 0; Index < NumCommanders; ++Index)
	{
		Commanders[Index].Serialize(Ar);
	}
}

void FIFGameplayDebuggerCategory::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	DataPack = FRepData();

	if (IsValid(DebugActor))
	{
		DataPack.bHasDebugActor = true;
		DataPack.ActorName = GetNameSafe(DebugActor);
		DataPack.TeamLabel = TeamIdToLabel(IFTeamUtils::GetActorTeamId(DebugActor).GetId());

		const AController* Controller = Cast<AController>(DebugActor);
		if (!IsValid(Controller))
		{
			if (const APawn* const Pawn = Cast<APawn>(DebugActor))
			{
				Controller = Pawn->GetController();
			}
		}

		DataPack.ControllerName = IsValid(Controller) ? GetNameSafe(Controller) : TEXT("None");
		uint32 ActiveOrderId = 0;
		FString ActiveOrderType;
		const FString StateName = ResolveActorStateLabel(DebugActor, Controller, ActiveOrderId, ActiveOrderType);
		DataPack.StateLabel = (ActiveOrderId > 0)
			? FString::Printf(TEXT("%s (Order #%u: %s)"), *StateName, ActiveOrderId, *ActiveOrderType)
			: StateName;

#if ENABLE_VISUAL_LOG
		UE_VLOG(
			DebugActor,
			LogIronField,
			Verbose,
			TEXT("IronFieldAI Team=%s Controller=%s State=%s"),
			*DataPack.TeamLabel,
			*DataPack.ControllerName,
			*DataPack.StateLabel);
#endif
	}

	UWorld* const World = IsValid(OwnerPC) ? OwnerPC->GetWorld() : (IsValid(DebugActor) ? DebugActor->GetWorld() : nullptr);
	if (!IsValid(World))
	{
		return;
	}

	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();

	static constexpr uint8 TrackedTeams[] = {
		IFTeamIds::TeamA,
		IFTeamIds::TeamB,
		IFTeamIds::TeamC,
		IFTeamIds::NeutralGarrison
	};

	TArray<AIFBaseCharacter*> TeamUnits;
	for (const uint8 TeamId : TrackedTeams)
	{
		FTeamSummary Summary;
		Summary.TeamId = TeamId;

		if (IsValid(Economy))
		{
			const FIFResourceBundle Balances = Economy->GetTeamBalances(TeamId);
			Summary.Supplies = Balances.Supplies;
			Summary.Power = Balances.Power;
			Summary.Food = Balances.Food;
			Summary.SuppliesNet = Economy->GetNetPerCycle(TeamId, EIFResourceType::Supplies);
			Summary.PowerNet = Economy->GetNetPerCycle(TeamId, EIFResourceType::Power);
			Summary.FoodNet = Economy->GetNetPerCycle(TeamId, EIFResourceType::Food);
			Summary.bStarving = Economy->IsTeamStarving(TeamId);
		}

		if (IsValid(Registry))
		{
			Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamUnits);
			Summary.LivingUnits = TeamUnits.Num();

			if (const AIFCommanderAIController* const Cmd = Registry->FindCommanderControllerForTeam(FGenericTeamId(TeamId)); IsValid(Cmd))
			{
				const FIFCommanderBrainDecision& Decision = Cmd->GetLastBrainDecision();
				FCommanderTelemetry Telemetry;
				Telemetry.TeamId = TeamId;
				Telemetry.PresetLabel = FIFCommanderUtilityBrain::GetPresetProfile(Cmd->GetActivePersonalityPreset()).Label;
				Telemetry.ActiveIntent = FIFCommanderUtilityBrain::IntentToString(Decision.ActiveIntent);
				Telemetry.ReasonTag = Decision.ReasonTag;
				Telemetry.ExpandScore = Decision.Scoreboard.Expand;
				Telemetry.DefendScore = Decision.Scoreboard.Defend;
				Telemetry.AssaultScore = Decision.Scoreboard.Assault;
				Telemetry.SiegeScore = Decision.Scoreboard.Siege;
				Telemetry.SmartRetreatScore = Decision.Scoreboard.SmartRetreat;
				Telemetry.HoldElapsedSeconds = Decision.HoldElapsedSeconds;
				Telemetry.BuildGoalSummary = Cmd->GetActiveBuildGoalSummary();
				DataPack.Commanders.Add(MoveTemp(Telemetry));
			}
		}

		DataPack.Teams.Add(Summary);
	}
}

void FIFGameplayDebuggerCategory::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{
	if (DataPack.bHasDebugActor)
	{
		CanvasContext.Printf(
			TEXT("{yellow}Selected:{white} %s  |  {yellow}Team:{white} %s"),
			*DataPack.ActorName,
			*DataPack.TeamLabel);
		CanvasContext.Printf(
			TEXT("{yellow}Controller:{white} %s  |  {yellow}State:{white} %s"),
			*DataPack.ControllerName,
			*DataPack.StateLabel);
	}
	else
	{
		CanvasContext.Printf(TEXT("{grey}Selected: None"));
	}

	CanvasContext.Printf(TEXT("{cyan}Teams (Supplies / Power / Food [Net] | Living Units):"));
	for (const FTeamSummary& Team : DataPack.Teams)
	{
		const FString StarvingTag = Team.bStarving ? TEXT(" {red}[STARVING]") : TEXT("");
		CanvasContext.Printf(
			TEXT("{white}  %s: S=%d (%+d)  P=%d (%+d)  F=%d (%+d)  |  Units=%d%s"),
			*TeamIdToLabel(Team.TeamId),
			Team.Supplies,
			Team.SuppliesNet,
			Team.Power,
			Team.PowerNet,
			Team.Food,
			Team.FoodNet,
			Team.LivingUnits,
			*StarvingTag);
	}

	if (!DataPack.Commanders.IsEmpty())
	{
		CanvasContext.Printf(TEXT("{cyan}AI Commanders (Intent | Scores | Hold | Virtual Escrow):"));
		for (const FCommanderTelemetry& Cmd : DataPack.Commanders)
		{
			CanvasContext.Printf(
				TEXT("{yellow}  %s [%s]: {green}%s{white} (Hold %.1fs) | %s"),
				*TeamIdToLabel(Cmd.TeamId),
				*Cmd.PresetLabel,
				*Cmd.ActiveIntent,
				Cmd.HoldElapsedSeconds,
				*Cmd.ReasonTag);
			CanvasContext.Printf(
				TEXT("{white}    Scores: Exp=%.2f  Def=%.2f  Aslt=%.2f  Sge=%.2f  Ret=%.2f"),
				Cmd.ExpandScore,
				Cmd.DefendScore,
				Cmd.AssaultScore,
				Cmd.SiegeScore,
				Cmd.SmartRetreatScore);
			CanvasContext.Printf(
				TEXT("{white}    Escrow Goal: %s"),
				*Cmd.BuildGoalSummary);
		}
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER
