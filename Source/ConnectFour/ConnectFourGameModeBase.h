#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ConnectFourBoard.h"
#include "ConnectFourGameModeBase.generated.h"

/** High-level state of the online ConnectFour client. */
UENUM()
enum class EConnectFourPhase : uint8
{
	BootingLogin    UMETA(DisplayName = "Booting / logging in"),
	Menu            UMETA(DisplayName = "Menu"),
	Matchmaking     UMETA(DisplayName = "Matchmaking"),
	Lobby           UMETA(DisplayName = "Lobby"),
	Playing         UMETA(DisplayName = "Playing"),
	GameOver        UMETA(DisplayName = "Game over"),
};

UCLASS()
class CONNECTFOUR_API AConnectFourGameModeBase : public AGameModeBase
{
	GENERATED_BODY()

public:
	AConnectFourGameModeBase();

	static constexpr float AnimDuration = 0.30f;

	bool TryDropAtColumn(int32 Col);

private:
	/** Drops a piece without echoing to the network — shared by local input and opponent replay. */
	bool ApplyMoveLocally(int32 Col);

public:
	void ResetGame();

	const FConnectFourBoard& GetBoard() const { return Board; }

	bool IsAnimating() const;
	float GetAnimationT() const;
	int32 GetAnimColumn() const { return AnimCol; }
	int32 GetAnimTargetRow() const { return AnimRow; }
	EC4Piece GetAnimPiece() const { return AnimPiece; }

	// ===== Phase + identity =====

	EConnectFourPhase GetPhase() const { return Phase; }

	/** True only while the round is live AND not yet won. Drives "can the player click a column?". */
	bool IsBoardInteractive() const { return Phase == EConnectFourPhase::Playing && !Board.bGameOver; }
	/** True when it's actually the local player's turn to drop a piece (used to gate hover preview etc.). */
	bool IsLocalTurn() const { return IsBoardInteractive() && Board.CurrentPlayer == LocalSide; }

	/** True for any phase where the board geometry should still be rendered (Playing / GameOver). */
	bool ShouldRenderBoard() const { return Phase == EConnectFourPhase::Playing || Phase == EConnectFourPhase::GameOver; }

	const FString& GetLocalPlayerName() const { return LocalPlayerName; }
	const FString& GetOpponentPlayerName() const { return OpponentPlayerName; }

	/** Color the local player has been assigned for this round. Owner = Red (goes first). */
	EC4Piece GetLocalSide() const { return LocalSide; }
	EC4Piece GetOpponentSide() const { return LocalSide == EC4Piece::Red ? EC4Piece::Yellow : EC4Piece::Red; }

	bool IsLocalOwner() const { return bIsOwner; }

	/** True once both players are connected to the party network (drives Start Game enable state). */
	bool IsPartyReady() const { return bPartyReady; }

	/** Convenience for the HUD: should the "Start Game" button be clickable right now? */
	bool IsStartGameEnabled() const { return Phase == EConnectFourPhase::Lobby && bIsOwner && bPartyReady; }

	/** Display name for the player who currently holds the given piece color (or empty if Empty). */
	FString GetNameForSide(EC4Piece Side) const;

	/** Connection-state text for the status panel ("Connected", "Searching for opponent…", etc.). */
	FString GetStatusText() const;

	// ===== Button click handlers (dispatched by PlayerController via HUD hit-testing) =====
	void OnFindMatchClicked();
	void OnCancelSearchClicked();
	void OnStartGameClicked();
	void OnBackToMenuClicked();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	FConnectFourBoard Board;

	int32 AnimCol = -1;
	int32 AnimRow = -1;
	EC4Piece AnimPiece = EC4Piece::Empty;
	float AnimStartTime = 0.f;

	EConnectFourPhase Phase = EConnectFourPhase::BootingLogin;
	FString LocalPlayerName = TEXT("Player-?");
	FString OpponentPlayerName;
	EC4Piece LocalSide = EC4Piece::Red;  // Owner is always assigned Red (goes first)
	bool bIsOwner = false;
	bool bPartyReady = false;

	FDelegateHandle LoginHandle;
	FDelegateHandle MatchFoundHandle;
	FDelegateHandle MatchFailedHandle;
	FDelegateHandle PartyReadyHandle;
	FDelegateHandle GameStartHandle;
	FDelegateHandle OpponentMoveHandle;
	FDelegateHandle OpponentDisconnectedHandle;

	void HandleLoginComplete(bool bSuccess);
	void HandleMatchFound(const FString& OpponentName, bool bLocalIsOwner);
	void HandleMatchFailed(const FString& Reason);
	void HandlePartyReady();
	void HandleGameStart();
	void HandleOpponentMove(int32 Column);
	void HandleOpponentDisconnected();

	void RefreshLocalNameFromSubsystem();
	void EnterPhase(EConnectFourPhase NewPhase);

	class UPlayFabSubsystem* GetPlayFab() const;
};
