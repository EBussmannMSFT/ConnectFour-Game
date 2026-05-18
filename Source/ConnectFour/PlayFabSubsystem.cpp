#include "PlayFabSubsystem.h"

#include "PlayFabConfig.h"
#include "PlayFabRuntimeSettings.h"

#include "Core/PlayFabClientAPI.h"
#include "Core/PlayFabClientDataModels.h"
#include "Core/PlayFabMultiplayerAPI.h"
#include "Core/PlayFabMultiplayerDataModels.h"
#include "Core/PlayFabError.h"

DEFINE_LOG_CATEGORY(LogConnectFourPlayFab);

void UPlayFabSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    const UPlayFabRuntimeSettings* RuntimeSettings = GetDefault<UPlayFabRuntimeSettings>();
    if (!RuntimeSettings || RuntimeSettings->TitleId.IsEmpty()
        || RuntimeSettings->TitleId.Equals(TEXT("<YOUR_TITLE_ID>")))
    {
        UE_LOG(LogConnectFourPlayFab, Error,
            TEXT("PlayFab Title ID is not set. Open Edit > Project Settings > Plugins > PlayFab and paste your Title ID, ")
            TEXT("or set [/Script/PlayFabCommon.PlayFabRuntimeSettings] TitleId=... in Config/DefaultEngine.ini, then restart the editor."));
        return;
    }

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("PlayFab subsystem starting. TitleId=%s QueueName=%s"),
        *RuntimeSettings->TitleId, *MatchmakingQueueName);

    ClientAPI       = MakeShared<PlayFab::UPlayFabClientAPI>();
    MultiplayerAPI  = MakeShared<PlayFab::UPlayFabMultiplayerAPI>();
    Login();
}

void UPlayFabSubsystem::Deinitialize()
{
    if (LoginRetryTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(LoginRetryTicker);
        LoginRetryTicker.Reset();
    }
    LeaveLobbyIfAny();
    ClearStubTickers();
    ClearTicketPollTicker();
    ClearLobbyPollTicker();
    MultiplayerAPI.Reset();
    ClientAPI.Reset();
    Super::Deinitialize();
}

// ============================================================================
// Display name helpers
// ============================================================================

FString UPlayFabSubsystem::DeriveDisplayNameFromEntityId(const FString& InEntityId)
{
    if (InEntityId.IsEmpty())
    {
        return TEXT("Player-?");
    }
    const int32 Take = FMath::Min(4, InEntityId.Len());
    return FString::Printf(TEXT("Player-%s"), *InEntityId.Right(Take));
}

FString UPlayFabSubsystem::GetLocalDisplayName() const
{
    // Derived from EntityId (not PlayFabId) so it lines up with how we name the
    // opponent — matchmaking only returns FEntityKey for remote players.
    return DeriveDisplayNameFromEntityId(EntityId);
}

// ============================================================================
// Matchmaking + party + game-start state machine
//
// CURRENT STATE (Milestone 4): real matchmaking + arranged lobby for state sync.
//
// Pipeline:
//   FindMatch()
//     -> CreateMatchmakingTicket
//        -> GetMatchmakingTicket (poll every TicketPollIntervalSeconds)
//           -> on Status="Matched": GetMatch
//              -> derive opponent display name + deterministic host (lowest entity Id)
//              -> broadcast OnMatchFound
//              -> JoinArrangedLobby (Milestone 4)
//                 -> on success: start GetLobby polling every LobbyPollIntervalSeconds
//                    -> when Members.Num()==2 first time: broadcast OnPartyReady
//                    -> when host's MemberData["Started"]=="1": broadcast OnGameStart
//                    -> on each new "M<N>" key in opponent's MemberData:
//                       broadcast OnOpponentMove(parsedColumn)
//                    -> when Members.Num() drops below 2: broadcast OnOpponentDisconnected
//
//   StartGame()  [host only] -> UpdateLobby(MemberData["Started"]="1") + local OnGameStart
//   SendMove(C) -> UpdateLobby(MemberData["M<LocalMoveCounter>"]=<C>) + ++LocalMoveCounter
//   CancelMatch / LeaveMatch -> CancelMatchmakingTicket (if ticketed) + LeaveLobby (if joined)
// ============================================================================

void UPlayFabSubsystem::FindMatch()
{
    if (!bLoggedIn)
    {
        UE_LOG(LogConnectFourPlayFab, Warning, TEXT("FindMatch ignored: not logged in yet."));
        OnMatchFailed.Broadcast(TEXT("Not logged in"));
        return;
    }
    if (MatchPhase != EPlayFabMatchPhase::None)
    {
        UE_LOG(LogConnectFourPlayFab, Warning, TEXT("FindMatch ignored: already in match phase %d."), (int32)MatchPhase);
        return;
    }
    if (!MultiplayerAPI.IsValid())
    {
        UE_LOG(LogConnectFourPlayFab, Error, TEXT("FindMatch ignored: MultiplayerAPI not initialised."));
        OnMatchFailed.Broadcast(TEXT("Internal error"));
        return;
    }
    if (EntityId.IsEmpty() || EntityType.IsEmpty())
    {
        UE_LOG(LogConnectFourPlayFab, Error, TEXT("FindMatch ignored: entity not populated (EntityId=%s, EntityType=%s)."),
            *EntityId, *EntityType);
        OnMatchFailed.Broadcast(TEXT("Entity unavailable"));
        return;
    }

    PlayFab::MultiplayerModels::FCreateMatchmakingTicketRequest Request;
    Request.QueueName            = MatchmakingQueueName;
    Request.GiveUpAfterSeconds   = TicketGiveUpSeconds;
    Request.Creator.Entity.Id    = EntityId;
    Request.Creator.Entity.Type  = EntityType;
    // No attributes / MembersToMatchWith — solo queue with no skill rules.

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("CreateMatchmakingTicket: Queue=%s GiveUp=%ds Entity=%s/%s"),
        *Request.QueueName, Request.GiveUpAfterSeconds, *Request.Creator.Entity.Type, *Request.Creator.Entity.Id);

    MatchPhase = EPlayFabMatchPhase::Searching;

    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FCreateMatchmakingTicketDelegate::CreateLambda(
        [WeakThis](const PlayFab::MultiplayerModels::FCreateMatchmakingTicketResult& Result)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self || Self->MatchPhase != EPlayFabMatchPhase::Searching)
            {
                return;
            }
            Self->ActiveTicketId = Result.TicketId;
            UE_LOG(LogConnectFourPlayFab, Log, TEXT("CreateMatchmakingTicket OK: TicketId=%s — polling every %.1fs."),
                *Self->ActiveTicketId, TicketPollIntervalSeconds);

            // Schedule first poll after the standard interval so we don't immediately
            // burn one of the 10-calls-per-30s rate-limit slots on a ticket that's
            // certainly still in WaitingForPlayers.
            Self->ClearTicketPollTicker();
            Self->TicketPollTicker = FTSTicker::GetCoreTicker().AddTicker(
                FTickerDelegate::CreateLambda([WeakThis](float /*Delta*/) -> bool
                {
                    if (UPlayFabSubsystem* S = WeakThis.Get())
                    {
                        S->TicketPollTicker.Reset();
                        S->PollMatchmakingTicket();
                    }
                    return false; // one-shot; re-armed inside PollMatchmakingTicket
                }),
                TicketPollIntervalSeconds);
        });

    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [WeakThis](const PlayFab::FPlayFabCppError& Error)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }
            UE_LOG(LogConnectFourPlayFab, Error,
                TEXT("CreateMatchmakingTicket FAILED: HttpCode=%d ErrorCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, Error.ErrorCode, *Error.ErrorName, *Error.ErrorMessage);
            Self->ResetMatchState();
            Self->OnMatchFailed.Broadcast(Error.ErrorMessage.IsEmpty() ? TEXT("Matchmaking error") : Error.ErrorMessage);
        });

    MultiplayerAPI->CreateMatchmakingTicket(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::PollMatchmakingTicket()
{
    if (MatchPhase != EPlayFabMatchPhase::Searching)
    {
        return;
    }
    if (ActiveTicketId.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        return;
    }

    PlayFab::MultiplayerModels::FGetMatchmakingTicketRequest Request;
    Request.QueueName    = MatchmakingQueueName;
    Request.TicketId     = ActiveTicketId;
    Request.EscapeObject = false;

    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);
    const FString ExpectedTicket = ActiveTicketId;

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FGetMatchmakingTicketDelegate::CreateLambda(
        [WeakThis, ExpectedTicket](const PlayFab::MultiplayerModels::FGetMatchmakingTicketResult& Result)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self || Self->MatchPhase != EPlayFabMatchPhase::Searching || Self->ActiveTicketId != ExpectedTicket)
            {
                // Local state moved on (cancelled, fresh ticket, etc.) — drop stale response.
                return;
            }

            UE_LOG(LogConnectFourPlayFab, Log, TEXT("GetMatchmakingTicket: Ticket=%s Status=%s MatchId=%s Members=%d"),
                *Result.TicketId, *Result.Status, *Result.MatchId, Result.Members.Num());

            if (!Result.MatchId.IsEmpty())
            {
                Self->MatchId = Result.MatchId;
            }
            Self->HandleTicketStatus(Result.Status);
        });

    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [WeakThis, ExpectedTicket](const PlayFab::FPlayFabCppError& Error)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self || Self->ActiveTicketId != ExpectedTicket)
            {
                return;
            }
            UE_LOG(LogConnectFourPlayFab, Warning,
                TEXT("GetMatchmakingTicket FAILED (will retry): HttpCode=%d ErrorCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, Error.ErrorCode, *Error.ErrorName, *Error.ErrorMessage);

            // Transient HTTP/network errors shouldn't kill the search — reschedule.
            Self->ClearTicketPollTicker();
            if (Self->MatchPhase == EPlayFabMatchPhase::Searching)
            {
                Self->TicketPollTicker = FTSTicker::GetCoreTicker().AddTicker(
                    FTickerDelegate::CreateLambda([WeakThis](float) -> bool
                    {
                        if (UPlayFabSubsystem* S = WeakThis.Get())
                        {
                            S->TicketPollTicker.Reset();
                            S->PollMatchmakingTicket();
                        }
                        return false;
                    }),
                    TicketPollIntervalSeconds);
            }
        });

    MultiplayerAPI->GetMatchmakingTicket(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::HandleTicketStatus(const FString& Status)
{
    // PlayFab matchmaking ticket statuses:
    //   "WaitingForPlayers" / "WaitingForMatch" / "WaitingForServer" -> keep polling
    //   "Matched"                                                    -> fetch the match
    //   "Canceled"                                                   -> stop, broadcast failure
    if (Status.Equals(TEXT("Matched"), ESearchCase::IgnoreCase))
    {
        ClearTicketPollTicker();
        FetchMatchDetails();
        return;
    }
    if (Status.Equals(TEXT("Canceled"), ESearchCase::IgnoreCase))
    {
        ClearTicketPollTicker();
        const FString OldTicket = ActiveTicketId;
        ResetMatchState();
        UE_LOG(LogConnectFourPlayFab, Log, TEXT("Ticket %s was Canceled by server."), *OldTicket);
        OnMatchFailed.Broadcast(TEXT("Search timed out"));
        return;
    }

    // Default: still searching — re-arm the poll timer.
    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);
    ClearTicketPollTicker();
    TicketPollTicker = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateLambda([WeakThis](float) -> bool
        {
            if (UPlayFabSubsystem* S = WeakThis.Get())
            {
                S->TicketPollTicker.Reset();
                S->PollMatchmakingTicket();
            }
            return false;
        }),
        TicketPollIntervalSeconds);
}

void UPlayFabSubsystem::FetchMatchDetails()
{
    if (MatchId.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        UE_LOG(LogConnectFourPlayFab, Error, TEXT("FetchMatchDetails: MatchId is empty or API gone."));
        ResetMatchState();
        OnMatchFailed.Broadcast(TEXT("Match details unavailable"));
        return;
    }

    PlayFab::MultiplayerModels::FGetMatchRequest Request;
    Request.MatchId               = MatchId;
    Request.QueueName             = MatchmakingQueueName;
    Request.ReturnMemberAttributes = false;
    Request.EscapeObject          = false;

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("GetMatch: MatchId=%s Queue=%s"), *Request.MatchId, *Request.QueueName);

    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FGetMatchDelegate::CreateLambda(
        [WeakThis](const PlayFab::MultiplayerModels::FGetMatchResult& Result)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }

            UE_LOG(LogConnectFourPlayFab, Log, TEXT("GetMatch OK: MatchId=%s Members=%d Arrangement=%s"),
                *Result.MatchId, Result.Members.Num(), *Result.ArrangementString);

            // Find the opponent — any member whose entity Id != ours.
            FString FoundOpponentId;
            FString FoundOpponentType;
            for (const PlayFab::MultiplayerModels::FMatchmakingPlayerWithTeamAssignment& M : Result.Members)
            {
                UE_LOG(LogConnectFourPlayFab, Verbose, TEXT("  Member: %s/%s Team=%s"),
                    *M.Entity.Type, *M.Entity.Id, *M.TeamId);
                if (!M.Entity.Id.Equals(Self->EntityId, ESearchCase::IgnoreCase))
                {
                    FoundOpponentId   = M.Entity.Id;
                    FoundOpponentType = M.Entity.Type;
                }
            }

            if (FoundOpponentId.IsEmpty())
            {
                UE_LOG(LogConnectFourPlayFab, Error, TEXT("GetMatch returned no opponent member (Members=%d). Aborting."),
                    Result.Members.Num());
                Self->ResetMatchState();
                Self->OnMatchFailed.Broadcast(TEXT("No opponent in match"));
                return;
            }

            Self->OpponentEntityId      = FoundOpponentId;
            Self->OpponentEntityType    = FoundOpponentType;
            Self->OpponentDisplayName   = DeriveDisplayNameFromEntityId(FoundOpponentId);
            // Deterministic host election: lowest entity Id (case-insensitive lex)
            // wins owner status. Both clients reach the same answer with no
            // additional message exchange.
            Self->bIsOwner = Self->EntityId.Compare(FoundOpponentId, ESearchCase::IgnoreCase) < 0;
            Self->MatchPhase = EPlayFabMatchPhase::Matched;

            UE_LOG(LogConnectFourPlayFab, Log, TEXT("Match resolved. Opponent=%s/%s (%s) — local is %s."),
                *FoundOpponentType, *FoundOpponentId, *Self->OpponentDisplayName,
                Self->bIsOwner ? TEXT("HOST") : TEXT("GUEST"));

            Self->OnMatchFound.Broadcast(Self->OpponentDisplayName, Self->bIsOwner);

            // Milestone 4: join the arranged lobby created by the matchmaker.
            // OnPartyReady is broadcast later, when GetLobby polling first sees
            // both members in the lobby.
            Self->PendingArrangementString = Result.ArrangementString;
            Self->JoinArrangedLobbyForMatch();
        });

    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [WeakThis](const PlayFab::FPlayFabCppError& Error)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }
            UE_LOG(LogConnectFourPlayFab, Error,
                TEXT("GetMatch FAILED: HttpCode=%d ErrorCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, Error.ErrorCode, *Error.ErrorName, *Error.ErrorMessage);
            Self->ResetMatchState();
            Self->OnMatchFailed.Broadcast(Error.ErrorMessage.IsEmpty() ? TEXT("Match details error") : Error.ErrorMessage);
        });

    MultiplayerAPI->GetMatch(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::CancelMatch()
{
    if (MatchPhase == EPlayFabMatchPhase::None)
    {
        return;
    }
    UE_LOG(LogConnectFourPlayFab, Log, TEXT("CancelMatch (phase=%d, ticket=%s, lobby=%s)."),
        (int32)MatchPhase, *ActiveTicketId, *LobbyId);

    // Fire-and-forget server-side cancel if we still have a live ticket. Local
    // state is reset regardless so the UI returns to Menu immediately.
    if (!ActiveTicketId.IsEmpty() && MultiplayerAPI.IsValid())
    {
        PlayFab::MultiplayerModels::FCancelMatchmakingTicketRequest Request;
        Request.QueueName = MatchmakingQueueName;
        Request.TicketId  = ActiveTicketId;

        const FString TicketCopy = ActiveTicketId;
        auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FCancelMatchmakingTicketDelegate::CreateLambda(
            [TicketCopy](const PlayFab::MultiplayerModels::FCancelMatchmakingTicketResult&)
            {
                UE_LOG(LogConnectFourPlayFab, Log, TEXT("CancelMatchmakingTicket OK: %s"), *TicketCopy);
            });
        auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
            [TicketCopy](const PlayFab::FPlayFabCppError& Error)
            {
                UE_LOG(LogConnectFourPlayFab, Warning,
                    TEXT("CancelMatchmakingTicket %s FAILED (ignored): HttpCode=%d ErrorName=%s"),
                    *TicketCopy, Error.HttpCode, *Error.ErrorName);
            });

        MultiplayerAPI->CancelMatchmakingTicket(Request, SuccessDelegate, ErrorDelegate);
    }

    LeaveLobbyIfAny();
    ClearTicketPollTicker();
    ClearLobbyPollTicker();
    ClearStubTickers();
    ResetMatchState();
    OnMatchFailed.Broadcast(TEXT("Cancelled"));
}

void UPlayFabSubsystem::StartGame()
{
    if (!IsPartyReady())
    {
        UE_LOG(LogConnectFourPlayFab, Warning, TEXT("StartGame ignored: party not ready (phase=%d)."), (int32)MatchPhase);
        return;
    }
    if (!bIsOwner)
    {
        UE_LOG(LogConnectFourPlayFab, Warning, TEXT("StartGame ignored: only the host can start the game."));
        return;
    }
    if (LobbyId.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        UE_LOG(LogConnectFourPlayFab, Error, TEXT("StartGame ignored: no lobby joined yet (LobbyId='%s')."), *LobbyId);
        return;
    }

    // Host writes "Started=1" into its own MemberData. Guest's GetLobby poll
    // sees that value in the host's Member entry and broadcasts OnGameStart
    // locally. We optimistically broadcast on the host immediately for snappy
    // UX (no need to wait for the round-trip back through the lobby service).
    PlayFab::MultiplayerModels::FUpdateLobbyRequest Request;
    Request.LobbyId = LobbyId;
    TSharedRef<PlayFab::MultiplayerModels::FEntityKey> SelfKey = MakeShared<PlayFab::MultiplayerModels::FEntityKey>();
    SelfKey->Id   = EntityId;
    SelfKey->Type = EntityType;
    Request.MemberEntity = SelfKey;
    Request.MemberData.Add(TEXT("Started"), TEXT("1"));

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("StartGame: writing MemberData[\"Started\"]=1 (host=%s)."), *EntityId);

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FUpdateLobbyDelegate::CreateLambda(
        [](const PlayFab::MultiplayerModels::FLobbyEmptyResult&)
        {
            UE_LOG(LogConnectFourPlayFab, Log, TEXT("UpdateLobby(Started=1) OK."));
        });
    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [](const PlayFab::FPlayFabCppError& Error)
        {
            UE_LOG(LogConnectFourPlayFab, Error,
                TEXT("UpdateLobby(Started=1) FAILED: HttpCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, *Error.ErrorName, *Error.ErrorMessage);
        });

    MultiplayerAPI->UpdateLobby(Request, SuccessDelegate, ErrorDelegate);

    bGameStartBroadcast = true;
    // Host moves first — we're not waiting on the opponent yet, so allow slow polling.
    bAwaitingRemoteUpdate = false;
    MatchPhase = EPlayFabMatchPhase::Playing;
    OnGameStart.Broadcast();
}

void UPlayFabSubsystem::SendMove(int32 Column)
{
    if (!IsPlaying())
    {
        UE_LOG(LogConnectFourPlayFab, Warning, TEXT("SendMove(%d) ignored: not in Playing phase."), Column);
        return;
    }
    if (LobbyId.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        UE_LOG(LogConnectFourPlayFab, Error, TEXT("SendMove(%d) ignored: no lobby (LobbyId='%s')."), Column, *LobbyId);
        return;
    }

    const int32 MoveIndex = LocalMoveCounter++;
    const FString Key   = FString::Printf(TEXT("M%d"), MoveIndex);
    const FString Value = FString::FromInt(Column);

    PlayFab::MultiplayerModels::FUpdateLobbyRequest Request;
    Request.LobbyId = LobbyId;
    TSharedRef<PlayFab::MultiplayerModels::FEntityKey> SelfKey = MakeShared<PlayFab::MultiplayerModels::FEntityKey>();
    SelfKey->Id   = EntityId;
    SelfKey->Type = EntityType;
    Request.MemberEntity = SelfKey;
    Request.MemberData.Add(Key, Value);

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("SendMove: %s=%s"), *Key, *Value);

    // We just moved — opponent is now expected to respond. Switch to fast polling,
    // but delay the first follow-up poll so it lines up with the opponent's response
    // window (they need ~1 poll cycle to see our move, then their reply lands).
    bAwaitingRemoteUpdate = true;
    ScheduleLobbyPoll(LobbyPollAfterSendSeconds);

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FUpdateLobbyDelegate::CreateLambda(
        [Key, Value](const PlayFab::MultiplayerModels::FLobbyEmptyResult&)
        {
            UE_LOG(LogConnectFourPlayFab, Verbose, TEXT("UpdateLobby(%s=%s) OK."), *Key, *Value);
        });
    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [Key, Value](const PlayFab::FPlayFabCppError& Error)
        {
            UE_LOG(LogConnectFourPlayFab, Error,
                TEXT("UpdateLobby(%s=%s) FAILED: HttpCode=%d ErrorName=%s ErrorMessage=%s"),
                *Key, *Value, Error.HttpCode, *Error.ErrorName, *Error.ErrorMessage);
        });

    MultiplayerAPI->UpdateLobby(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::LeaveMatch()
{
    if (MatchPhase == EPlayFabMatchPhase::None)
    {
        return;
    }
    UE_LOG(LogConnectFourPlayFab, Log, TEXT("LeaveMatch."));
    LeaveLobbyIfAny();
    ClearTicketPollTicker();
    ClearLobbyPollTicker();
    ClearStubTickers();
    ResetMatchState();
}

void UPlayFabSubsystem::ClearStubTickers()
{
    if (StubMatchFoundTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(StubMatchFoundTicker);
        StubMatchFoundTicker.Reset();
    }
    if (StubPartyReadyTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(StubPartyReadyTicker);
        StubPartyReadyTicker.Reset();
    }
}

void UPlayFabSubsystem::ClearTicketPollTicker()
{
    if (TicketPollTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(TicketPollTicker);
        TicketPollTicker.Reset();
    }
}

void UPlayFabSubsystem::ClearLobbyPollTicker()
{
    if (LobbyPollTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(LobbyPollTicker);
        LobbyPollTicker.Reset();
    }
}

void UPlayFabSubsystem::ResetMatchState()
{
    MatchPhase = EPlayFabMatchPhase::None;
    bIsOwner = false;
    OpponentDisplayName.Reset();
    OpponentEntityId.Reset();
    OpponentEntityType.Reset();
    ActiveTicketId.Reset();
    MatchId.Reset();
    PendingArrangementString.Reset();
    LobbyId.Reset();
    bJoinLobbyInFlight = false;
    bGetLobbyInFlight = false;
    bPartyReadyBroadcast = false;
    bGameStartBroadcast = false;
    bAwaitingRemoteUpdate = false;
    LocalMoveCounter = 0;
    LastSeenOpponentMoveIndex = -1;
    LastLobbyChangeNumber = 0;
    LobbyPollBackoffSeconds = 0.0f;
}

// ============================================================================
// Milestone 4 — arranged-lobby join + property polling
// ============================================================================

void UPlayFabSubsystem::JoinArrangedLobbyForMatch()
{
    if (PendingArrangementString.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        UE_LOG(LogConnectFourPlayFab, Error, TEXT("JoinArrangedLobby skipped: no arrangement string or API gone."));
        return;
    }
    if (bJoinLobbyInFlight || !LobbyId.IsEmpty())
    {
        return;
    }
    bJoinLobbyInFlight = true;
    // We are about to wait for the other client to also join the lobby — fast poll.
    bAwaitingRemoteUpdate = true;

    PlayFab::MultiplayerModels::FJoinArrangedLobbyRequest Request;
    Request.ArrangementString = PendingArrangementString;
    Request.MaxPlayers        = LobbyMaxPlayers;
    Request.MemberEntity.Id   = EntityId;
    Request.MemberEntity.Type = EntityType;
    Request.UseConnections    = true;
    Request.pfAccessPolicy    = PlayFab::MultiplayerModels::AccessPolicyPrivate;
    Request.pfOwnerMigrationPolicy = PlayFab::MultiplayerModels::OwnerMigrationPolicyManual;

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("JoinArrangedLobby: Entity=%s/%s MaxPlayers=%d ArrangementLen=%d"),
        *EntityType, *EntityId, LobbyMaxPlayers, PendingArrangementString.Len());

    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FJoinArrangedLobbyDelegate::CreateLambda(
        [WeakThis](const PlayFab::MultiplayerModels::FJoinLobbyResult& Result)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }
            Self->bJoinLobbyInFlight = false;
            Self->LobbyId = Result.LobbyId;
            Self->PendingArrangementString.Reset();
            UE_LOG(LogConnectFourPlayFab, Log, TEXT("JoinArrangedLobby OK: LobbyId=%s"), *Self->LobbyId);
            // Immediate first poll so the UI gets PartyReady as soon as the
            // second client also joins — the tick after that re-arms a normal
            // periodic poll.
            Self->ScheduleLobbyPoll(0.5f);
        });

    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [WeakThis](const PlayFab::FPlayFabCppError& Error)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }
            Self->bJoinLobbyInFlight = false;
            UE_LOG(LogConnectFourPlayFab, Error,
                TEXT("JoinArrangedLobby FAILED: HttpCode=%d ErrorCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, Error.ErrorCode, *Error.ErrorName, *Error.ErrorMessage);
            Self->ResetMatchState();
            Self->OnMatchFailed.Broadcast(Error.ErrorMessage.IsEmpty() ? TEXT("Lobby join error") : Error.ErrorMessage);
        });

    MultiplayerAPI->JoinArrangedLobby(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::ScheduleLobbyPoll(float DelaySeconds)
{
    ClearLobbyPollTicker();
    if (LobbyId.IsEmpty())
    {
        return;
    }
    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);
    LobbyPollTicker = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateLambda([WeakThis](float) -> bool
        {
            if (UPlayFabSubsystem* S = WeakThis.Get())
            {
                S->LobbyPollTicker.Reset();
                S->PollLobby();
            }
            return false; // one-shot; PollLobby re-arms via ScheduleLobbyPoll
        }),
        DelaySeconds);
}

void UPlayFabSubsystem::PollLobby()
{
    if (LobbyId.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        return;
    }
    if (bGetLobbyInFlight)
    {
        // Don't stack requests; re-poll soon (use awaiting cadence — caller wanted progress).
        ScheduleLobbyPoll(LobbyPollAwaitingSeconds);
        return;
    }
    bGetLobbyInFlight = true;

    PlayFab::MultiplayerModels::FGetLobbyRequest Request;
    Request.LobbyId = LobbyId;

    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);
    const FString ExpectedLobby = LobbyId;

    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FGetLobbyDelegate::CreateLambda(
        [WeakThis, ExpectedLobby](const PlayFab::MultiplayerModels::FGetLobbyResult& Result)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self || Self->LobbyId != ExpectedLobby)
            {
                return; // moved on (left lobby, etc.)
            }
            Self->bGetLobbyInFlight = false;
            Self->LobbyPollBackoffSeconds = 0.0f; // success — clear backoff

            const PlayFab::MultiplayerModels::FLobby& Lobby = Result.pfLobby;
            const int32 NumMembers = Lobby.Members.Num();

            // Only act on lobby data when the change number actually advanced —
            // saves redundant scanning of MemberData that hasn't changed.
            const bool bChanged = (Lobby.ChangeNumber != Self->LastLobbyChangeNumber);
            if (bChanged)
            {
                Self->LastLobbyChangeNumber = Lobby.ChangeNumber;
                UE_LOG(LogConnectFourPlayFab, Verbose,
                    TEXT("GetLobby: Lobby=%s Members=%d Change=%u"),
                    *Lobby.LobbyId, NumMembers, Lobby.ChangeNumber);
            }

            // PartyReady — fire once when the second member arrives.
            if (!Self->bPartyReadyBroadcast && NumMembers >= 2)
            {
                Self->bPartyReadyBroadcast = true;
                Self->MatchPhase = EPlayFabMatchPhase::PartyReady;
                UE_LOG(LogConnectFourPlayFab, Log, TEXT("Lobby has both members — broadcasting OnPartyReady."));
                Self->OnPartyReady.Broadcast();
                // Host: stop fast-polling — we're now waiting on a *local* button press, not a remote update.
                // Guest: keep fast-polling — we're waiting for the host to press Start.
                Self->bAwaitingRemoteUpdate = !Self->bIsOwner;
            }

            // Scan opponent's MemberData for "Started" + "M<N>" entries.
            for (const PlayFab::MultiplayerModels::FMember& M : Lobby.Members)
            {
                if (!M.MemberEntity.IsValid())
                {
                    continue;
                }
                if (M.MemberEntity->Id.Equals(Self->EntityId, ESearchCase::IgnoreCase))
                {
                    continue; // skip ourselves
                }

                // Game start signal — host wrote "Started=1".
                if (!Self->bGameStartBroadcast)
                {
                    if (const FString* Started = M.MemberData.Find(TEXT("Started")))
                    {
                        if (*Started == TEXT("1"))
                        {
                            Self->bGameStartBroadcast = true;
                            Self->MatchPhase = EPlayFabMatchPhase::Playing;
                            UE_LOG(LogConnectFourPlayFab, Log, TEXT("Opponent (host) signalled Started — broadcasting OnGameStart."));
                            Self->OnGameStart.Broadcast();
                            // Guest received the start — host moves first, so we're now
                            // waiting on the host's first move. Stay in fast-poll mode.
                            Self->bAwaitingRemoteUpdate = true;
                        }
                    }
                }

                // Move replay — find any "M<N>" key with N > LastSeenOpponentMoveIndex
                // and broadcast in increasing-N order.
                int32 HighestSeen = Self->LastSeenOpponentMoveIndex;
                TArray<TPair<int32, int32>> NewMoves; // (MoveIndex, Column)
                for (const TPair<FString, FString>& KV : M.MemberData)
                {
                    if (KV.Key.Len() < 2 || KV.Key[0] != TCHAR('M'))
                    {
                        continue;
                    }
                    int32 N = -1;
                    if (!LexTryParseString(N, *KV.Key.Mid(1)))
                    {
                        continue;
                    }
                    if (N <= Self->LastSeenOpponentMoveIndex)
                    {
                        continue;
                    }
                    int32 Col = -1;
                    if (!LexTryParseString(Col, *KV.Value))
                    {
                        UE_LOG(LogConnectFourPlayFab, Warning, TEXT("Skipping malformed move %s=%s"), *KV.Key, *KV.Value);
                        continue;
                    }
                    NewMoves.Emplace(N, Col);
                }
                NewMoves.Sort([](const TPair<int32,int32>& A, const TPair<int32,int32>& B) { return A.Key < B.Key; });
                for (const TPair<int32,int32>& Move : NewMoves)
                {
                    UE_LOG(LogConnectFourPlayFab, Log, TEXT("Opponent move M%d -> column %d"), Move.Key, Move.Value);
                    Self->OnOpponentMove.Broadcast(Move.Value);
                    HighestSeen = FMath::Max(HighestSeen, Move.Key);
                    // Opponent just played — it's now our turn. Drop to slow polling
                    // until we send our move (which flips bAwaitingRemoteUpdate back on).
                    Self->bAwaitingRemoteUpdate = false;
                }
                Self->LastSeenOpponentMoveIndex = HighestSeen;
            }

            // Disconnect detection — the other member dropped out after we'd seen them.
            if (Self->bPartyReadyBroadcast && NumMembers < 2)
            {
                UE_LOG(LogConnectFourPlayFab, Log, TEXT("Opponent left the lobby (Members=%d). Broadcasting OnOpponentDisconnected."), NumMembers);
                Self->OnOpponentDisconnected.Broadcast();
                Self->LeaveLobbyIfAny();
                Self->ClearLobbyPollTicker();
                Self->ResetMatchState();
                return;
            }

            // Re-arm the next poll using turn-aware cadence.
            Self->ScheduleLobbyPoll(Self->bAwaitingRemoteUpdate
                ? LobbyPollAwaitingSeconds
                : LobbyPollIdleSeconds);
        });

    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [WeakThis, ExpectedLobby](const PlayFab::FPlayFabCppError& Error)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self || Self->LobbyId != ExpectedLobby)
            {
                return;
            }
            Self->bGetLobbyInFlight = false;
            UE_LOG(LogConnectFourPlayFab, Warning,
                TEXT("GetLobby FAILED (will retry): HttpCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, *Error.ErrorName, *Error.ErrorMessage);
            // Treat HTTP 404 as "lobby is gone" → opponent disconnected.
            if (Error.HttpCode == 404 && Self->bPartyReadyBroadcast)
            {
                Self->OnOpponentDisconnected.Broadcast();
                Self->ClearLobbyPollTicker();
                Self->ResetMatchState();
                return;
            }
            // Exponential backoff for transient errors (429 throttle, 5xx server).
            const bool bTransient = (Error.HttpCode == 408 || Error.HttpCode == 429 || Error.HttpCode >= 500);
            const float NormalDelay = Self->bAwaitingRemoteUpdate
                ? LobbyPollAwaitingSeconds
                : LobbyPollIdleSeconds;
            float NextDelay = NormalDelay;
            if (bTransient)
            {
                Self->LobbyPollBackoffSeconds = (Self->LobbyPollBackoffSeconds <= 0.0f)
                    ? NormalDelay * 2.0f
                    : FMath::Min(Self->LobbyPollBackoffSeconds * 2.0f, LobbyPollMaxBackoffSeconds);
                NextDelay = Self->LobbyPollBackoffSeconds;
                UE_LOG(LogConnectFourPlayFab, Warning,
                    TEXT("GetLobby backoff: next poll in %.1fs"), NextDelay);
            }
            Self->ScheduleLobbyPoll(NextDelay);
        });

    MultiplayerAPI->GetLobby(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::LeaveLobbyIfAny()
{
    if (LobbyId.IsEmpty() || !MultiplayerAPI.IsValid())
    {
        return;
    }
    PlayFab::MultiplayerModels::FLeaveLobbyRequest Request;
    Request.LobbyId = LobbyId;
    TSharedRef<PlayFab::MultiplayerModels::FEntityKey> SelfKey = MakeShared<PlayFab::MultiplayerModels::FEntityKey>();
    SelfKey->Id   = EntityId;
    SelfKey->Type = EntityType;
    Request.MemberEntity = SelfKey;

    const FString LobbyCopy = LobbyId;
    auto SuccessDelegate = PlayFab::UPlayFabMultiplayerAPI::FLeaveLobbyDelegate::CreateLambda(
        [LobbyCopy](const PlayFab::MultiplayerModels::FLobbyEmptyResult&)
        {
            UE_LOG(LogConnectFourPlayFab, Log, TEXT("LeaveLobby OK: %s"), *LobbyCopy);
        });
    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [LobbyCopy](const PlayFab::FPlayFabCppError& Error)
        {
            UE_LOG(LogConnectFourPlayFab, Warning,
                TEXT("LeaveLobby %s FAILED (ignored): HttpCode=%d ErrorName=%s"),
                *LobbyCopy, Error.HttpCode, *Error.ErrorName);
        });

    MultiplayerAPI->LeaveLobby(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::Login()
{
    if (bLoggedIn || bLoginInFlight || !ClientAPI.IsValid())
    {
        return;
    }
    bLoginInFlight = true;

    CustomId = ConnectFourPlayFab::GetOrCreateCustomId();

    PlayFab::ClientModels::FLoginWithCustomIDRequest Request;
    Request.CustomId = CustomId;
    Request.CreateAccount = true;

    UE_LOG(LogConnectFourPlayFab, Log, TEXT("LoginWithCustomID: CustomId=%s"), *CustomId);

    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);

    auto SuccessDelegate = PlayFab::UPlayFabClientAPI::FLoginWithCustomIDDelegate::CreateLambda(
        [WeakThis](const PlayFab::ClientModels::FLoginResult& Result)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }

            Self->bLoginInFlight = false;
            Self->bLoggedIn = true;
            Self->PlayFabId = Result.PlayFabId;
            Self->SessionTicket = Result.SessionTicket;

            if (Result.EntityToken.IsValid())
            {
                Self->EntityToken = Result.EntityToken->EntityToken;
                if (Result.EntityToken->Entity.IsValid())
                {
                    Self->EntityId = Result.EntityToken->Entity->Id;
                    Self->EntityType = Result.EntityToken->Entity->Type;
                }
            }

            UE_LOG(LogConnectFourPlayFab, Log,
                TEXT("Login OK: PlayFabId=%s Entity=%s/%s NewlyCreated=%s"),
                *Self->PlayFabId,
                *Self->EntityType, *Self->EntityId,
                Result.NewlyCreated ? TEXT("true") : TEXT("false"));

            Self->OnLoginComplete.Broadcast(true);
        });

    auto ErrorDelegate = PlayFab::FPlayFabErrorDelegate::CreateLambda(
        [WeakThis](const PlayFab::FPlayFabCppError& Error)
        {
            UPlayFabSubsystem* Self = WeakThis.Get();
            if (!Self)
            {
                return;
            }

            Self->bLoginInFlight = false;
            Self->bLoggedIn = false;

            const bool bTransient =
                Error.HttpCode == 408 || // Request Timeout
                Error.HttpCode == 409 || // Conflict — concurrent edit collision (common when 2 clients create accounts at once)
                Error.HttpCode == 429 || // Too Many Requests
                Error.HttpCode == 500 || // Internal Server Error
                Error.HttpCode == 502 || // Bad Gateway
                Error.HttpCode == 503 || // Service Unavailable
                Error.HttpCode == 504;   // Gateway Timeout

            if (bTransient && Self->LoginAttempts < MaxLoginAttempts)
            {
                // Exponential backoff: 0.5 s, 1.0 s, 2.0 s, 4.0 s, then give up.
                const float Delay = 0.5f * FMath::Pow(2.f, (float)(Self->LoginAttempts - 1));
                UE_LOG(LogConnectFourPlayFab, Warning,
                    TEXT("Login transient failure (HttpCode=%d ErrorName=%s) — retrying in %.1fs (attempt %d/%d)."),
                    Error.HttpCode, *Error.ErrorName, Delay, Self->LoginAttempts, MaxLoginAttempts);
                Self->ScheduleLoginRetry(Delay);
                return;
            }

            UE_LOG(LogConnectFourPlayFab, Error,
                TEXT("Login FAILED: HttpCode=%d ErrorCode=%d ErrorName=%s ErrorMessage=%s"),
                Error.HttpCode, Error.ErrorCode, *Error.ErrorName, *Error.ErrorMessage);

            Self->OnLoginComplete.Broadcast(false);
        });

    ++LoginAttempts;
    ClientAPI->LoginWithCustomID(Request, SuccessDelegate, ErrorDelegate);
}

void UPlayFabSubsystem::ScheduleLoginRetry(float DelaySeconds)
{
    if (LoginRetryTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(LoginRetryTicker);
        LoginRetryTicker.Reset();
    }
    TWeakObjectPtr<UPlayFabSubsystem> WeakThis(this);
    LoginRetryTicker = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateLambda([WeakThis](float) -> bool
        {
            if (UPlayFabSubsystem* S = WeakThis.Get())
            {
                S->LoginRetryTicker.Reset();
                S->Login();
            }
            return false;
        }),
        DelaySeconds);
}
