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
		Settings->SetScreenResolution(FIntPoint(1280, 720));
		Settings->ApplyResolutionSettings(false);
		UE_LOG(LogConnectFour, Log, TEXT("Forced windowed 1280x720"));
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
	const AConnectFourHUD* BoardHUD = Cast<AConnectFourHUD>(GetHUD());
	const int32 Col = BoardHUD ? BoardHUD->LastHoveredColumn : -1;
	UE_LOG(LogConnectFour, Log, TEXT("HandleClick fired. Column=%d"), Col);
	if (Col < 0)
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (AConnectFourGameModeBase* GM = Cast<AConnectFourGameModeBase>(World->GetAuthGameMode()))
		{
			const bool bDropped = GM->TryDropAtColumn(Col);
			UE_LOG(LogConnectFour, Log, TEXT("DropPiece column=%d -> %s"), Col, bDropped ? TEXT("ok") : TEXT("rejected"));
		}
		else
		{
			UE_LOG(LogConnectFour, Warning, TEXT("HandleClick: GameMode is not AConnectFourGameModeBase!"));
		}
	}
}

void AConnectFourPlayerController::HandleRestart()
{
	UE_LOG(LogConnectFour, Log, TEXT("HandleRestart fired"));
	if (UWorld* World = GetWorld())
	{
		if (AConnectFourGameModeBase* GM = Cast<AConnectFourGameModeBase>(World->GetAuthGameMode()))
		{
			GM->ResetGame();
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
