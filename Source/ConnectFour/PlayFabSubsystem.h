#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "PlayFabSubsystem.generated.h"

namespace PlayFab
{
    class UPlayFabClientAPI;
    class UPlayFabMultiplayerAPI;
}

DECLARE_LOG_CATEGORY_EXTERN(LogConnectFourPlayFab, Log, All);

DECLARE_MULTICAST_DELEGATE_OneParam(FOnPlayFabLoginComplete, bool /*bSuccess*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnPlayFabMatchFound, const FString& /*OpponentDisplayName*/, bool /*bLocalIsOwner*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnPlayFabMatchFailed, const FString& /*Reason*/);
DECLARE_MULTICAST_DELEGATE(FOnPlayFabPartyReady);
DECLARE_MULTICAST_DELEGATE(FOnPlayFabGameStart);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnPlayFabOpponentMove, int32 /*Column*/);
DECLARE_MULTICAST_DELEGATE(FOnPlayFabOpponentDisconnected);

/** Internal stage of the matchmaking → lobby → party pipeline. */
UENUM()
enum class EPlayFabMatchPhase : uint8
{
    None        UMETA(DisplayName = "None"),
    Searching   UMETA(DisplayName = "Searching"),
    Matched     UMETA(DisplayName = "Matched (waiting for party)"),
    PartyReady  UMETA(DisplayName = "Party ready"),
    Playing     UMETA(DisplayName = "Playing"),
};

/**
 * Owns all PlayFab state for the ConnectFour client:
 *   - LoginWithCustomID (Milestone 1) — runs at GameInstance startup.
 *   - Matchmaking ticket (Milestone 3 — currently STUBBED for UI work).
 *   - Lobby / Party network handles (Milestones 4-5 — currently STUBBED).
 *   - Move messages (Milestone 6 — currently STUBBED).
 *
 * Lives across map changes and is the single PlayFab entry point for the rest
 * of the game (GameMode, HUD, PlayerController). PlayFab includes stay out
 * of those classes; they only see this subsystem's typed interface.
 */
UCLASS(Config = Game)
class CONNECTFOUR_API UPlayFabSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    /**
     * Name of the matchmaking queue created in PlayFab Game Manager (Milestone 2).
     * Configured in DefaultGame.ini under [/Script/ConnectFour.PlayFabSubsystem].
     */
    UPROPERTY(Config)
    FString MatchmakingQueueName = TEXT("connectfour_2p");

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Kick off LoginWithCustomID. Idempotent: no-op if already logged in or in flight. */
    void Login();

private:
    /** Internal: attempt count, used by retry-on-transient-error in Login(). */
    int32 LoginAttempts = 0;
    static constexpr int32 MaxLoginAttempts = 4;
    void ScheduleLoginRetry(float DelaySeconds);
    FTSTicker::FDelegateHandle LoginRetryTicker;

public:

    bool IsLoggedIn() const { return bLoggedIn; }

    /** Master account id returned by Client/LoginWithCustomID. */
    const FString& GetPlayFabId() const { return PlayFabId; }

    /** title_player_account entity (Id + Type) — used for Multiplayer/Lobby/Party calls. */
    const FString& GetEntityId()    const { return EntityId; }
    const FString& GetEntityType()  const { return EntityType; }

    /** Entity Token — the credential for all entity-scoped PlayFab APIs. Expires ~24h. */
    const FString& GetEntityToken() const { return EntityToken; }

    /** Classic Client API session ticket — used by matchmaking REST endpoints. */
    const FString& GetSessionTicket() const { return SessionTicket; }

    /** Broadcast exactly once per Login() attempt with the result. Subscribe before calling Login(). */
    FOnPlayFabLoginComplete OnLoginComplete;

    // ===== Display names =====

    /**
     * Short, human-readable display name for the local player.
     * Derived from the PlayFabId (e.g. "Player-9931"). Returns "Player-?" until login completes.
     */
    FString GetLocalDisplayName() const;

    /** Display name reported by the matchmaker for the remote player. Empty before OnMatchFound fires. */
    const FString& GetOpponentDisplayName() const { return OpponentDisplayName; }

    /** True if the local player is the lobby/party owner (the one allowed to click "Start Game"). */
    bool IsLocalPlayerOwner() const { return bIsOwner; }

    // ===== Matchmaking / party / game-start API =====

    /** Begin matchmaking. STUB: simulates a successful pairing after ~1.5 s, with party ready ~1 s later. */
    void FindMatch();

    /** Abort an in-flight matchmaking search. STUB: clears the simulation tickers. */
    void CancelMatch();

    /** Owner-only. Tells the remote player the host wants to start the round. STUB: fires OnGameStart locally. */
    void StartGame();

    /** Send a piece-drop to the opponent. STUB: no-op + log; replaced in Milestone 6. */
    void SendMove(int32 Column);

    /** Tear down current match state and return to menu. */
    void LeaveMatch();

    /** Current matchmaking pipeline stage. */
    EPlayFabMatchPhase GetMatchPhase() const { return MatchPhase; }

    bool IsSearching()  const { return MatchPhase == EPlayFabMatchPhase::Searching; }
    bool IsMatched()    const { return MatchPhase == EPlayFabMatchPhase::Matched || MatchPhase == EPlayFabMatchPhase::PartyReady || MatchPhase == EPlayFabMatchPhase::Playing; }
    bool IsPartyReady() const { return MatchPhase == EPlayFabMatchPhase::PartyReady || MatchPhase == EPlayFabMatchPhase::Playing; }
    bool IsPlaying()    const { return MatchPhase == EPlayFabMatchPhase::Playing; }

    FOnPlayFabMatchFound          OnMatchFound;
    FOnPlayFabMatchFailed         OnMatchFailed;
    FOnPlayFabPartyReady          OnPartyReady;
    FOnPlayFabGameStart           OnGameStart;
    FOnPlayFabOpponentMove        OnOpponentMove;
    FOnPlayFabOpponentDisconnected OnOpponentDisconnected;

private:
    TSharedPtr<PlayFab::UPlayFabClientAPI> ClientAPI;
    TSharedPtr<PlayFab::UPlayFabMultiplayerAPI> MultiplayerAPI;

    bool bLoginInFlight = false;
    bool bLoggedIn = false;

    FString CustomId;
    FString PlayFabId;
    FString EntityId;
    FString EntityType;
    FString EntityToken;
    FString SessionTicket;

    // Match state
    EPlayFabMatchPhase MatchPhase = EPlayFabMatchPhase::None;
    bool bIsOwner = false;
    FString OpponentDisplayName;
    FString OpponentEntityId;
    FString OpponentEntityType;

    // Active matchmaking ticket (Milestone 3).
    FString ActiveTicketId;
    FString MatchId;
    FString PendingArrangementString;
    FTSTicker::FDelegateHandle TicketPollTicker;

    // Active arranged lobby (Milestone 4).
    FString LobbyId;
    bool bJoinLobbyInFlight = false;
    bool bGetLobbyInFlight = false;
    bool bPartyReadyBroadcast = false;
    bool bGameStartBroadcast = false;
    /** True when we expect the opponent to move (or, before game start, to send a Started signal).
     *  Drives the polling cadence so we only hit GetLobby fast when there's actually something to wait for. */
    bool bAwaitingRemoteUpdate = false;
    int32 LocalMoveCounter = 0;
    int32 LastSeenOpponentMoveIndex = -1;
    uint32 LastLobbyChangeNumber = 0;
    FTSTicker::FDelegateHandle LobbyPollTicker;
    /** Current backoff delay in seconds — bumped on 429/5xx, reset on success. */
    float LobbyPollBackoffSeconds = 0.0f;

    // Held over from M2 stub — reused by M4 for lobby polling later.
    FTSTicker::FDelegateHandle StubMatchFoundTicker;
    FTSTicker::FDelegateHandle StubPartyReadyTicker;

    static constexpr float TicketPollIntervalSeconds = 6.0f;  // PlayFab rate limit: 10 calls / 30 s per ticket
    static constexpr int32 TicketGiveUpSeconds = 120;          // Server-side timeout
    /** Polling cadence when actively waiting on a remote update (other member to join, host's Start, opponent's move).
     *  2 s = 30 GetLobby/min/client — well under PlayFab's per-entity quota (~240/min).
     *  Two clients on the SAME PC will share a per-IP client-API limit and may need a higher value;
     *  for cross-machine play this is comfortable. */
    static constexpr float LobbyPollAwaitingSeconds = 2.0f;
    /** Polling cadence when no remote update is expected soon (our turn to think). */
    static constexpr float LobbyPollIdleSeconds = 10.0f;
    /** Delay between sending our move and the first follow-up poll. The opponent
     *  needs at least one of their own polls to see our move and respond, so polling
     *  immediately is wasted budget — wait roughly 1.5x their poll cadence. */
    static constexpr float LobbyPollAfterSendSeconds = 3.0f;
    /** Cap exponential backoff on transient errors (429/5xx). */
    static constexpr float LobbyPollMaxBackoffSeconds = 15.0f;
    static constexpr int32 LobbyMaxPlayers = 2;

    void ClearStubTickers();
    void ClearTicketPollTicker();
    void ClearLobbyPollTicker();
    void ResetMatchState();

    // Milestone 3 internals.
    void PollMatchmakingTicket();
    void HandleTicketStatus(const FString& Status);
    void FetchMatchDetails();
    static FString DeriveDisplayNameFromEntityId(const FString& InEntityId);

    // Milestone 4 internals.
    void JoinArrangedLobbyForMatch();
    void ScheduleLobbyPoll(float DelaySeconds);
    void PollLobby();
    void LeaveLobbyIfAny();
};
