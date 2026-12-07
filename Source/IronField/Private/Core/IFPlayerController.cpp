#include "Core/IFPlayerController.h"

#include "Combat/IFTeamTypes.h"
#include "Economy/IFRecruitmentSubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Castle/IFBuildingComponent.h"
#include "Character/IFPlayerCharacter.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "UI/IFGameOverWidget.h"
#include "UI/IFTacticalHUDWidget.h"
#include "UI/IFVitalBarsWidget.h"

AIFPlayerController::AIFPlayerController()
{
	TacticalCommandComponent = CreateDefaultSubobject<UIFTacticalCommandComponent>(TEXT("TacticalCommand"));
	BuildingSystem = CreateDefaultSubobject<UIFBuildingComponent>(TEXT("BuildingSystem"));
}

void AIFPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}

	ApplyGameplayInputMode();

	if (IsValid(ControllerMappingContext))
	{
		if (UEnhancedInputLocalPlayerSubsystem* const InputSubsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			InputSubsystem->AddMappingContext(ControllerMappingContext, ControllerMappingPriority);
		}
	}

	if (APawn* const CurrentPawn = GetPawn())
	{
		EnsurePlayerHUDCreatedAndBound(CurrentPawn);
	}

	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameState* const GameState = World->GetGameState<AIFGameState>(); IsValid(GameState))
		{
			ObservedGameState = GameState;
			GameState->OnGameResultChanged.AddUniqueDynamic(this, &AIFPlayerController::HandleMatchResultChanged);
			// Catch match results applied before BeginPlay bound the delegate.
			if (GameState->GetMatchResult() != EIFGameResult::None)
			{
				HandleMatchResultChanged(GameState->GetMatchResult());
			}
		}
	}
}

void AIFPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsValid(ControllerMappingContext))
	{
		if (UEnhancedInputLocalPlayerSubsystem* const InputSubsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			InputSubsystem->RemoveMappingContext(ControllerMappingContext);
		}
	}

	if (AIFGameState* const GameState = ObservedGameState.Get(); IsValid(GameState))
	{
		GameState->OnGameResultChanged.RemoveDynamic(this, &AIFPlayerController::HandleMatchResultChanged);
	}
	ObservedGameState.Reset();

	if (IsValid(PlayerHUDWidget))
	{
		PlayerHUDWidget->UnbindVitalComponents();
		PlayerHUDWidget->RemoveFromParent();
		PlayerHUDWidget = nullptr;
	}

	ClosePauseMenu();

	if (IsValid(GameOverScreenWidget))
	{
		GameOverScreenWidget->RemoveFromParent();
		GameOverScreenWidget = nullptr;
	}

	Super::EndPlay(Reason);
}

void AIFPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	EnsurePlayerHUDCreatedAndBound(InPawn);
}

void AIFPlayerController::OnUnPossess()
{
	Super::OnUnPossess();

	if (IsValid(PlayerHUDWidget))
	{
		PlayerHUDWidget->UnbindVitalComponents();
	}

	SetInteractionPromptText(FText::GetEmpty());
}

void AIFPlayerController::EnsurePlayerHUDCreatedAndBound(APawn* InPawn)
{
	if (!IsLocalController())
	{
		return;
	}

	if (!IsValid(PlayerHUDWidget) && PlayerHUDWidgetClass)
	{
		PlayerHUDWidget = CreateWidget<UIFVitalBarsWidget>(this, PlayerHUDWidgetClass);
		if (IsValid(PlayerHUDWidget))
		{
			PlayerHUDWidget->AddToViewport();
		}
	}

	if (IsValid(PlayerHUDWidget))
	{
		if (const AIFPlayerCharacter* const PlayerChar = Cast<AIFPlayerCharacter>(InPawn))
		{
			PlayerHUDWidget->BindToVitalComponents(PlayerChar->GetHealthComponent(), PlayerChar->GetStaminaComponent());
		}
	}
}

void AIFPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (!IsValid(InputComponent))
	{
		return;
	}

	// Keep input ticking while paused so Enhanced Input still receives IA_Pause to unpause.
	InputComponent->SetTickableWhenPaused(true);

	if (!IsValid(PauseInputAction))
	{
		UE_LOG(LogIronField, Warning, TEXT("[IF-Input] PauseInputAction is not assigned on %s."), *GetName());
	}
	else if (UEnhancedInputComponent* const EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent))
	{
		EnhancedInput->BindAction(PauseInputAction, ETriggerEvent::Started, this, &AIFPlayerController::TogglePause);
	}

	if (IsValid(TacticalCommandComponent))
	{
		TacticalCommandComponent->SetupControllerInput(InputComponent);
	}
}

void AIFPlayerController::TogglePause()
{
	if (IsGameOverActive())
	{
		return;
	}

	// Consume Esc to cancel active Build Placement before opening the Pause Menu.
	if (!UGameplayStatics::IsGamePaused(this) && IsValid(BuildingSystem) && BuildingSystem->IsInBuildPlacementMode())
	{
		BuildingSystem->CancelBuildPlacement();
		return;
	}

	SetMatchPaused(!UGameplayStatics::IsGamePaused(this));
}

void AIFPlayerController::DebugTogglePause()
{
#if !UE_BUILD_SHIPPING
	TogglePause();
#endif
}

void AIFPlayerController::SetMatchPaused(bool bPaused)
{
	if (IsGameOverActive())
	{
		return;
	}

	if (bPaused && !PauseMenuWidgetClass)
	{
		UE_LOG(LogIronField, Warning, TEXT("[IF-Flow] PauseMenuWidgetClass is unset on %s; skipping pause to avoid a menu-less pause state."), *GetName());
		return;
	}

	if (IsValid(TacticalCommandComponent))
	{
		TacticalCommandComponent->HandleMatchPausedChanged(bPaused);
	}

	if (bPaused)
	{
		ShowPauseMenu();
		ApplyPauseInputMode();
	}
	else
	{
		ClosePauseMenu();
		if (IsValid(TacticalCommandComponent) && TacticalCommandComponent->IsTacticalModeActive())
		{
			ApplyTacticalInputMode();
		}
		else
		{
			ApplyGameplayInputMode();
		}
	}

	UGameplayStatics::SetGamePaused(this, bPaused);
}

void AIFPlayerController::ShowPauseMenu()
{
	if (!IsLocalController() || IsValid(PauseMenuWidget) || !PauseMenuWidgetClass)
	{
		return;
	}

	PauseMenuWidget = CreateWidget<UUserWidget>(this, PauseMenuWidgetClass);
	if (IsValid(PauseMenuWidget))
	{
		PauseMenuWidget->AddToViewport(90);
	}
}

void AIFPlayerController::ClosePauseMenu()
{
	if (IsValid(PauseMenuWidget))
	{
		PauseMenuWidget->RemoveFromParent();
		PauseMenuWidget = nullptr;
	}
}

void AIFPlayerController::HandleMatchResultChanged(EIFGameResult NewResult)
{
	if (NewResult != EIFGameResult::None)
	{
		ShowGameOverScreen(NewResult);
	}
}

void AIFPlayerController::ShowGameOverScreen(EIFGameResult Result)
{
	if (!IsLocalController() || bIsGameOver)
	{
		return;
	}

	if (IsValid(BuildingSystem))
	{
		BuildingSystem->CancelBuildPlacement();
		BuildingSystem->ClearSelectedStructure();
	}
	if (IsValid(TacticalCommandComponent))
	{
		TacticalCommandComponent->ExitTacticalMode(true);
	}
	ClosePauseMenu();

	if (GameOverScreenWidgetClass)
	{
		GameOverScreenWidget = CreateWidget<UIFGameOverWidget>(this, GameOverScreenWidgetClass);
	}

	if (!IsValid(GameOverScreenWidget))
	{
		UE_LOG(LogIronField, Error, TEXT("[IF-Flow] GameOverScreenWidgetClass is unset or failed to create on %s; keeping input recoverable (result=%d)."),
			*GetName(), static_cast<int32>(Result));
		return;
	}

	bIsGameOver = true;
	EIFMatchEndReason EndReason = EIFMatchEndReason::AllTerritoriesConquered;
	if (const UWorld* const World = GetWorld())
	{
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>())
		{
			EndReason = GS->GetMatchEndReason();
		}
	}
	GameOverScreenWidget->SetMatchResult(Result, EndReason);
	ApplyUIInputMode();
	UGameplayStatics::SetGamePaused(this, true);
	GameOverScreenWidget->AddToViewport(100);

	UE_LOG(LogIronField, Log, TEXT("[IF-Flow] Game over (result=%d)."), static_cast<int32>(Result));
}

void AIFPlayerController::RestartMatch()
{
	bIsGameOver = false;
	if (IsValid(GameOverScreenWidget))
	{
		GameOverScreenWidget->RemoveFromParent();
		GameOverScreenWidget = nullptr;
	}
	if (IsValid(TacticalCommandComponent))
	{
		TacticalCommandComponent->ExitTacticalMode(true);
	}
	UGameplayStatics::SetGamePaused(this, false);
	ApplyGameplayInputMode(true);
	RestartLevel();
}

void AIFPlayerController::ApplyGameplayInputMode(bool bFlushKeys)
{
	FInputModeGameOnly InputMode;
	SetInputMode(InputMode);
	bShowMouseCursor = false;
	if (IsValid(PlayerHUDWidget))
	{
		PlayerHUDWidget->SetTacticalOverlayActive(false);
	}
	if (bFlushKeys)
	{
		FlushPressedKeys();
	}
}

void AIFPlayerController::ApplyTacticalInputMode()
{
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::LockInFullscreen);
	SetInputMode(InputMode);
	bShowMouseCursor = true;
	if (IsValid(PlayerHUDWidget))
	{
		PlayerHUDWidget->SetTacticalOverlayActive(true);
	}
}

void AIFPlayerController::ApplyPauseInputMode()
{
	// Use GameAndUI instead of UIOnly so Enhanced Input still receives IA_Pause while paused.
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
	bShowMouseCursor = true;
}

void AIFPlayerController::ApplyUIInputMode()
{
	FInputModeUIOnly InputMode;
	if (IsValid(GameOverScreenWidget))
	{
		InputMode.SetWidgetToFocus(GameOverScreenWidget->TakeWidget());
	}
	SetInputMode(InputMode);
	bShowMouseCursor = true;
}

void AIFPlayerController::SetInteractionPromptText(const FText& PromptText)
{
	if (IsValid(PlayerHUDWidget))
	{
		PlayerHUDWidget->SetInteractionPrompt(PromptText);
	}
}

bool AIFPlayerController::RecruitCombatUnit()
{
	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			AIFStructure* const SelectedStructure = IsValid(BuildingSystem) ? BuildingSystem->GetSelectedStructure() : nullptr;
			return Recruit->RequestRecruit(IFTeamIds::TeamA, EIFRecruitUnitType::CombatUnit, SelectedStructure);
		}
	}
	return false;
}

bool AIFPlayerController::RecruitWorker()
{
	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			AIFStructure* const SelectedStructure = IsValid(BuildingSystem) ? BuildingSystem->GetSelectedStructure() : nullptr;
			return Recruit->RequestRecruit(IFTeamIds::TeamA, EIFRecruitUnitType::Worker, SelectedStructure);
		}
	}
	return false;
}