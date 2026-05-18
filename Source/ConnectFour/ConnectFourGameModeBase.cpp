#include "ConnectFourGameModeBase.h"
#include "ConnectFourPlayerController.h"
#include "ConnectFourHUD.h"
#include "PlayFabSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogConnectFourGM, Log, All);

AConnectFourGameModeBase::AConnectFourGameModeBase()
{
	PlayerControllerClass = AConnectFourPlayerController::StaticClass();
	HUDClass = AConnectFourHUD::StaticClass();
	DefaultPawnClass = nullptr;
}

void AConnectFourGameModeBase::BeginPlay()
{
	Super::BeginPlay();

	UPlayFabSubsystem* PF = GetPlayFab();
	if (!PF)
	{
		UE_LOG(LogConnectFourGM, Warning, TEXT("BeginPlay: PlayFab subsystem missing — UI will sit on BootingLogin."));
		return;
	}

	LoginHandle               = PF->OnLoginComplete.AddUObject(this, &AConnectFourGameModeBase::HandleLoginComplete);
	MatchFoundHandle          = PF->OnMatchFound.AddUObject(this, &AConnectFourGameModeBase::HandleMatchFound);
	MatchFailedHandle         = PF->OnMatchFailed.AddUObject(this, &AConnectFourGameModeBase::HandleMatchFailed);
	PartyReadyHandle          = PF->OnPartyReady.AddUObject(this, &AConnectFourGameModeBase::HandlePartyReady);
	GameStartHandle           = PF->OnGameStart.AddUObject(this, &AConnectFourGameModeBase::HandleGameStart);
	OpponentMoveHandle        = PF->OnOpponentMove.AddUObject(this, &AConnectFourGameModeBase::HandleOpponentMove);
	OpponentDisconnectedHandle = PF->OnOpponentDisconnected.AddUObject(this, &AConnectFourGameModeBase::HandleOpponentDisconnected);

	if (PF->IsLoggedIn())
	{
		// Login may have completed before BeginPlay — replay it.
		HandleLoginComplete(true);
	}
}

void AConnectFourGameModeBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPlayFabSubsystem* PF = GetPlayFab())
	{
		PF->OnLoginComplete.Remove(LoginHandle);
		PF->OnMatchFound.Remove(MatchFoundHandle);
		PF->OnMatchFailed.Remove(MatchFailedHandle);
		PF->OnPartyReady.Remove(PartyReadyHandle);
		PF->OnGameStart.Remove(GameStartHandle);
		PF->OnOpponentMove.Remove(OpponentMoveHandle);
		PF->OnOpponentDisconnected.Remove(OpponentDisconnectedHandle);
	}
	Super::EndPlay(EndPlayReason);
}

UPlayFabSubsystem* AConnectFourGameModeBase::GetPlayFab() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UPlayFabSubsystem>() : nullptr;
}

bool AConnectFourGameModeBase::TryDropAtColumn(int32 Col)
{
	if (Phase != EConnectFourPhase::Playing)
	{
		return false;
	}
	if (IsAnimating())
	{
		return false;
	}
	if (Board.bGameOver)
	{
		return false;
	}
	// Online turn-gating: only let the local player drop on their own turn.
	if (Board.CurrentPlayer != LocalSide)
	{
		return false;
	}

	if (!ApplyMoveLocally(Col))
	{
		return false;
	}

	// Echo the local move out to the opponent.
	if (UPlayFabSubsystem* PF = GetPlayFab())
	{
		PF->SendMove(Col);
	}
	return true;
}

bool AConnectFourGameModeBase::ApplyMoveLocally(int32 Col)
{
	const int32 PendingRow = Board.NextOpenRow(Col);
	if (PendingRow < 0)
	{
		return false;
	}
	const EC4Piece DroppingPiece = Board.CurrentPlayer;

	if (!Board.DropPiece(Col))
	{
		return false;
	}

	AnimCol = Col;
	AnimRow = PendingRow;
	AnimPiece = DroppingPiece;
	AnimStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	if (Board.bGameOver)
	{
		EnterPhase(EConnectFourPhase::GameOver);
	}
	return true;
}

void AConnectFourGameModeBase::ResetGame()
{
	Board.Reset();
	AnimCol = -1;
	AnimRow = -1;
	AnimPiece = EC4Piece::Empty;
	AnimStartTime = 0.f;
}

// ============================================================================
// Phase transitions
// ============================================================================

void AConnectFourGameModeBase::EnterPhase(EConnectFourPhase NewPhase)
{
	if (Phase == NewPhase)
	{
		return;
	}
	UE_LOG(LogConnectFourGM, Log, TEXT("Phase: %d -> %d"), (int32)Phase, (int32)NewPhase);
	Phase = NewPhase;
}

void AConnectFourGameModeBase::RefreshLocalNameFromSubsystem()
{
	if (UPlayFabSubsystem* PF = GetPlayFab())
	{
		LocalPlayerName = PF->GetLocalDisplayName();
	}
}

FString AConnectFourGameModeBase::GetNameForSide(EC4Piece Side) const
{
	if (Side == EC4Piece::Empty)
	{
		return FString();
	}
	return Side == LocalSide ? LocalPlayerName : OpponentPlayerName;
}

FString AConnectFourGameModeBase::GetStatusText() const
{
	switch (Phase)
	{
	case EConnectFourPhase::BootingLogin:  return TEXT("Signing in...");
	case EConnectFourPhase::Menu:          return TEXT("Online");
	case EConnectFourPhase::Matchmaking:   return TEXT("Searching for opponent...");
	case EConnectFourPhase::Lobby:         return TEXT("Connected");
	case EConnectFourPhase::Playing:       return TEXT("Connected");
	case EConnectFourPhase::GameOver:      return TEXT("Round ended");
	default:                               return FString();
	}
}

// ============================================================================
// Button handlers
// ============================================================================

void AConnectFourGameModeBase::OnFindMatchClicked()
{
	if (Phase != EConnectFourPhase::Menu)
	{
		return;
	}
	UPlayFabSubsystem* PF = GetPlayFab();
	if (!PF || !PF->IsLoggedIn())
	{
		UE_LOG(LogConnectFourGM, Warning, TEXT("Find Match: not logged in yet."));
		return;
	}
	EnterPhase(EConnectFourPhase::Matchmaking);
	PF->FindMatch();
}

void AConnectFourGameModeBase::OnCancelSearchClicked()
{
	if (Phase != EConnectFourPhase::Matchmaking)
	{
		return;
	}
	if (UPlayFabSubsystem* PF = GetPlayFab())
	{
		PF->CancelMatch();
	}
	EnterPhase(EConnectFourPhase::Menu);
}

void AConnectFourGameModeBase::OnStartGameClicked()
{
	if (!IsStartGameEnabled())
	{
		return;
	}
	if (UPlayFabSubsystem* PF = GetPlayFab())
	{
		PF->StartGame();
	}
}

void AConnectFourGameModeBase::OnBackToMenuClicked()
{
	if (Phase != EConnectFourPhase::GameOver)
	{
		return;
	}
	if (UPlayFabSubsystem* PF = GetPlayFab())
	{
		PF->LeaveMatch();
	}
	OpponentPlayerName.Reset();
	bIsOwner = false;
	bPartyReady = false;
	LocalSide = EC4Piece::Red;
	ResetGame();
	EnterPhase(EConnectFourPhase::Menu);
}

// ============================================================================
// Subsystem event handlers
// ============================================================================

void AConnectFourGameModeBase::HandleLoginComplete(bool bSuccess)
{
	RefreshLocalNameFromSubsystem();
	if (bSuccess)
	{
		EnterPhase(EConnectFourPhase::Menu);
	}
	// On failure: stay on BootingLogin so the user sees "Signing in..." (will be retried by subsystem in later iteration).
}

void AConnectFourGameModeBase::HandleMatchFound(const FString& OpponentName, bool bLocalIsOwner)
{
	OpponentPlayerName = OpponentName;
	bIsOwner = bLocalIsOwner;
	bPartyReady = false;
	// Owner always plays Red (goes first). Non-owner is Yellow.
	LocalSide = bIsOwner ? EC4Piece::Red : EC4Piece::Yellow;
	// Move into the Lobby immediately so the Start Game button becomes visible
	// (it stays disabled until HandlePartyReady fires).
	if (Phase == EConnectFourPhase::Matchmaking)
	{
		EnterPhase(EConnectFourPhase::Lobby);
	}
}

void AConnectFourGameModeBase::HandleMatchFailed(const FString& Reason)
{
	UE_LOG(LogConnectFourGM, Log, TEXT("Match failed/cancelled: %s"), *Reason);
	OpponentPlayerName.Reset();
	bIsOwner = false;
	bPartyReady = false;
	if (Phase == EConnectFourPhase::Matchmaking || Phase == EConnectFourPhase::Lobby)
	{
		EnterPhase(EConnectFourPhase::Menu);
	}
}

void AConnectFourGameModeBase::HandlePartyReady()
{
	bPartyReady = true;
	if (Phase == EConnectFourPhase::Matchmaking)
	{
		EnterPhase(EConnectFourPhase::Lobby);
	}
}

void AConnectFourGameModeBase::HandleGameStart()
{
	ResetGame();
	EnterPhase(EConnectFourPhase::Playing);
}

void AConnectFourGameModeBase::HandleOpponentMove(int32 Column)
{
	UE_LOG(LogConnectFourGM, Log, TEXT("Opponent move received: column=%d"), Column);

	if (Phase != EConnectFourPhase::Playing)
	{
		UE_LOG(LogConnectFourGM, Warning,
			TEXT("Opponent move dropped — not in Playing phase (phase=%d). Move buffered moves are not supported."),
			(int32)Phase);
		return;
	}
	if (Board.CurrentPlayer == LocalSide)
	{
		UE_LOG(LogConnectFourGM, Warning,
			TEXT("Opponent move arrived but it's our turn (CurrentPlayer=%d, LocalSide=%d) — replaying anyway."),
			(int32)Board.CurrentPlayer, (int32)LocalSide);
	}
	if (!ApplyMoveLocally(Column))
	{
		UE_LOG(LogConnectFourGM, Error, TEXT("Failed to apply opponent move (col=%d) — board full or invalid."), Column);
	}
}

void AConnectFourGameModeBase::HandleOpponentDisconnected()
{
	UE_LOG(LogConnectFourGM, Log, TEXT("Opponent disconnected — returning to menu."));
	OpponentPlayerName.Reset();
	bIsOwner = false;
	bPartyReady = false;
	ResetGame();
	EnterPhase(EConnectFourPhase::Menu);
}

bool AConnectFourGameModeBase::IsAnimating() const
{
	if (AnimCol < 0)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const float Elapsed = World->GetTimeSeconds() - AnimStartTime;
	return Elapsed < AnimDuration;
}

float AConnectFourGameModeBase::GetAnimationT() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 1.f;
	}
	const float Elapsed = World->GetTimeSeconds() - AnimStartTime;
	return FMath::Clamp(Elapsed / AnimDuration, 0.f, 1.f);
}
