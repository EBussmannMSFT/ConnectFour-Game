# ConnectFour-Standalone-Game

A simple 2D **Connect Four** game built in **Unreal Engine 5.7** as a
standalone Windows executable. Written entirely in C++ — no Blueprints,
no UMG, no Paper2D, no 3D meshes. The board is rendered with raw HUD
canvas drawing.

## Features

- Classic 7×6 Connect Four (two-player, hot-seat)
- Full win detection in all 4 directions, draw detection
- Falling-piece gravity animation (quadratic ease)
- Hover preview showing where your piece will drop
- Mouse + keyboard input
- Forced windowed 1280×720 (RDP-friendly)
- **Ctrl+E** to exit cleanly at any time

## Controls

| Input        | Action                       |
|--------------|------------------------------|
| Left click   | Drop piece in hovered column |
| `R`          | Restart match                |
| `Ctrl+E`     | Quit                         |

## Project layout

```
ConnectFour.uproject              # UE project descriptor (EngineAssociation 5.7)
Source/
  ConnectFour.Target.cs           # Game target
  ConnectFourEditor.Target.cs     # Editor target
  ConnectFour/
    ConnectFour.Build.cs          # Module deps
    ConnectFour.h / .cpp          # Module bootstrap
    ConnectFourBoard.h / .cpp     # Pure C++ 7×6 grid + win detection
    ConnectFourGameModeBase.*     # Owns board + animation state
    ConnectFourPlayerController.* # Input, windowed mode, Ctrl+E exit
    ConnectFourHUD.*              # Canvas-based 2D rendering
Config/
  DefaultEngine.ini               # Game mode + World Partition off
  DefaultGame.ini
  DefaultGameUserSettings.ini     # Windowed 1280x720 defaults
  DefaultInput.ini
Content/
  ConnectFourMap.umap             # Empty default level (game runs in HUD)
```

## Build prerequisites

- Windows 10/11 x64
- **Unreal Engine 5.7** installed and registered (e.g. registry key
  `HKLM\SOFTWARE\EpicGames\Unreal Engine\5.7\InstalledDirectory`)
- Visual Studio 2022 with **Game Development with C++** workload
- Git

## Building

### 1. Clone

```powershell
git clone https://github.com/EBussmannMSFT/ConnectFour-Standalone-Game.git
cd ConnectFour-Standalone-Game
```

### 2. Build the editor target

```powershell
& "<UE_ROOT>\Engine\Build\BatchFiles\Build.bat" `
  ConnectFourEditor Win64 Development `
  -Project="$PWD\ConnectFour.uproject" -WaitMutex
```

(or right-click `ConnectFour.uproject` → **Generate Visual Studio project
files**, then build the **Development Editor | Win64** configuration in
Visual Studio.)

### 3. Run in editor

Double-click `ConnectFour.uproject`, then press **Play**.

### 4. Package a standalone Windows build

```powershell
& "<UE_ROOT>\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
  -project="$PWD\ConnectFour.uproject" `
  -noP4 -platform=Win64 -clientconfig=Development `
  -build -cook -stage -package -archive `
  -archivedirectory="$PWD\Packaged" -unattended -utf8output
```

The runnable game ends up at:

```
Packaged\Windows\ConnectFour.exe
```

## Notes

- The bundled `ConnectFourMap` was created with World Partition enabled
  before it was disabled project-wide; it produces a number of
  `__ExternalActors__` shards. The map is empty (the entire game is
  rendered in `AHUD::DrawHUD`), so this is purely cosmetic and harmless.
- `bEnableWorldPartition=False` is set in `Config/DefaultEngine.ini` so
  any new map you create will be a plain (non-partitioned) level.
