# PlayFab Copilot Plugin — Proof of Concept #2

An Unreal Engine 5.7 C++ proof of concept for the GitHub Copilot CLI's PlayFab tutoring/integration plugin. Started from a **standalone hot-seat ConnectFour** game (no networking, no accounts, no backend) and ended with a **silent online multiplayer** experience — two players, two PCs, anywhere on the internet — produced as a single redistributable `.exe` bundle.

Scope locked at kickoff: **silent auth + ticket-based matchmaking + lobby-based state sync**. No voice chat, no text chat, no dedicated servers, no Party real-time SDK.

---

## Feature Summary

### 🟦 PlayFab / Backend Features

| Feature | Implementation | File(s) |
|---|---|---|
| **Anonymous login** | `LoginWithCustomID` with auto-generated/persisted device GUID stored in a local SaveGame | `PlayFabConfig.cpp`, `PlayFabSubsystem.cpp` |
| **Entity token** | Captured from login result, used for Matchmaking/Lobby auth | `PlayFabSubsystem.cpp` |
| **Duplicate-instance identity** | Windows named-mutex check; second instance on the same PC falls back to a transient `connectfour-tmp-<guid>` identity instead of the persisted one | `PlayFabConfig.cpp` |
| **Ticket-based matchmaking** | `CreateMatchmakingTicket` on the `connectfour_2p` queue → ticket polling via `GetMatchmakingTicket` → `GetMatch` to fetch arranged-lobby info | `PlayFabSubsystem.cpp` |
| **Deterministic per-match host election** | Both clients sort the match member entity IDs; lowest wins. No coordination required. | `PlayFabSubsystem.cpp` |
| **Arranged-lobby auto-join** | `JoinArrangedLobby` against the lobby reference returned by `GetMatch` | `PlayFabSubsystem.cpp` |
| **Property-based state sync** | Each player writes their own moves to `MemberData["M<n>"]=<column>`; the Start signal lives in `MemberData["S"]`; peers poll `GetLobby` and replay new entries in order | `PlayFabSubsystem.cpp`, `ConnectFourGameModeBase.cpp` |
| **Turn-aware polling cadence** | `bAwaitingRemoteUpdate` flag selects between fast (2 s) and idle (10 s) polling. After sending a move: 3 s. Exponential backoff capped at 15 s on errors. | `PlayFabSubsystem.h/.cpp` |
| **Disconnect detection** | Missing member or lobby read failure triggers a state reset back to menu | `PlayFabSubsystem.cpp` |

### 🟩 Game Integration Features

| Feature | Implementation | File(s) |
|---|---|---|
| **Find Match menu + Searching state** | "Find Match" button kicks off ticketing; HUD reflects `EMatchPhase::Searching` | `ConnectFourHUD.cpp` |
| **Host-only Start Game button** | Only enabled on the elected host when both members are connected | `ConnectFourHUD.cpp`, `ConnectFourPlayerController.cpp` |
| **Status panel** | Live display of local player name · party owner · connection state | `ConnectFourHUD.cpp` |
| **Board lock outside Playing phase** | `IsBoardInteractive()` gates click handling on game phase | `ConnectFourGameModeBase.h`, `ConnectFourPlayerController.cpp` |
| **Turn-by-name indicator** | HUD prints the *player name* whose turn it is — not the piece color | `ConnectFourHUD.cpp` |
| **Hover preview gated to local turn** | `IsLocalTurn()` helper controls the column highlight + ghost piece; preview color comes from `GetLocalSide()` | `ConnectFourGameModeBase.h`, `ConnectFourHUD.cpp` |
| **Apply remote move** | `ApplyMoveLocally(int32 Col)` replays opponent moves on the local board | `ConnectFourGameModeBase.h/.cpp` |
| **Fixed 800×600 window** | `SetScreenResolution(800,600)` on every launch + INI defaults | `ConnectFourPlayerController.cpp`, `Config/DefaultGameUserSettings.ini` |

### 🟨 Cross-cutting / Quality-of-Life

| Feature | File(s) |
|---|---|
| **Single-owner subsystem** — `UPlayFabSubsystem` (a `UGameInstanceSubsystem`) owns login state, the matchmaking ticket, and the active lobby | `PlayFabSubsystem.h/.cpp` |
| **Tiny game-facing API** — `FindMatch / StartGame / SendMove / LeaveMatch` | `PlayFabSubsystem.h` |
| **Delegate-based event hub** — game layer subscribes to login/match/lobby/move delegates instead of polling | `PlayFabSubsystem.h` |
| **Existing game code preserved** — GameMode/HUD/PlayerController kept intact; PlayFab landed as a single new subsystem class | `Source/ConnectFour/` |
| **Title ID + queue name in `DefaultGame.ini`** — no secrets in source code; redistributable build inherits both automatically | `Config/DefaultGame.ini` |
| **Redistributable build** — `RunUAT.bat BuildCookRun -build -cook -stage -pak -archive` produces a 543 MB self-contained `Windows/` folder; runs on any Win64 PC with VC++ Redistributable | UE packaging pipeline |

---

## Architecture

### High-Level Component Diagram

```mermaid
graph TB
    subgraph Client["Unreal Client (ConnectFour.exe)"]
        HUD[ConnectFourHUD<br/>menu · status panel · board · hover preview]
        PC[ConnectFourPlayerController<br/>input · click → SendMove]

        subgraph GameLayer["Game Layer"]
            GM[ConnectFourGameModeBase<br/>phase · board · ApplyMoveLocally · IsLocalTurn]
        end

        subgraph PFLayer["PlayFab Layer"]
            Sub[UPlayFabSubsystem<br/>FindMatch · StartGame · SendMove · LeaveMatch]
            Cfg[PlayFabConfig<br/>persisted device GUID + dup-instance mutex]
        end

        Delegates[(Delegates<br/>OnLogin · OnMatchFound · OnPartyReady<br/>OnGameStart · OnOpponentMove)]
    end

    subgraph PlayFab["PlayFab Cloud"]
        PFAuth[Auth API<br/>LoginWithCustomID]
        PFMM[Matchmaking<br/>connectfour_2p queue]
        PFLobby[Lobby Service<br/>arranged lobby · MemberData]
    end

    HUD --> Sub
    PC --> Sub & GM
    GM <--> Sub
    Sub --> Cfg
    Sub -.fires.-> Delegates
    Delegates -.OnLogin.-> HUD
    Delegates -.OnPartyReady.-> HUD
    Delegates -.OnOpponentMove.-> GM
    Sub --> PFAuth & PFMM & PFLobby
```

### Login → Matchmaking → Lobby Sequence

```mermaid
sequenceDiagram
    participant P1 as Player 1
    participant P2 as Player 2
    participant Auth as PlayFab Auth
    participant MM as PlayFab Matchmaking
    participant L as PlayFab Lobby

    P1->>Auth: LoginWithCustomID(deviceGuid1)
    P2->>Auth: LoginWithCustomID(deviceGuid2)
    Auth-->>P1: EntityId E1
    Auth-->>P2: EntityId E2

    P1->>MM: CreateMatchmakingTicket(connectfour_2p)
    P2->>MM: CreateMatchmakingTicket(connectfour_2p)

    loop ticket polling
        P1->>MM: GetMatchmakingTicket
        P2->>MM: GetMatchmakingTicket
    end

    MM-->>P1: Matched (MatchId)
    MM-->>P2: Matched (MatchId)
    P1->>MM: GetMatch
    P2->>MM: GetMatch
    MM-->>P1: Members + ArrangedLobbyRef
    MM-->>P2: Members + ArrangedLobbyRef

    Note over P1,P2: Both sort {E1,E2} → lowest = host<br/>(deterministic, no coordination)

    P1->>L: JoinArrangedLobby
    P2->>L: JoinArrangedLobby
    Note over P1,P2: OnPartyReady fires on both sides
```

### In-Game Move Flow (Lobby MemberData Sync)

```mermaid
sequenceDiagram
    participant Host as Host (Player 1)
    participant L as PlayFab Lobby
    participant Peer as Peer (Player 2)

    Host->>L: UpdateLobby MemberData["S"]="1"  (Start signal)
    loop poll cadence (turn-aware)
        Peer->>L: GetLobby
    end
    L-->>Peer: MemberData["S"]="1"
    Note over Host,Peer: Phase → Playing on both

    Host->>L: UpdateLobby MemberData["M0"]="3"
    loop poll
        Peer->>L: GetLobby
    end
    L-->>Peer: MemberData["M0"]="3"
    Peer->>Peer: ApplyMoveLocally(col=3)

    Peer->>L: UpdateLobby MemberData["M1"]="2"
    loop poll
        Host->>L: GetLobby
    end
    L-->>Host: MemberData["M1"]="2"
    Host->>Host: ApplyMoveLocally(col=2)

    Note over Host,Peer: Repeat until win / draw / disconnect
```

### Polling Cadence (Turn-Aware)

| State | Interval | Why |
|---|---|---|
| `bAwaitingRemoteUpdate = true` (waiting for 2nd member · host's Start · opponent's move) | **2 s** | Need fast pickup of remote state changes |
| `bAwaitingRemoteUpdate = false` (it's our turn — we're the one taking the action) | **10 s** | Nothing remote is going to change until we act; keep the IP budget free |
| Just after `SendMove` | **3 s** | Brief fast window in case the opponent reacts quickly |
| Error / backoff | up to **15 s** | Exponential backoff on `APIClientRequestRateLimitExceeded` |

---

## Iteration Log

### Milestone 1 — Silent Login
- Installed the PlayFab Marketplace plugin into `Plugins/PlayFab`.
- Added `PlayFabConfig.h/.cpp` to own the title ID and the persisted device GUID (saved via UE `USaveGame`).
- Added `UPlayFabSubsystem` (a `UGameInstanceSubsystem`) and wired `LoginWithCustomID` on init.
- **Verified:** same `PlayFabId` across restarts; two PCs receive distinct IDs.

### Milestone 1+ — Duplicate-Instance Identity Fix
- Manually launching two `ConnectFour.exe` instances on the same PC produced the same `Player-2E60` identity (both read the same SaveGame).
- Added a **Windows named-mutex check** in `PlayFabConfig::EnsureLocalIdentity`: if the mutex is already held, fall back to a transient `connectfour-tmp-<guid>` identity for this process only.
- Used a `1` literal instead of the `TRUE` macro (UE's Windows header wrapper hides Win32 BOOLs).
- **Verified:** two side-by-side clients on the same PC now show distinct names.

### Milestone 2 — Matchmaking Queue Setup
- Walked through PlayFab Game Manager → Multiplayer → Matchmaking and created the **`connectfour_2p`** queue (min=2 / max=2, 60 s timeout, no rules).
- **Verified:** queue visible in dashboard and reachable from the SDK.

### Milestone 3 — Matchmaking Ticket
- `UPlayFabSubsystem::FindMatch` → `CreateMatchmakingTicket` on `connectfour_2p`.
- Periodic `GetMatchmakingTicket` polling; on `Matched` status, follow up with `GetMatch` to retrieve member entity IDs and the arranged-lobby reference.
- **Host election:** sort member entity IDs lexicographically; lowest is the elected host. Both clients reach the same conclusion without coordinating.
- **Verified:** two clients reached the same `MatchId` (`6b68b291…`) and agreed on the host.

### Milestone 4 — Lobby State Sync
- On `OnMatchFound`, both clients call `JoinArrangedLobby` against the lobby ref from `GetMatch`.
- Lobby is the carrier for *all* in-game state:
  - **Start signal:** host sets `MemberData["S"]="1"` when both peers are present.
  - **Per-move sync:** each player writes their own moves as `MemberData["M<n>"]=<column>`, with `n` monotonically increasing per side.
- Peers `GetLobby` on a turn-aware cadence; when new `M<n>` entries appear, replay them via `ApplyMoveLocally(col)`.
- **Verified:** full game playable on the same PC, then across two PCs over the internet.

### Milestone 4+ — UI Layer (5-Point Spec)
- Implemented a complete UI/state-machine layer in one pass against this prompt:

  ```
  Implement:
  1. Simple menu with a Find Match option
  2. The match owner gets a Start Game option, disabled until both connected
  3. A status panel: player name, party owner, connection state
  4. The board itself must be disabled until the game is started
  5. Whose turn it is must be indicated by player name, not piece color
  ```
- Added `EMatchPhase` (Menu / Searching / WaitingForPeer / Ready / Playing / Ended).
- HUD draws menu vs status panel vs board based on phase; PlayerController gates click handling on `IsBoardInteractive()`.

### Milestone 4+ — Hover-Preview Turn Gating
- Hover ghost piece was appearing on *both* clients regardless of whose turn it was.
- Added `bool IsLocalTurn()` inline helper to `ConnectFourGameModeBase.h`.
- Gated hover-column tint, ghost piece, and `LastHoveredColumn` calculation on `IsLocalTurn()` (not just `IsBoardInteractive()`).
- Preview color now uses `GetLocalSide()` explicitly (not `Board.CurrentPlayer`).

### Milestone 4+ — Turn-Aware Polling (Rate-Limit Fix)
- Once both clients were active, `APIClientRequestRateLimitExceeded` (429) was stalling polling for 80+ seconds.
- Replaced the single `LobbyPollIntervalSeconds` with split constants: `LobbyPollAwaitingSeconds`, `LobbyPollIdleSeconds`, `LobbyPollAfterSendSeconds`, `LobbyPollMaxBackoffSeconds`.
- `bAwaitingRemoteUpdate` flag drives cadence: fast while waiting for the peer, slow while it's our turn.
- After cross-network testing, tuned to **2 s / 10 s / 3 s / 15 s** (each PC has its own per-IP budget).

### Milestone 4+ — Fixed Window Size
- Changed `Config/DefaultGameUserSettings.ini` resolution defaults to 800×600 windowed.
- Added `SetScreenResolution(800,600)` on `BeginPlay` in `ConnectFourPlayerController` so the size is enforced on every launch.
- Cleaned stale `Saved/Config/.../GameUserSettings.ini` files so the new defaults take effect.

### Milestone 4+ — Redistributable Build
- Used `RunUAT.bat BuildCookRun -build -cook -stage -pak -archive` (Development config, Win64) to produce a 543 MB self-contained bundle at `Packaged/Windows/`.
- Target PC requires only Microsoft VC++ Redistributable (x64) + internet access to `*.playfab.com`.
- Title ID + queue name are compiled into the cooked content, so both PCs hit the same PlayFab title automatically.
- No LAN, no port forwarding — all matchmaking is cloud-routed.

---

## What's *Not* in this PoC (deliberately)

- **No PlayFab Party SDK** — real-time data messages would give sub-second latency, but require pulling the separate Party C++ libs (PFMultiplayer + Party). Out of scope for "silent online multiplayer over an existing standalone game" in one conversation.
- **No voice or text chat** — would require Party + chat-control permissions.
- **No dedicated servers (MPS)** — not needed; the game is P2P-symmetric via lobby properties + deterministic host election.
- **No leaderboards or stats** — single-match focus; no persistence beyond per-player device identity.
- **No platform-specific auth** (Steam, Xbox, etc.) — `LoginWithCustomID` is intentionally engine/platform-agnostic.

## Real-Time Upgrade Path (if needed later)

- Add `PFMultiplayer` + `Party` C++ SDK libs alongside the existing PlayFab plugin.
- Add a Party state-change pump on Tick (same pattern as PoC #1).
- Host creates a Party network after `OnPartyReady`, writes the descriptor to `LobbyData["PartyDescriptor"]`.
- Guest reads it from the lobby and calls `PartyManager::ConnectToNetwork`.
- Replace `SendMove` lobby write with `PartyLocalEndpoint::SendMessage` (single byte: column).
- Replace the lobby-property poll with a `PartyEndpointMessageReceivedStateChange` handler.
- Estimated effort: ~5–10 hours; biggest unknown is packaging the Party SDK binaries into a UE plugin.
