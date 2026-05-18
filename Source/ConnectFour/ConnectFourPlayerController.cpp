#include "ConnectFourPlayerController.h"
#include "ConnectFourGameModeBase.h"
#include "ConnectFourHUD.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "InputCoreTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogConnectFour, Log, All);

AConnectFourPlayerController::AConnectFourPlayerController()
{
	bShowMouseCursor = true;
	DefaultMouseCursor = EMouseCursor::Hand;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void AConnectFourPlayerController::BeginPlay()
{
	Super::BeginPlay();

	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	bShowMouseCursor = true;

	if (UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		Settings->SetFullscreenMode(EWindowMode::Windowed);
		Settings->SetScreenResolution(FIntPoint(800, 600));
		Settings->ApplyResolutionSettings(false);
		UE_LOG(LogConnectFour, Log, TEXT("Forced windowed 800x600"));
	}

	UE_LOG(LogConnectFour, Log, TEXT("ConnectFour PlayerController BeginPlay: input ready"));
}

void AConnectFourPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AConnectFourPlayerController::HandleClick);
		InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AConnectFourPlayerController::HandleRestart);
		InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AConnectFourPlayerController::HandleExit);
		UE_LOG(LogConnectFour, Log, TEXT("ConnectFour PlayerController: bound LMB + R + Ctrl+E"));
	}
	else
	{
		UE_LOG(LogConnectFour, Warning, TEXT("ConnectFour PlayerController: InputComponent is null!"));
	}
}

void AConnectFourPlayerController::HandleClick()
{
	UWorld* World = GetWorld();
	AConnectFourGameModeBase* GM = World ? Cast<AConnectFourGameModeBase>(World->GetAuthGameMode()) : nullptr;
	const AConnectFourHUD* BoardHUD = Cast<AConnectFourHUD>(GetHUD());
	if (!GM || !BoardHUD)
	{
		UE_LOG(LogConnectFour, Warning, TEXT("HandleClick: GameMode or HUD missing"));
		return;
	}

	// Buttons take priority over board clicks.
	const EConnectFourButton HoveredBtn = BoardHUD->LastHoveredButton;
	if (HoveredBtn != EConnectFourButton::None)
	{
		UE_LOG(LogConnectFour, Log, TEXT("Button clicked: %d"), (int32)HoveredBtn);
		switch (HoveredBtn)
		{
		case EConnectFourButton::FindMatch:    GM->OnFindMatchClicked();    break;
		case EConnectFourButton::CancelSearch: GM->OnCancelSearchClicked(); break;
		case EConnectFourButton::StartGame:    GM->OnStartGameClicked();    break;
		case EConnectFourButton::BackToMenu:   GM->OnBackToMenuClicked();   break;
		default: break;
		}
		return;
	}

	// Otherwise route to board (only valid while Phase == Playing — gated inside TryDropAtColumn).
	const int32 Col = BoardHUD->LastHoveredColumn;
	if (Col < 0)
	{
		return;
	}
	const bool bDropped = GM->TryDropAtColumn(Col);
	UE_LOG(LogConnectFour, Log, TEXT("DropPiece column=%d -> %s"), Col, bDropped ? TEXT("ok") : TEXT("rejected"));
}

void AConnectFourPlayerController::HandleRestart()
{
	UE_LOG(LogConnectFour, Log, TEXT("HandleRestart fired"));
	if (UWorld* World = GetWorld())
	{
		if (AConnectFourGameModeBase* GM = Cast<AConnectFourGameModeBase>(World->GetAuthGameMode()))
		{
			// R only does something in GameOver — acts as the keyboard shortcut for "Back to Menu".
			if (GM->GetPhase() == EConnectFourPhase::GameOver)
			{
				GM->OnBackToMenuClicked();
			}
		}
	}
}

void AConnectFourPlayerController::HandleExit()
{
	const bool bCtrl = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
	if (!bCtrl)
	{
		return;
	}
	UE_LOG(LogConnectFour, Log, TEXT("Ctrl+E pressed - quitting"));
	ConsoleCommand(TEXT("quit"), true);
}
