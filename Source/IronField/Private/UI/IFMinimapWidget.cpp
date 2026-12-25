#include "UI/IFMinimapWidget.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFPlayerController.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Rendering/DrawElements.h"
#include "Siege/IFSiegeEngine.h"
#include "Styling/CoreStyle.h"
#include "Tactical/IFTacticalCameraRig.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "TimerManager.h"
#include "UI/IFTerritoryBarWidget.h"
#include "UI/IFUIStyleDataAsset.h"

#define LOCTEXT_NAMESPACE "IronFieldUI"

// ============================================================================
// UIFMinimapCanvasWidget
// ============================================================================

void UIFMinimapCanvasWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(false);
	SetVisibility(ESlateVisibility::Visible);

	ResolveArenaBounds();
	RefreshMapSnapshot();

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			RefreshTimerHandle,
			this,
			&UIFMinimapCanvasWidget::RefreshMapSnapshot,
			FMath::Max(0.05f, SnapshotIntervalSeconds),
			true);
	}
}

void UIFMinimapCanvasWidget::NativeDestruct()
{
	bIsDraggingCamera = false;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimerHandle);
	}
	Super::NativeDestruct();
}

void UIFMinimapCanvasWidget::SetActiveAlerts(const TArray<FIFMinimapAttackAlert>& InAlerts)
{
	CachedAlerts = InAlerts;
}

void UIFMinimapCanvasWidget::ResolveArenaBounds()
{
	bHasBounds = AIFTacticalCameraRig::ComputeArenaBoundsXY(
		GetWorld(),
		ArenaBoundsMin,
		ArenaBoundsMax,
		500.f,
		FVector2D(-11200.f, -9000.f),
		FVector2D(11200.f, 12200.f));

	// Expand slightly if any registered territory extends outside the camera pan inset.
	if (const UWorld* const World = GetWorld())
	{
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			for (const TWeakObjectPtr<AIFTerritory>& TerrPtr : GS->GetRegisteredTerritories())
			{
				const AIFTerritory* const Terr = TerrPtr.Get();
				if (!IsValid(Terr))
				{
					continue;
				}
				const FVector Loc = Terr->GetActorLocation();
				const FVector2D Half = Terr->GetTerritoryHalfExtent() + FVector2D(400.f, 400.f);
				ArenaBoundsMin.X = FMath::Min(ArenaBoundsMin.X, static_cast<float>(Loc.X) - Half.X);
				ArenaBoundsMin.Y = FMath::Min(ArenaBoundsMin.Y, static_cast<float>(Loc.Y) - Half.Y);
				ArenaBoundsMax.X = FMath::Max(ArenaBoundsMax.X, static_cast<float>(Loc.X) + Half.X);
				ArenaBoundsMax.Y = FMath::Max(ArenaBoundsMax.Y, static_cast<float>(Loc.Y) + Half.Y);
			}
		}
	}

	if (ArenaBoundsMax.X - ArenaBoundsMin.X < 100.f)
	{
		ArenaBoundsMin.X = -10000.f;
		ArenaBoundsMax.X = 10000.f;
	}
	if (ArenaBoundsMax.Y - ArenaBoundsMin.Y < 100.f)
	{
		ArenaBoundsMin.Y = -10000.f;
		ArenaBoundsMax.Y = 10000.f;
	}
}

FVector2D UIFMinimapCanvasWidget::WorldToMinimapUV(const FVector& WorldLocation) const
{
	const float SpanX = FMath::Max(1.f, ArenaBoundsMax.X - ArenaBoundsMin.X);
	const float SpanY = FMath::Max(1.f, ArenaBoundsMax.Y - ArenaBoundsMin.Y);
	const float U = FMath::Clamp((static_cast<float>(WorldLocation.X) - ArenaBoundsMin.X) / SpanX, 0.f, 1.f);
	// +Y maps toward top of minimap (V = 0) so Dawn/Dusk sit south and Verdant sits north.
	const float V = FMath::Clamp(1.f - ((static_cast<float>(WorldLocation.Y) - ArenaBoundsMin.Y) / SpanY), 0.f, 1.f);
	return FVector2D(U, V);
}

FVector UIFMinimapCanvasWidget::MinimapUVToWorld(const FVector2D& UV) const
{
	const float ClampedU = FMath::Clamp(static_cast<float>(UV.X), 0.f, 1.f);
	const float ClampedV = FMath::Clamp(static_cast<float>(UV.Y), 0.f, 1.f);
	const float WorldX = FMath::Lerp(ArenaBoundsMin.X, ArenaBoundsMax.X, ClampedU);
	const float WorldY = FMath::Lerp(ArenaBoundsMin.Y, ArenaBoundsMax.Y, 1.f - ClampedV);
	return FVector(WorldX, WorldY, 0.f);
}

UIFTacticalCommandComponent* UIFMinimapCanvasWidget::GetTacticalComponent() const
{
	if (const AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()))
	{
		return PC->GetTacticalCommandComponent();
	}
	return nullptr;
}

FLinearColor UIFMinimapCanvasWidget::ResolveTeamColor(uint8 TeamId) const
{
	if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
	{
		if (TeamId == IFTeamIds::Neutral)
		{
			return Registry->NeutralConfig.EnergyAccentColor;
		}
		if (const FIFFactionConfig* const Config = Registry->FindFactionConfig(TeamId))
		{
			return Config->EnergyAccentColor;
		}
	}

	if (const UIFUIStyleDataAsset* const Style = CachedStyle.Get(); IsValid(Style))
	{
		if (TeamId == IFTeamIds::TeamA)
		{
			return Style->ModeActiveUnderlineColor;
		}
		if (TeamId == IFTeamIds::TeamB)
		{
			return Style->RespawnDangerColor;
		}
		return Style->TeamNeutralStone;
	}

	if (TeamId == IFTeamIds::TeamA)
	{
		return FLinearColor(0.25f, 0.78f, 1.0f, 1.f);
	}
	if (TeamId == IFTeamIds::TeamB)
	{
		return FLinearColor(0.92f, 0.22f, 0.22f, 1.f);
	}
	if (TeamId == IFTeamIds::TeamC)
	{
		return FLinearColor(0.28f, 0.85f, 0.42f, 1.f);
	}
	return FLinearColor(0.60f, 0.58f, 0.52f, 1.f);
}

void UIFMinimapCanvasWidget::RefreshMapSnapshot()
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	if (!bHasBounds)
	{
		ResolveArenaBounds();
	}

	CachedTerritories.Reset();
	if (const AIFGameState* const GS = World->GetGameState<AIFGameState>())
	{
		const TArray<TWeakObjectPtr<AIFTerritory>>& Territories = GS->GetRegisteredTerritories();
		CachedTerritories.Reserve(Territories.Num());
		for (const TWeakObjectPtr<AIFTerritory>& TerrPtr : Territories)
		{
			const AIFTerritory* const Terr = TerrPtr.Get();
			if (!IsValid(Terr))
			{
				continue;
			}
			const FVector Center = Terr->GetActorLocation();
			const FVector2D Half = Terr->GetTerritoryHalfExtent();
			const FVector2D TopLeftUV = WorldToMinimapUV(FVector(Center.X - Half.X, Center.Y + Half.Y, 0.f));
			const FVector2D BottomRightUV = WorldToMinimapUV(FVector(Center.X + Half.X, Center.Y - Half.Y, 0.f));

			FTerritoryDrawItem Item;
			Item.MinUV = FVector2D(FMath::Min(TopLeftUV.X, BottomRightUV.X), FMath::Min(TopLeftUV.Y, BottomRightUV.Y));
			Item.MaxUV = FVector2D(FMath::Max(TopLeftUV.X, BottomRightUV.X), FMath::Max(TopLeftUV.Y, BottomRightUV.Y));
			Item.FlagUV = WorldToMinimapUV(Terr->GetFlagWorldLocation());
			Item.Color = ResolveTeamColor(Terr->GetGenericTeamId().GetId());
			Item.bContested = (Terr->GetCaptureState() != EIFTerritoryCaptureState::Idle);
			CachedTerritories.Add(Item);
		}
	}

	CachedStructures.Reset();
	CachedUnits.Reset();
	bHasHeroBlip = false;

	const APlayerController* const PC = GetOwningPlayer();
	const APawn* const LocalPawn = IsValid(PC) ? PC->GetPawn() : nullptr;

	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
	{
		TArray<AIFStructure*> Structures;
		Registry->GetAllStructures(Structures);
		CachedStructures.Reserve(Structures.Num());
		for (const AIFStructure* const Struct : Structures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive())
			{
				continue;
			}
			const EIFStructureType StructType = Struct->GetStructureType();
			FBlipDrawItem Blip;
			Blip.UV = WorldToMinimapUV(Struct->GetActorLocation());
			Blip.Color = ResolveTeamColor(Struct->GetGenericTeamId().GetId());
			Blip.bIsKeep = (StructType == EIFStructureType::Keep);
			if (Blip.bIsKeep)
			{
				Blip.HalfSize = 4.5f;
			}
			else if (StructType == EIFStructureType::WallSegment || StructType == EIFStructureType::WallCorner || StructType == EIFStructureType::WallStairs)
			{
				Blip.HalfSize = 1.6f;
			}
			else
			{
				Blip.HalfSize = 2.6f;
			}
			CachedStructures.Add(Blip);
		}

		TArray<AIFBaseCharacter*> Characters;
		Registry->GetAllCharacters(Characters);
		CachedUnits.Reserve(Characters.Num() + 8);
		for (const AIFBaseCharacter* const Char : Characters)
		{
			if (!IsValid(Char) || !Char->IsAlive())
			{
				continue;
			}
			if (Char == LocalPawn)
			{
				bHasHeroBlip = true;
				HeroUV = WorldToMinimapUV(Char->GetActorLocation());
				HeroYawDeg = static_cast<float>(Char->GetActorRotation().Yaw);
				continue;
			}
			FBlipDrawItem Blip;
			Blip.UV = WorldToMinimapUV(Char->GetActorLocation());
			Blip.Color = ResolveTeamColor(Char->GetGenericTeamId().GetId());
			Blip.HalfSize = 2.0f;
			CachedUnits.Add(Blip);
		}

		TArray<AIFSiegeEngine*> SiegeEngines;
		Registry->GetAllSiegeEngines(SiegeEngines);
		for (const AIFSiegeEngine* const Engine : SiegeEngines)
		{
			if (!IsValid(Engine) || !Engine->IsAlive())
			{
				continue;
			}
			FBlipDrawItem Blip;
			Blip.UV = WorldToMinimapUV(Engine->GetActorLocation());
			Blip.Color = ResolveTeamColor(Engine->GetGenericTeamId().GetId());
			Blip.HalfSize = 3.2f;
			CachedUnits.Add(Blip);
		}
	}

	if (!bHasHeroBlip && IsValid(LocalPawn))
	{
		bHasHeroBlip = true;
		HeroUV = WorldToMinimapUV(LocalPawn->GetActorLocation());
		HeroYawDeg = static_cast<float>(LocalPawn->GetActorRotation().Yaw);
	}

	// Update camera viewport indicator when Tactical Mode is active.
	bCameraViewportActive = false;
	if (const UIFTacticalCommandComponent* const Tactical = GetTacticalComponent(); IsValid(Tactical) && Tactical->IsTacticalModeActive())
	{
		if (const AIFTacticalCameraRig* const Rig = Tactical->GetTacticalCameraRig(); IsValid(Rig))
		{
			bCameraViewportActive = true;
			CameraCenterUV = WorldToMinimapUV(Rig->GetActorLocation());
			CameraYawDeg = static_cast<float>(Rig->GetActorRotation().Yaw);

			const float ArmLen = FMath::Max(1000.f, Rig->GetCurrentArmLength());
			const float SpanX = FMath::Max(1.f, ArenaBoundsMax.X - ArenaBoundsMin.X);
			const float SpanY = FMath::Max(1.f, ArenaBoundsMax.Y - ArenaBoundsMin.Y);
			const float HalfWorldW = ArmLen * 0.62f;
			const float HalfWorldH = ArmLen * 0.40f;
			CameraHalfExtentUV = FVector2D(
				FMath::Clamp(HalfWorldW / SpanX, 0.03f, 0.35f),
				FMath::Clamp(HalfWorldH / SpanY, 0.025f, 0.28f));
		}
	}
}

int32 UIFMinimapCanvasWidget::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	int32 OutLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (Size.X < 8.f || Size.Y < 8.f)
	{
		return OutLayer;
	}

	const FSlateBrush* const WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	const FLinearColor BgColor = IsValid(Style) ? FLinearColor(0.015f, 0.020f, 0.026f, 0.94f) : FLinearColor(0.015f, 0.020f, 0.026f, 0.94f);
	const FLinearColor GridColor(0.14f, 0.18f, 0.22f, 0.25f);

	// 1. Background fill
	const int32 BgLayer = OutLayer + 1;
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		BgLayer,
		AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform()),
		WhiteBrush,
		ESlateDrawEffect::None,
		BgColor);

	// 2. Subtle 4x4 tactical grid
	const int32 GridLayer = BgLayer + 1;
	for (int32 i = 1; i <= 3; ++i)
	{
		const float Frac = static_cast<float>(i) * 0.25f;
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			GridLayer,
			AllottedGeometry.ToPaintGeometry(FVector2D(1.f, Size.Y), FSlateLayoutTransform(FVector2D(Size.X * Frac, 0.f))),
			WhiteBrush,
			ESlateDrawEffect::None,
			GridColor);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			GridLayer,
			AllottedGeometry.ToPaintGeometry(FVector2D(Size.X, 1.f), FSlateLayoutTransform(FVector2D(0.f, Size.Y * Frac))),
			WhiteBrush,
			ESlateDrawEffect::None,
			GridColor);
	}

	const double RealTime = FPlatformTime::Seconds();

	// 3. Territory zones + flag pins
	const int32 TerritoryLayer = GridLayer + 1;
	for (const FTerritoryDrawItem& Terr : CachedTerritories)
	{
		const FVector2D TopLeft(Terr.MinUV.X * Size.X, Terr.MinUV.Y * Size.Y);
		const FVector2D RectSize(
			FMath::Max(6.f, (Terr.MaxUV.X - Terr.MinUV.X) * Size.X),
			FMath::Max(6.f, (Terr.MaxUV.Y - Terr.MinUV.Y) * Size.Y));

		const float Pulse = Terr.bContested ? (0.20f + 0.14f * FMath::Sin(static_cast<float>(RealTime * 7.0))) : 0.16f;
		const FLinearColor FillCol(Terr.Color.R, Terr.Color.G, Terr.Color.B, Pulse);
		const FLinearColor EdgeCol(Terr.Color.R, Terr.Color.G, Terr.Color.B, Terr.bContested ? 0.90f : 0.55f);

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			TerritoryLayer,
			AllottedGeometry.ToPaintGeometry(RectSize, FSlateLayoutTransform(TopLeft)),
			WhiteBrush,
			ESlateDrawEffect::None,
			FillCol);

		TArray<FVector2D> BorderPts;
		BorderPts.Reserve(5);
		BorderPts.Add(TopLeft);
		BorderPts.Add(FVector2D(TopLeft.X + RectSize.X, TopLeft.Y));
		BorderPts.Add(TopLeft + RectSize);
		BorderPts.Add(FVector2D(TopLeft.X, TopLeft.Y + RectSize.Y));
		BorderPts.Add(TopLeft);
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			TerritoryLayer + 1,
			AllottedGeometry.ToPaintGeometry(),
			BorderPts,
			ESlateDrawEffect::None,
			EdgeCol,
			true,
			1.f);

		// Territory flag pin
		const FVector2D FlagPos(Terr.FlagUV.X * Size.X, Terr.FlagUV.Y * Size.Y);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			TerritoryLayer + 1,
			AllottedGeometry.ToPaintGeometry(FVector2D(4.f, 4.f), FSlateLayoutTransform(FlagPos - FVector2D(2.f, 2.f))),
			WhiteBrush,
			ESlateDrawEffect::None,
			FLinearColor(Terr.Color.R, Terr.Color.G, Terr.Color.B, 0.95f));
	}

	// 4. Structures & Keeps
	const int32 StructLayer = TerritoryLayer + 2;
	for (const FBlipDrawItem& Struct : CachedStructures)
	{
		const FVector2D Pos(Struct.UV.X * Size.X, Struct.UV.Y * Size.Y);
		const float Half = Struct.HalfSize;
		if (Struct.bIsKeep)
		{
			// Dark backing + bright keep square + light border
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				StructLayer,
				AllottedGeometry.ToPaintGeometry(FVector2D((Half + 1.5f) * 2.f, (Half + 1.5f) * 2.f), FSlateLayoutTransform(Pos - FVector2D(Half + 1.5f, Half + 1.5f))),
				WhiteBrush,
				ESlateDrawEffect::None,
				FLinearColor(0.95f, 0.92f, 0.80f, 0.95f));
		}
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			StructLayer + 1,
			AllottedGeometry.ToPaintGeometry(FVector2D(Half * 2.f, Half * 2.f), FSlateLayoutTransform(Pos - FVector2D(Half, Half))),
			WhiteBrush,
			ESlateDrawEffect::None,
			Struct.Color);
	}

	// 5. Units & Siege Engines
	const int32 UnitLayer = StructLayer + 2;
	for (const FBlipDrawItem& Unit : CachedUnits)
	{
		const FVector2D Pos(Unit.UV.X * Size.X, Unit.UV.Y * Size.Y);
		const float Half = Unit.HalfSize;
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			UnitLayer,
			AllottedGeometry.ToPaintGeometry(FVector2D(Half * 2.f, Half * 2.f), FSlateLayoutTransform(Pos - FVector2D(Half, Half))),
			WhiteBrush,
			ESlateDrawEffect::None,
			Unit.Color);
	}

	// 6. Local Player Hero marker (bright white-gold diamond + dark outline)
	const int32 HeroLayer = UnitLayer + 1;
	if (bHasHeroBlip)
	{
		const FVector2D HeroPos(HeroUV.X * Size.X, HeroUV.Y * Size.Y);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			HeroLayer,
			AllottedGeometry.ToPaintGeometry(FVector2D(8.f, 8.f), FSlateLayoutTransform(HeroPos - FVector2D(4.f, 4.f))),
			WhiteBrush,
			ESlateDrawEffect::None,
			FLinearColor(0.02f, 0.03f, 0.04f, 0.95f));
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			HeroLayer + 1,
			AllottedGeometry.ToPaintGeometry(FVector2D(6.f, 6.f), FSlateLayoutTransform(HeroPos - FVector2D(3.f, 3.f))),
			WhiteBrush,
			ESlateDrawEffect::None,
			FLinearColor(1.0f, 0.94f, 0.65f, 1.0f));
	}

	// 7. Pulsing Attack Alert rings on minimap
	const int32 AlertLayer = HeroLayer + 2;
	for (const FIFMinimapAttackAlert& Alert : CachedAlerts)
	{
		const FVector2D AlertUV = WorldToMinimapUV(Alert.WorldLocation);
		const FVector2D Center(AlertUV.X * Size.X, AlertUV.Y * Size.Y);
		const float Phase = FMath::Fmod(static_cast<float>(RealTime - Alert.LastRefreshedRealTime) * 1.6f, 1.f);
		const float Radius = FMath::Lerp(5.f, 18.f, Phase);
		const float Alpha = (1.f - Phase) * 0.95f;
		const FLinearColor RingColor = Alert.bIsCritical
			? FLinearColor(1.0f, 0.16f, 0.16f, Alpha)
			: FLinearColor(1.0f, 0.55f, 0.18f, Alpha);

		constexpr int32 Segments = 16;
		TArray<FVector2D> RingPts;
		RingPts.Reserve(Segments + 1);
		for (int32 s = 0; s <= Segments; ++s)
		{
			const float Angle = (static_cast<float>(s) / static_cast<float>(Segments)) * UE_TWO_PI;
			RingPts.Add(Center + FVector2D(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius));
		}
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			AlertLayer,
			AllottedGeometry.ToPaintGeometry(),
			RingPts,
			ESlateDrawEffect::None,
			RingColor,
			true,
			2.0f);

		// Center alert dot
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			AlertLayer + 1,
			AllottedGeometry.ToPaintGeometry(FVector2D(5.f, 5.f), FSlateLayoutTransform(Center - FVector2D(2.5f, 2.5f))),
			WhiteBrush,
			ESlateDrawEffect::None,
			Alert.bIsCritical ? FLinearColor(1.0f, 0.22f, 0.22f, 1.f) : FLinearColor(1.0f, 0.65f, 0.22f, 1.f));
	}

	// 8. Tactical Camera viewport rectangle (rotated to match camera yaw)
	const int32 CamLayer = AlertLayer + 2;
	if (bCameraViewportActive)
	{
		const FVector2D Center(CameraCenterUV.X * Size.X, CameraCenterUV.Y * Size.Y);
		const float HalfW = CameraHalfExtentUV.X * Size.X;
		const float HalfH = CameraHalfExtentUV.Y * Size.Y;

		// World forward = (cos(Yaw), sin(Yaw)); in minimap screen coords +Y is down, so forward is (cos(Yaw), -sin(Yaw)).
		const float YawRad = FMath::DegreesToRadians(CameraYawDeg);
		const FVector2D Forward2D(FMath::Cos(YawRad), -FMath::Sin(YawRad));
		// Right of forward in screen coords (Y-down): (-Forward2D.Y, Forward2D.X)
		const FVector2D Right2D(-Forward2D.Y, Forward2D.X);

		const FVector2D C0 = Center + Forward2D * HalfH - Right2D * HalfW;
		const FVector2D C1 = Center + Forward2D * HalfH + Right2D * HalfW;
		const FVector2D C2 = Center - Forward2D * HalfH + Right2D * HalfW;
		const FVector2D C3 = Center - Forward2D * HalfH - Right2D * HalfW;

		TArray<FVector2D> CamRect;
		CamRect.Reserve(5);
		CamRect.Add(C0);
		CamRect.Add(C1);
		CamRect.Add(C2);
		CamRect.Add(C3);
		CamRect.Add(C0);

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			CamLayer,
			AllottedGeometry.ToPaintGeometry(),
			CamRect,
			ESlateDrawEffect::None,
			FLinearColor(0.95f, 0.98f, 1.0f, 0.90f),
			true,
			1.5f);

		// Forward direction tick on the front edge of the camera box
		TArray<FVector2D> ForwardTick;
		ForwardTick.Add(Center + Forward2D * HalfH);
		ForwardTick.Add(Center + Forward2D * (HalfH + 4.f));
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			CamLayer,
			AllottedGeometry.ToPaintGeometry(),
			ForwardTick,
			ESlateDrawEffect::None,
			FLinearColor(0.35f, 0.85f, 1.0f, 0.95f),
			true,
			1.5f);
	}

	return CamLayer;
}

FVector2D UIFMinimapCanvasWidget::ScreenPosToClampedUV(const FGeometry& Geometry, const FVector2D& ScreenSpacePos) const
{
	const FVector2D LocalPos = Geometry.AbsoluteToLocal(ScreenSpacePos);
	const FVector2D Size = Geometry.GetLocalSize();
	if (Size.X <= KINDA_SMALL_NUMBER || Size.Y <= KINDA_SMALL_NUMBER)
	{
		return FVector2D(0.5f, 0.5f);
	}
	return FVector2D(
		FMath::Clamp(static_cast<float>(LocalPos.X / Size.X), 0.f, 1.f),
		FMath::Clamp(static_cast<float>(LocalPos.Y / Size.Y), 0.f, 1.f));
}

void UIFMinimapCanvasWidget::FocusCameraFromGeometry(const FGeometry& Geometry, const FVector2D& ScreenSpacePos, bool bSnapImmediate)
{
	if (UIFTacticalCommandComponent* const Tactical = GetTacticalComponent(); IsValid(Tactical))
	{
		const FVector2D UV = ScreenPosToClampedUV(Geometry, ScreenSpacePos);
		const FVector WorldPos = MinimapUVToWorld(UV);
		Tactical->FocusCameraOnWorldLocation(WorldPos, bSnapImmediate);
		RefreshMapSnapshot();
	}
}

FReply UIFMinimapCanvasWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FKey Button = InMouseEvent.GetEffectingButton();
	if (Button == EKeys::LeftMouseButton)
	{
		bIsDraggingCamera = true;
		FocusCameraFromGeometry(InGeometry, InMouseEvent.GetScreenSpacePosition(), false);
		return FReply::Handled().CaptureMouse(TakeWidget());
	}

	if (Button == EKeys::RightMouseButton)
	{
		if (UIFTacticalCommandComponent* const Tactical = GetTacticalComponent(); IsValid(Tactical))
		{
			const FVector2D UV = ScreenPosToClampedUV(InGeometry, InMouseEvent.GetScreenSpacePosition());
			Tactical->IssueMinimapMoveOrder(MinimapUVToWorld(UV));
		}
		ReturnFocusToViewport();
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UIFMinimapCanvasWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bIsDraggingCamera)
	{
		if (InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
		{
			FocusCameraFromGeometry(InGeometry, InMouseEvent.GetScreenSpacePosition(), true);
			return FReply::Handled();
		}
		bIsDraggingCamera = false;
		ReturnFocusToViewport();
		return FReply::Handled().ReleaseMouseCapture();
	}

	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

FReply UIFMinimapCanvasWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bIsDraggingCamera && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bIsDraggingCamera = false;
		ReturnFocusToViewport();
		return FReply::Handled().ReleaseMouseCapture();
	}

	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UIFMinimapCanvasWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	bIsDraggingCamera = false;
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

void UIFMinimapCanvasWidget::ReturnFocusToViewport() const
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

// ============================================================================
// UIFMinimapAlertRowWidget
// ============================================================================

TSharedRef<SWidget> UIFMinimapAlertRowWidget::RebuildWidget()
{
	if (!bInitializedTree && IsValid(WidgetTree) && !IsValid(WidgetTree->RootWidget))
	{
		bInitializedTree = true;
		ClickButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("AlertClickButton"));
		FrameBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("AlertFrameBorder"));
		AlertText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AlertLabelText"));

		if (IsValid(ClickButton) && IsValid(FrameBorder) && IsValid(AlertText))
		{
			ClickButton->SetClickMethod(EButtonClickMethod::DownAndUp);
			FrameBorder->SetPadding(FMargin(8.f, 4.f));
			AlertText->SetVisibility(ESlateVisibility::HitTestInvisible);
			FrameBorder->SetContent(AlertText);
			ClickButton->SetContent(FrameBorder);
			WidgetTree->RootWidget = ClickButton;
		}
	}

	return Super::RebuildWidget();
}

void UIFMinimapAlertRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(false);
	if (IsValid(ClickButton))
	{
		ClickButton->OnClicked.AddUniqueDynamic(this, &UIFMinimapAlertRowWidget::HandleClicked);
	}
}

void UIFMinimapAlertRowWidget::NativeDestruct()
{
	if (IsValid(ClickButton))
	{
		ClickButton->OnClicked.RemoveDynamic(this, &UIFMinimapAlertRowWidget::HandleClicked);
	}
	Super::NativeDestruct();
}

void UIFMinimapAlertRowWidget::Configure(int32 InAlertIndex, const FText& InLabel, bool bIsCritical, const UIFUIStyleDataAsset* Style)
{
	AlertIndex = InAlertIndex;
	if (IsValid(ClickButton) && IsValid(Style))
	{
		ClickButton->SetStyle(Style->MakeInvisibleButtonStyle());
	}
	if (IsValid(FrameBorder))
	{
		if (IsValid(Style))
		{
			const FLinearColor Fill = bIsCritical ? Style->SurfaceDangerFill : Style->StateInvalidTerracottaFill;
			const FLinearColor Outline = bIsCritical ? Style->BorderDanger : Style->StarvationWarningColor;
			FrameBorder->SetBrush(Style->MakeRoundedBrush(Fill, Outline));
		}
		else
		{
			FrameBorder->SetBrushColor(bIsCritical ? FLinearColor(0.32f, 0.05f, 0.06f, 0.94f) : FLinearColor(0.24f, 0.11f, 0.04f, 0.92f));
		}
	}
	if (IsValid(AlertText))
	{
		AlertText->SetText(InLabel);
		if (IsValid(Style))
		{
			AlertText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.5f, 10));
			AlertText->SetColorAndOpacity(FSlateColor(bIsCritical ? FLinearColor(1.f, 0.88f, 0.86f, 1.f) : Style->TextParchmentPrimary));
		}
		else
		{
			AlertText->SetColorAndOpacity(FLinearColor::White);
		}
	}
}

void UIFMinimapAlertRowWidget::HandleClicked()
{
	if (AlertIndex != INDEX_NONE)
	{
		OnAlertRowClicked.ExecuteIfBound(AlertIndex);
	}
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

// ============================================================================
// UIFMinimapWidget
// ============================================================================

void UIFMinimapWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(false);

	if (IsValid(StyleAsset))
	{
		if (IsValid(MinimapFrameBorder))
		{
			MinimapFrameBorder->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->SurfaceIronDeep, StyleAsset->BorderBrassMuted));
		}
		if (IsValid(TerritoryHeaderLabel))
		{
			TerritoryHeaderLabel->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 9.f, 60));
			TerritoryHeaderLabel->SetColorAndOpacity(FSlateColor(StyleAsset->TextStoneSecondary));
		}
		if (IsValid(TerritoryCountText))
		{
			TerritoryCountText->SetFont(StyleAsset->MakeSansFont(TEXT("Bold"), 9.5f, 20));
			TerritoryCountText->SetColorAndOpacity(FSlateColor(StyleAsset->TextParchmentPrimary));
		}
	}

	if (IsValid(MinimapCanvas))
	{
		MinimapCanvas->SetStyleAsset(StyleAsset);
	}

	BindWorldEvents();
	RefreshAlertUI();

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			AlertPruneTimerHandle,
			this,
			&UIFMinimapWidget::PruneExpiredAlerts,
			0.5f,
			true);
	}
}

void UIFMinimapWidget::NativeDestruct()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AlertPruneTimerHandle);
	}
	UnbindWorldEvents();
	for (UIFMinimapAlertRowWidget* const Row : PooledAlertRows)
	{
		if (IsValid(Row))
		{
			Row->OnAlertRowClicked.Unbind();
		}
	}
	PooledAlertRows.Reset();
	Super::NativeDestruct();
}

void UIFMinimapWidget::BindWorldEvents()
{
	UnbindWorldEvents();

	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	if (AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
	{
		BoundGameState = GS;
		GS->OnTerritoryStandingsChanged.AddUniqueDynamic(this, &UIFMinimapWidget::HandleTerritoryStandingsChanged);
		UpdateTerritoryCountHeader(GS->GetTerritoryStandingsSnapshot());
		EnsureTerritoriesBound();
	}

	if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		BoundRegistry = Registry;
		StructureDamagedHandle = Registry->OnAnyStructureDamaged.AddUObject(this, &UIFMinimapWidget::HandleStructureDamaged);
		CharacterDamagedHandle = Registry->OnAnyCharacterDamaged.AddUObject(this, &UIFMinimapWidget::HandleCharacterDamaged);
		SiegeDamagedHandle = Registry->OnAnySiegeDamaged.AddUObject(this, &UIFMinimapWidget::HandleSiegeDamaged);
	}
}

void UIFMinimapWidget::EnsureTerritoriesBound()
{
	const AIFGameState* const GS = BoundGameState.Get();
	if (!IsValid(GS))
	{
		return;
	}

	for (const TWeakObjectPtr<AIFTerritory>& TerrPtr : GS->GetRegisteredTerritories())
	{
		AIFTerritory* const Terr = TerrPtr.Get();
		if (IsValid(Terr) && !BoundTerritories.Contains(TerrPtr))
		{
			Terr->OnCaptureProgressChanged.AddUniqueDynamic(this, &UIFMinimapWidget::HandleTerritoryCaptureProgressChanged);
			BoundTerritories.Add(Terr);
		}
	}
}

void UIFMinimapWidget::UnbindWorldEvents()
{
	if (AIFGameState* const GS = BoundGameState.Get(); IsValid(GS))
	{
		GS->OnTerritoryStandingsChanged.RemoveDynamic(this, &UIFMinimapWidget::HandleTerritoryStandingsChanged);
	}
	BoundGameState.Reset();

	for (const TWeakObjectPtr<AIFTerritory>& TerrPtr : BoundTerritories)
	{
		if (AIFTerritory* const Terr = TerrPtr.Get(); IsValid(Terr))
		{
			Terr->OnCaptureProgressChanged.RemoveDynamic(this, &UIFMinimapWidget::HandleTerritoryCaptureProgressChanged);
		}
	}
	BoundTerritories.Reset();

	if (UIFCombatantRegistrySubsystem* const Registry = BoundRegistry.Get(); IsValid(Registry))
	{
		if (StructureDamagedHandle.IsValid())
		{
			Registry->OnAnyStructureDamaged.Remove(StructureDamagedHandle);
		}
		if (CharacterDamagedHandle.IsValid())
		{
			Registry->OnAnyCharacterDamaged.Remove(CharacterDamagedHandle);
		}
		if (SiegeDamagedHandle.IsValid())
		{
			Registry->OnAnySiegeDamaged.Remove(SiegeDamagedHandle);
		}
	}
	StructureDamagedHandle.Reset();
	CharacterDamagedHandle.Reset();
	SiegeDamagedHandle.Reset();
	BoundRegistry.Reset();
}

uint8 UIFMinimapWidget::ResolveLocalPlayerTeamId() const
{
	if (const APlayerController* const PC = GetOwningPlayer())
	{
		if (const APawn* const Pawn = PC->GetPawn(); IsValid(Pawn))
		{
			const FGenericTeamId Team = IFTeamUtils::GetActorTeamId(Pawn);
			if (Team != FGenericTeamId::NoTeam)
			{
				return Team.GetId();
			}
		}
	}
	return IFTeamIds::TeamA;
}

FText UIFMinimapWidget::FormatLocationSuffix(const FVector& WorldLocation) const
{
	if (const AIFGameState* const GS = BoundGameState.Get(); IsValid(GS))
	{
		if (const AIFTerritory* const Terr = GS->FindTerritoryAtLocation(WorldLocation); IsValid(Terr) && !Terr->GetTerritoryName().IsEmpty())
		{
			return Terr->GetTerritoryName();
		}

		// Fall back to nearest territory within 3200 cm so skirmishes near borders still name the landmark.
		const AIFTerritory* Nearest = nullptr;
		float BestDistSq = FMath::Square(3200.f);
		for (const TWeakObjectPtr<AIFTerritory>& TerrPtr : GS->GetRegisteredTerritories())
		{
			const AIFTerritory* const Terr = TerrPtr.Get();
			if (!IsValid(Terr) || Terr->GetTerritoryName().IsEmpty())
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(WorldLocation, Terr->GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Nearest = Terr;
			}
		}
		if (IsValid(Nearest))
		{
			return Nearest->GetTerritoryName();
		}
	}
	return FText::GetEmpty();
}

void UIFMinimapWidget::HandleStructureDamaged(AIFStructure* Structure, AActor* InstigatorActor, float DamageAmount)
{
	if (!IsValid(Structure) || DamageAmount <= 0.f || !IsValid(InstigatorActor))
	{
		return;
	}

	const uint8 PlayerTeam = ResolveLocalPlayerTeamId();
	if (Structure->GetGenericTeamId().GetId() != PlayerTeam)
	{
		return;
	}
	if (IFTeamUtils::SolveAttitude(FGenericTeamId(PlayerTeam), IFTeamUtils::GetActorTeamId(InstigatorActor)) != ETeamAttitude::Hostile)
	{
		return;
	}

	const bool bIsKeep = (Structure->GetStructureType() == EIFStructureType::Keep);
	const FVector Loc = Structure->GetActorLocation();
	const FText Place = FormatLocationSuffix(Loc);
	const FText Prefix = bIsKeep ? LOCTEXT("AlertKeepAttacked", "Keep under attack") : LOCTEXT("AlertBaseAttacked", "Base under attack");
	const FText FullLabel = Place.IsEmpty()
		? Prefix
		: FText::Format(LOCTEXT("AlertWithPlaceFmt", "{0} · {1}"), Prefix, Place);

	PushAttackAlert(Loc, FullLabel, bIsKeep);
}

void UIFMinimapWidget::HandleCharacterDamaged(AIFBaseCharacter* Character, AActor* InstigatorActor, float DamageAmount)
{
	if (!IsValid(Character) || DamageAmount <= 0.f || !IsValid(InstigatorActor))
	{
		return;
	}

	const uint8 PlayerTeam = ResolveLocalPlayerTeamId();
	if (Character->GetGenericTeamId().GetId() != PlayerTeam)
	{
		return;
	}
	if (IFTeamUtils::SolveAttitude(FGenericTeamId(PlayerTeam), IFTeamUtils::GetActorTeamId(InstigatorActor)) != ETeamAttitude::Hostile)
	{
		return;
	}

	const FVector Loc = Character->GetActorLocation();
	const FText Place = FormatLocationSuffix(Loc);
	const bool bIsHero = (Cast<AIFPlayerCharacter>(Character) != nullptr);
	const FText Prefix = bIsHero ? LOCTEXT("AlertHeroAttacked", "Commander under attack") : LOCTEXT("AlertUnitsAttacked", "Units under attack");
	const FText FullLabel = Place.IsEmpty()
		? Prefix
		: FText::Format(LOCTEXT("AlertWithPlaceFmt", "{0} · {1}"), Prefix, Place);

	PushAttackAlert(Loc, FullLabel, bIsHero);
}

void UIFMinimapWidget::HandleSiegeDamaged(AIFSiegeEngine* SiegeEngine, AActor* InstigatorActor, float DamageAmount)
{
	if (!IsValid(SiegeEngine) || DamageAmount <= 0.f || !IsValid(InstigatorActor))
	{
		return;
	}

	const uint8 PlayerTeam = ResolveLocalPlayerTeamId();
	if (SiegeEngine->GetGenericTeamId().GetId() != PlayerTeam)
	{
		return;
	}
	if (IFTeamUtils::SolveAttitude(FGenericTeamId(PlayerTeam), IFTeamUtils::GetActorTeamId(InstigatorActor)) != ETeamAttitude::Hostile)
	{
		return;
	}

	const FVector Loc = SiegeEngine->GetActorLocation();
	const FText Place = FormatLocationSuffix(Loc);
	const FText Prefix = LOCTEXT("AlertSiegeAttacked", "Siege under attack");
	const FText FullLabel = Place.IsEmpty()
		? Prefix
		: FText::Format(LOCTEXT("AlertWithPlaceFmt", "{0} · {1}"), Prefix, Place);

	PushAttackAlert(Loc, FullLabel, false);
}

void UIFMinimapWidget::HandleTerritoryCaptureProgressChanged(
	AIFTerritory* Territory,
	EIFTerritoryCaptureState State,
	uint8 CapturingTeamId,
	float Progress)
{
	if (!IsValid(Territory) || Progress <= 0.05f)
	{
		return;
	}
	if (State != EIFTerritoryCaptureState::Capturing && State != EIFTerritoryCaptureState::Contested)
	{
		return;
	}

	const uint8 PlayerTeam = ResolveLocalPlayerTeamId();
	if (Territory->GetGenericTeamId().GetId() != PlayerTeam || CapturingTeamId == PlayerTeam)
	{
		return;
	}

	const FVector Loc = Territory->GetFlagWorldLocation();
	const FText Place = Territory->GetTerritoryName();
	const FText FullLabel = Place.IsEmpty()
		? LOCTEXT("AlertTerritoryContested", "Territory contested")
		: FText::Format(LOCTEXT("AlertTerritoryContestedFmt", "{0} contested"), Place);

	PushAttackAlert(Loc, FullLabel, true);
}

void UIFMinimapWidget::PushAttackAlert(const FVector& WorldLocation, const FText& Label, bool bCritical)
{
	const double Now = FPlatformTime::Seconds();
	const float MergeRadiusSq = FMath::Square(FMath::Max(200.f, AlertMergeRadiusCm));

	// Coalesce nearby alerts so an active battle updates one clear alert instead of spamming.
	for (FIFMinimapAttackAlert& Existing : ActiveAlerts)
	{
		if (FVector::DistSquared2D(Existing.WorldLocation, WorldLocation) <= MergeRadiusSq)
		{
			Existing.WorldLocation = WorldLocation;
			Existing.LastRefreshedRealTime = Now;
			if (bCritical || !Existing.bIsCritical)
			{
				Existing.bIsCritical = Existing.bIsCritical || bCritical;
				if (!Label.IsEmpty())
				{
					Existing.Label = Label;
				}
			}
			RefreshAlertUI();
			return;
		}
	}

	FIFMinimapAttackAlert NewAlert;
	NewAlert.WorldLocation = WorldLocation;
	NewAlert.Label = Label.IsEmpty() ? LOCTEXT("AlertGeneric", "Under attack") : Label;
	NewAlert.bIsCritical = bCritical;
	NewAlert.LastRefreshedRealTime = Now;

	ActiveAlerts.Insert(MoveTemp(NewAlert), 0);
	const int32 MaxAlerts = FMath::Clamp(MaxVisibleAlerts, 1, 5);
	if (ActiveAlerts.Num() > MaxAlerts)
	{
		ActiveAlerts.SetNum(MaxAlerts);
	}

	RefreshAlertUI();
}

bool UIFMinimapWidget::ClickAttackAlert(int32 AlertIndex)
{
	if (!ActiveAlerts.IsValidIndex(AlertIndex))
	{
		return false;
	}

	const FVector TargetLocation = ActiveAlerts[AlertIndex].WorldLocation;
	if (const AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()))
	{
		if (UIFTacticalCommandComponent* const Tactical = PC->GetTacticalCommandComponent(); IsValid(Tactical))
		{
			Tactical->FocusCameraOnWorldLocation(TargetLocation, false);
			if (IsValid(MinimapCanvas))
			{
				MinimapCanvas->RefreshMapSnapshot();
			}
			return true;
		}
	}
	return false;
}

void UIFMinimapWidget::ClearAllAlerts()
{
	if (!ActiveAlerts.IsEmpty())
	{
		ActiveAlerts.Reset();
		RefreshAlertUI();
	}
}

void UIFMinimapWidget::PruneExpiredAlerts()
{
	if (ActiveAlerts.IsEmpty())
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const int32 Removed = ActiveAlerts.RemoveAll([Now, Lifetime = static_cast<double>(AlertLifetimeSeconds)](const FIFMinimapAttackAlert& Alert)
	{
		return (Now - Alert.LastRefreshedRealTime) >= Lifetime;
	});

	if (Removed > 0)
	{
		RefreshAlertUI();
	}
}

UIFMinimapAlertRowWidget* UIFMinimapWidget::AcquireAlertRow(int32 Index)
{
	if (!IsValid(AlertContainer) || Index < 0)
	{
		return nullptr;
	}
	if (PooledAlertRows.IsValidIndex(Index) && IsValid(PooledAlertRows[Index]))
	{
		return PooledAlertRows[Index];
	}

	UIFMinimapAlertRowWidget* const Row = CreateWidget<UIFMinimapAlertRowWidget>(this, UIFMinimapAlertRowWidget::StaticClass());
	if (!IsValid(Row))
	{
		return nullptr;
	}
	Row->OnAlertRowClicked.BindUObject(this, &UIFMinimapWidget::HandleAlertRowClicked);
	if (UVerticalBoxSlot* const BoxSlot = AlertContainer->AddChildToVerticalBox(Row))
	{
		BoxSlot->SetHorizontalAlignment(HAlign_Right);
		BoxSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	}

	while (PooledAlertRows.Num() <= Index)
	{
		PooledAlertRows.Add(nullptr);
	}
	PooledAlertRows[Index] = Row;
	return Row;
}

void UIFMinimapWidget::RefreshAlertUI()
{
	if (IsValid(MinimapCanvas))
	{
		MinimapCanvas->SetActiveAlerts(ActiveAlerts);
	}

	if (!IsValid(AlertContainer))
	{
		return;
	}

	const int32 Count = ActiveAlerts.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (UIFMinimapAlertRowWidget* const Row = AcquireAlertRow(Index); IsValid(Row))
		{
			const FIFMinimapAttackAlert& Alert = ActiveAlerts[Index];
			const FText DisplayText = FText::Format(LOCTEXT("AlertRowFmt", "!  {0}"), Alert.Label);
			Row->Configure(Index, DisplayText, Alert.bIsCritical, StyleAsset);
			Row->SetVisibility(ESlateVisibility::Visible);
		}
	}

	for (int32 Index = Count; Index < PooledAlertRows.Num(); ++Index)
	{
		if (IsValid(PooledAlertRows[Index]))
		{
			PooledAlertRows[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	AlertContainer->SetVisibility(Count > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UIFMinimapWidget::HandleAlertRowClicked(int32 AlertIndex)
{
	ClickAttackAlert(AlertIndex);
}

void UIFMinimapWidget::HandleTerritoryStandingsChanged(FIFTerritoryStandingsSnapshot Snapshot)
{
	EnsureTerritoriesBound();
	UpdateTerritoryCountHeader(Snapshot);
}

void UIFMinimapWidget::UpdateTerritoryCountHeader(const FIFTerritoryStandingsSnapshot& Snapshot)
{
	if (!IsValid(TerritoryCountText))
	{
		return;
	}

	const uint8 PlayerTeam = ResolveLocalPlayerTeamId();
	int32 PlayerOwned = 0;
	for (const FIFTerritoryFactionStanding& Row : Snapshot.Factions)
	{
		if (Row.TeamId == PlayerTeam)
		{
			PlayerOwned = Row.OwnedCount;
			break;
		}
	}

	TerritoryCountText->SetText(FText::Format(
		LOCTEXT("MinimapTerritoryCountFmt", "{0} / {1}"),
		FText::AsNumber(PlayerOwned),
		FText::AsNumber(Snapshot.TotalCount)));
}

#undef LOCTEXT_NAMESPACE
