#include "UI/IFTerritoryBarWidget.h"

#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Core/IFGameState.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "UI/IFTerritorySegmentWidget.h"

#define LOCTEXT_NAMESPACE "IronFieldUI"

void UIFTerritoryBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BindGameState();
	RefreshFromGameState();
}

void UIFTerritoryBarWidget::NativeDestruct()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		GS->OnTerritoryStandingsChanged.RemoveDynamic(this, &UIFTerritoryBarWidget::HandleTerritoryStandingsChanged);
	}
	BoundGameState.Reset();
	Super::NativeDestruct();
}

void UIFTerritoryBarWidget::BindGameState()
{
	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			BoundGameState = GS;
			GS->OnTerritoryStandingsChanged.AddUniqueDynamic(this, &UIFTerritoryBarWidget::HandleTerritoryStandingsChanged);
		}
	}
}

void UIFTerritoryBarWidget::RefreshFromGameState()
{
	if (AIFGameState* const GS = BoundGameState.Get())
	{
		HandleTerritoryStandingsChanged(GS->GetTerritoryStandingsSnapshot());
	}
}

void UIFTerritoryBarWidget::HandleTerritoryStandingsChanged(FIFTerritoryStandingsSnapshot Snapshot)
{
	ApplySnapshot(Snapshot);
}

UIFTerritorySegmentWidget* UIFTerritoryBarWidget::AcquireSegment(int32 Index)
{
	if (!IsValid(SegmentContainer) || !SegmentWidgetClass || Index < 0)
	{
		return nullptr;
	}
	if (PooledSegments.IsValidIndex(Index) && IsValid(PooledSegments[Index]))
	{
		return PooledSegments[Index];
	}

	UIFTerritorySegmentWidget* const Segment = CreateWidget<UIFTerritorySegmentWidget>(this, SegmentWidgetClass);
	if (!IsValid(Segment))
	{
		return nullptr;
	}
	if (UHorizontalBoxSlot* const BoxSlot = SegmentContainer->AddChildToHorizontalBox(Segment))
	{
		FSlateChildSize ChildSize(ESlateSizeRule::Fill);
		ChildSize.Value = 1.f;
		BoxSlot->SetSize(ChildSize);
		BoxSlot->SetVerticalAlignment(VAlign_Fill);
	}
	while (PooledSegments.Num() <= Index)
	{
		PooledSegments.Add(nullptr);
	}
	PooledSegments[Index] = Segment;
	return Segment;
}

void UIFTerritoryBarWidget::ApplySnapshot(const FIFTerritoryStandingsSnapshot& Snapshot)
{
	LastSnapshot = Snapshot;
	if (!IsValid(SegmentContainer) || !SegmentWidgetClass)
	{
		return;
	}

	const UIFFactionRegistryDataAsset* const Registry = IsValid(BoundGameState.Get())
		? BoundGameState->GetFactionRegistry()
		: AIFGameState::ResolveFactionRegistry(GetWorld());

	struct FSegmentEntry
	{
		uint8 TeamId = 0;
		int32 OwnedCount = 0;
		bool bEliminated = false;
		bool bIsNeutral = false;
	};
	TArray<FSegmentEntry> Entries;
	for (const FIFTerritoryFactionStanding& Standing : Snapshot.Factions)
	{
		Entries.Add(FSegmentEntry{ Standing.TeamId, Standing.OwnedCount, Standing.bEliminated, false });
	}
	Entries.Add(FSegmentEntry{ IFTeamIds::Neutral, Snapshot.NeutralCount, false, true });

	const int32 EntryCount = Entries.Num();
	const int32 Total = Snapshot.TotalCount;

	for (int32 Index = 0; Index < PooledSegments.Num(); ++Index)
	{
		if (Index >= EntryCount && IsValid(PooledSegments[Index]))
		{
			PooledSegments[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	for (const FSegmentEntry& Entry : Entries)
	{
		if (!Entry.bIsNeutral && Entry.OwnedCount > 0)
		{
			TeamsEverOwned.Add(Entry.TeamId);
		}
	}

	for (int32 Index = 0; Index < EntryCount; ++Index)
	{
		UIFTerritorySegmentWidget* const Segment = AcquireSegment(Index);
		if (!IsValid(Segment))
		{
			continue;
		}
		const FSegmentEntry& Entry = Entries[Index];

		// Factions that never held land (non-participants) and an empty Neutral pool get no phantom slot once territories exist.
		const bool bHasEverOwned = Entry.bIsNeutral || TeamsEverOwned.Contains(Entry.TeamId);
		if (Total > 0 && Entry.OwnedCount <= 0 && (Entry.bIsNeutral || !bHasEverOwned))
		{
			Segment->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		Segment->SetVisibility(ESlateVisibility::HitTestInvisible);

		float Fraction = (EntryCount > 0 && Total > 0)
			? static_cast<float>(FMath::Max(0, Entry.OwnedCount)) / static_cast<float>(Total)
			: (EntryCount > 0 ? 1.f / static_cast<float>(EntryCount) : 0.f);
		// Eliminated participants keep a thin dimmed sliver so their emblem stays marked on the bar.
		if (Total > 0 && Entry.OwnedCount <= 0)
		{
			Fraction = EliminatedSegmentMinFraction;
		}

		const FIFFactionConfig* Config = nullptr;
		if (IsValid(Registry))
		{
			Config = Entry.bIsNeutral ? &Registry->NeutralConfig : Registry->FindFactionConfig(Entry.TeamId);
		}
		// Energy accent (Dawn cyan, Dusk crimson, Verdant emerald, Neutral slate) reads far stronger than PrimaryColor armor tones.
		const FLinearColor Tint = Config ? Config->EnergyAccentColor : FLinearColor::White;
		const FLinearColor EmblemTint = Tint;
		UTexture2D* const Emblem = (Config && IsValid(Config->FactionEmblem)) ? Config->FactionEmblem : nullptr;

		Segment->SetSegmentData(Entry.TeamId, Fraction, Tint, EmblemTint, Emblem, Entry.bEliminated);

		if (Snapshot.bMatchInitialized && !Entry.bIsNeutral)
		{
			const int32 PreviousCount = LastCountsByTeam.FindRef(Entry.TeamId);
			if (Entry.OwnedCount > PreviousCount && LastCountsByTeam.Contains(Entry.TeamId))
			{
				Segment->PlayGainPulse();
			}
		}
		if (!Entry.bIsNeutral)
		{
			LastCountsByTeam.Add(Entry.TeamId, Entry.OwnedCount);
		}
	}

	RefreshTooltip(Snapshot);
}

void UIFTerritoryBarWidget::RefreshTooltip(const FIFTerritoryStandingsSnapshot& Snapshot)
{
	UWidget* const TooltipTarget = IsValid(TerritoryBarRoot) ? TerritoryBarRoot.Get() : static_cast<UWidget*>(this);
	if (!IsValid(TooltipTarget))
	{
		return;
	}

	const UIFFactionRegistryDataAsset* const Registry = IsValid(BoundGameState.Get())
		? BoundGameState->GetFactionRegistry()
		: AIFGameState::ResolveFactionRegistry(GetWorld());

	TArray<FText> Lines;
	for (const FIFTerritoryFactionStanding& Standing : Snapshot.Factions)
	{
		FText FactionName = LOCTEXT("UnknownFaction", "Unknown");
		if (IsValid(Registry))
		{
			if (const FIFFactionConfig* const Config = Registry->FindFactionConfig(Standing.TeamId))
			{
				FactionName = Config->FactionName;
			}
		}
		FText Line = FText::Format(
			LOCTEXT("FactionStandingsFmt", "{0}: {1}"),
			FactionName,
			FText::AsNumber(Standing.OwnedCount));
		if (Standing.bEliminated)
		{
			Line = FText::Format(
				LOCTEXT("FactionEliminatedFmt", "{0} (eliminated)"),
				Line);
		}
		Lines.Add(Line);
	}

	FText NeutralName = LOCTEXT("NeutralFaction", "Neutral");
	if (IsValid(Registry) && !Registry->NeutralConfig.FactionName.IsEmpty())
	{
		NeutralName = Registry->NeutralConfig.FactionName;
	}
	Lines.Add(FText::Format(
		LOCTEXT("FactionStandingsFmt2", "{0}: {1}"),
		NeutralName,
		FText::AsNumber(Snapshot.NeutralCount)));

	TooltipTarget->SetToolTipText(FText::Join(FText::FromString(TEXT("\n")), Lines));
}

#undef LOCTEXT_NAMESPACE
