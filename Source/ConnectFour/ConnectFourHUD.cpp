#include "ConnectFourHUD.h"
#include "ConnectFourGameModeBase.h"
#include "ConnectFourPlayerController.h"
#include "ConnectFourBoard.h"
#include "PlayFabSubsystem.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "RenderUtils.h"

namespace
{
	const FLinearColor BoardBlue(0.10f, 0.30f, 0.65f, 1.0f);
	const FLinearColor BoardBlueDim(0.10f, 0.30f, 0.65f, 0.35f);
	const FLinearColor SlotEmpty(0.92f, 0.92f, 0.92f, 1.0f);
	const FLinearColor SlotEmptyDim(0.92f, 0.92f, 0.92f, 0.35f);
	const FLinearColor PieceRed(0.85f, 0.20f, 0.20f, 1.0f);
	const FLinearColor PieceYellow(0.95f, 0.85f, 0.20f, 1.0f);
	const FLinearColor YellowText(0.95f, 0.75f, 0.00f, 1.0f);
	const FLinearColor HoverColumnTint(1.0f, 1.0f, 1.0f, 0.18f);
	const FLinearColor WinHighlight(0.10f, 0.95f, 0.20f, 0.55f);
	const FLinearColor HintColor(0.85f, 0.85f, 0.85f, 1.0f);
	const FLinearColor TitleColor(1.00f, 1.00f, 1.00f, 1.0f);
	const FLinearColor StatusLabel(0.75f, 0.78f, 0.85f, 1.0f);
	const FLinearColor StatusValue(1.00f, 1.00f, 1.00f, 1.0f);
	const FLinearColor StatusGood(0.40f, 0.95f, 0.50f, 1.0f);
	const FLinearColor StatusBusy(0.95f, 0.85f, 0.30f, 1.0f);

	const FLinearColor BtnBgEnabled(0.18f, 0.35f, 0.62f, 0.95f);
	const FLinearColor BtnBgHovered(0.30f, 0.55f, 0.85f, 0.95f);
	const FLinearColor BtnBgDisabled(0.20f, 0.20f, 0.22f, 0.65f);
	const FLinearColor BtnBorder(0.05f, 0.10f, 0.20f, 1.0f);
	const FLinearColor BtnTextEnabled(1.0f, 1.0f, 1.0f, 1.0f);
	const FLinearColor BtnTextDisabled(0.55f, 0.55f, 0.55f, 1.0f);

	constexpr float TopReserve = 130.f;
	constexpr float BottomReserve = 120.f;
	constexpr float SidePad = 40.f;

	constexpr float ButtonWidth = 240.f;
	constexpr float ButtonHeight = 52.f;
	constexpr float ButtonGap = 24.f;

	FLinearColor ColorForSide(EC4Piece Side)
	{
		if (Side == EC4Piece::Red) return PieceRed;
		if (Side == EC4Piece::Yellow) return YellowText;
		return FLinearColor::White;
	}

	const TCHAR* SideName(EC4Piece Side)
	{
		switch (Side)
		{
		case EC4Piece::Red:    return TEXT("Red");
		case EC4Piece::Yellow: return TEXT("Yellow");
		default:               return TEXT("");
		}
	}
}

void AConnectFourHUD::ComputeBoardLayout(float& OutOriginX, float& OutOriginY, float& OutCellSize) const
{
	if (!Canvas)
	{
		OutOriginX = OutOriginY = 0.f;
		OutCellSize = 0.f;
		return;
	}

	const float W = Canvas->SizeX;
	const float H = Canvas->SizeY;

	const float MaxBoardW = W - 2.f * SidePad;
	const float MaxBoardH = H - TopReserve - BottomReserve;
	const float CellByW = MaxBoardW / FConnectFourBoard::Cols;
	const float CellByH = MaxBoardH / FConnectFourBoard::Rows;

	OutCellSize = FMath::Max(0.f, FMath::Min(CellByW, CellByH));
	const float BoardW = OutCellSize * FConnectFourBoard::Cols;
	const float BoardH = OutCellSize * FConnectFourBoard::Rows;
	OutOriginX = (W - BoardW) * 0.5f;
	OutOriginY = TopReserve + ((H - TopReserve - BottomReserve) - BoardH) * 0.5f;
}

int32 AConnectFourHUD::ColumnAt(float OX, float OY, float CS, float MouseX, float MouseY) const
{
	if (CS <= 0.f)
	{
		return -1;
	}
	const float BoardBottom = OY + CS * FConnectFourBoard::Rows;
	if (MouseY < 0.f || MouseY > BoardBottom)
	{
		return -1;
	}
	if (MouseX < OX || MouseX > OX + CS * FConnectFourBoard::Cols)
	{
		return -1;
	}
	const int32 Col = FMath::FloorToInt((MouseX - OX) / CS);
	return FMath::Clamp(Col, 0, FConnectFourBoard::Cols - 1);
}

EConnectFourButton AConnectFourHUD::ButtonAtPos(float MX, float MY) const
{
	for (const FButtonRect& B : Buttons)
	{
		if (!B.bEnabled) continue;
		if (MX >= B.Pos.X && MX <= B.Pos.X + B.Size.X &&
			MY >= B.Pos.Y && MY <= B.Pos.Y + B.Size.Y)
		{
			return B.Id;
		}
	}
	return EConnectFourButton::None;
}

// ----------------------------------------------------------------------------
// Tiny text helpers
// ----------------------------------------------------------------------------

void AConnectFourHUD::DrawLeftText(const FString& Text, float X, float Y, UFont* Font, FLinearColor Color, float Scale)
{
	if (!Canvas || !Font) return;
	FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Color);
	Item.Scale = FVector2D(Scale, Scale);
	Item.EnableShadow(FLinearColor::Black);
	Canvas->DrawItem(Item);
}

void AConnectFourHUD::DrawCenteredText(const FString& Text, float CenterX, float Y, UFont* Font, FLinearColor Color, float Scale)
{
	if (!Canvas || !Font) return;
	const float Width = Font->GetStringSize(*Text) * Scale;
	DrawLeftText(Text, CenterX - Width * 0.5f, Y, Font, Color, Scale);
}

void AConnectFourHUD::DrawRightText(const FString& Text, float RightX, float Y, UFont* Font, FLinearColor Color, float Scale)
{
	if (!Canvas || !Font) return;
	const float Width = Font->GetStringSize(*Text) * Scale;
	DrawLeftText(Text, RightX - Width, Y, Font, Color, Scale);
}

void AConnectFourHUD::DrawCircleAt(FVector2D Center, float Radius, FLinearColor Color)
{
	if (!Canvas) return;
	const int32 Segments = 28;
	TArray<FCanvasUVTri> Tris;
	Tris.Reserve(Segments);
	for (int32 i = 0; i < Segments; ++i)
	{
		const float A0 = (2.f * PI * i) / Segments;
		const float A1 = (2.f * PI * (i + 1)) / Segments;
		FCanvasUVTri T;
		T.V0_Pos = Center;
		T.V1_Pos = Center + FVector2D(FMath::Cos(A0) * Radius, FMath::Sin(A0) * Radius);
		T.V2_Pos = Center + FVector2D(FMath::Cos(A1) * Radius, FMath::Sin(A1) * Radius);
		T.V0_Color = T.V1_Color = T.V2_Color = Color;
		T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
		Tris.Add(T);
	}
	FCanvasTriangleItem Item(Tris, GWhiteTexture);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void AConnectFourHUD::DrawButton(const FButtonRect& Btn, bool bHovered)
{
	if (!Canvas) return;

	const FLinearColor Bg = !Btn.bEnabled ? BtnBgDisabled : (bHovered ? BtnBgHovered : BtnBgEnabled);
	const FLinearColor TextColor = Btn.bEnabled ? BtnTextEnabled : BtnTextDisabled;

	// Background
	{
		FCanvasTileItem Tile(Btn.Pos, Btn.Size, Bg);
		Tile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tile);
	}

	// Border (4 thin rects)
	const float B = 2.f;
	DrawRect(BtnBorder, Btn.Pos.X, Btn.Pos.Y, Btn.Size.X, B);
	DrawRect(BtnBorder, Btn.Pos.X, Btn.Pos.Y + Btn.Size.Y - B, Btn.Size.X, B);
	DrawRect(BtnBorder, Btn.Pos.X, Btn.Pos.Y, B, Btn.Size.Y);
	DrawRect(BtnBorder, Btn.Pos.X + Btn.Size.X - B, Btn.Pos.Y, B, Btn.Size.Y);

	// Centered label
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	if (Font)
	{
		const float LabelScale = 1.3f;
		const float W = Font->GetStringSize(*Btn.Label) * LabelScale;
		const float H = Font->GetMaxCharHeight() * LabelScale;
		const FVector2D Center = Btn.Pos + Btn.Size * 0.5f;
		DrawLeftText(Btn.Label, Center.X - W * 0.5f, Center.Y - H * 0.5f, Font, TextColor, LabelScale);
	}
}

// ----------------------------------------------------------------------------
// Top: title + status panel
// ----------------------------------------------------------------------------

void AConnectFourHUD::DrawTitleAndStatusPanel(AConnectFourGameModeBase* GM, float CanvasW)
{
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	if (!Font) return;

	// Top-left title
	DrawLeftText(TEXT("ConnectFour Online"), SidePad, 18.f, Font, TitleColor, 1.7f);

	// Top-right status panel
	const float RightX = CanvasW - SidePad;
	const EConnectFourPhase Phase = GM->GetPhase();

	// "You" line — visible whenever logged in
	if (Phase != EConnectFourPhase::BootingLogin)
	{
		FString YouLine = FString::Printf(TEXT("You: %s"), *GM->GetLocalPlayerName());
		if (Phase == EConnectFourPhase::Lobby || Phase == EConnectFourPhase::Playing || Phase == EConnectFourPhase::GameOver)
		{
			YouLine += FString::Printf(TEXT("  (%s)"), SideName(GM->GetLocalSide()));
			if (GM->IsLocalOwner())
			{
				YouLine += TEXT("  [HOST]");
			}
		}
		const FLinearColor LineColor = (Phase == EConnectFourPhase::Lobby || Phase == EConnectFourPhase::Playing || Phase == EConnectFourPhase::GameOver)
			? ColorForSide(GM->GetLocalSide()) : StatusValue;
		DrawRightText(YouLine, RightX, 22.f, Font, LineColor, 1.15f);
	}

	// "Opponent" line — only after match
	if (Phase == EConnectFourPhase::Lobby || Phase == EConnectFourPhase::Playing || Phase == EConnectFourPhase::GameOver)
	{
		FString OppLine = FString::Printf(TEXT("Opponent: %s  (%s)"),
			*GM->GetOpponentPlayerName(),
			SideName(GM->GetOpponentSide()));
		DrawRightText(OppLine, RightX, 50.f, Font, ColorForSide(GM->GetOpponentSide()), 1.15f);
	}

	// "Status" line
	{
		FString StatusLine = FString::Printf(TEXT("Status: %s"), *GM->GetStatusText());
		FLinearColor StatusCol = StatusValue;
		switch (Phase)
		{
		case EConnectFourPhase::BootingLogin:
		case EConnectFourPhase::Matchmaking:
			StatusCol = StatusBusy;
			break;
		case EConnectFourPhase::Lobby:
			StatusCol = GM->IsPartyReady() ? StatusGood : StatusBusy;
			if (!GM->IsPartyReady())
			{
				StatusLine = TEXT("Status: Connecting party...");
			}
			break;
		case EConnectFourPhase::Playing:
			StatusCol = StatusGood;
			break;
		default:
			break;
		}
		const float Y = (Phase == EConnectFourPhase::Lobby || Phase == EConnectFourPhase::Playing || Phase == EConnectFourPhase::GameOver) ? 78.f : 50.f;
		DrawRightText(StatusLine, RightX, Y, Font, StatusCol, 1.15f);
	}
}

// ----------------------------------------------------------------------------
// Middle: board
// ----------------------------------------------------------------------------

void AConnectFourHUD::DrawBoard(AConnectFourGameModeBase* GM, float OX, float OY, float CS, int32 HoverCol)
{
	if (!Canvas || CS <= 0.f) return;

	const FConnectFourBoard& Board = GM->GetBoard();
	const bool bInteractive = GM->IsBoardInteractive();
	const bool bLocalTurn = GM->IsLocalTurn();
	const bool bAnimating = GM->IsAnimating();
	const bool bShowBoardActive = GM->ShouldRenderBoard();   // Playing or GameOver
	const float BoardW = CS * FConnectFourBoard::Cols;
	const float BoardH = CS * FConnectFourBoard::Rows;
	const float Radius = CS * 0.42f;

	// Hover column tint — only while it's the local player's turn
	if (bLocalTurn && HoverCol >= 0 && !Board.IsColumnFull(HoverCol))
	{
		FCanvasTileItem HoverTile(
			FVector2D(OX + HoverCol * CS, 0.f),
			FVector2D(CS, OY + BoardH),
			HoverColumnTint);
		HoverTile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(HoverTile);
	}

	// Board background (dimmed when board is not active)
	{
		const FLinearColor BoardCol = bShowBoardActive ? BoardBlue : BoardBlueDim;
		FCanvasTileItem BoardBg(FVector2D(OX, OY), FVector2D(BoardW, BoardH), BoardCol);
		BoardBg.BlendMode = bShowBoardActive ? SE_BLEND_Opaque : SE_BLEND_Translucent;
		Canvas->DrawItem(BoardBg);
	}

	// Slots / pieces
	for (int32 c = 0; c < FConnectFourBoard::Cols; ++c)
	{
		for (int32 r = 0; r < FConnectFourBoard::Rows; ++r)
		{
			const int32 DrawRow = (FConnectFourBoard::Rows - 1) - r;
			const FVector2D Center(OX + c * CS + CS * 0.5f, OY + DrawRow * CS + CS * 0.5f);

			EC4Piece P = Board.GetCell(c, r);
			if (bAnimating && c == GM->GetAnimColumn() && r == GM->GetAnimTargetRow())
			{
				P = EC4Piece::Empty;
			}

			FLinearColor Color = bShowBoardActive ? SlotEmpty : SlotEmptyDim;
			if (P == EC4Piece::Red)
			{
				Color = PieceRed;
				if (!bShowBoardActive) Color.A = 0.35f;
			}
			else if (P == EC4Piece::Yellow)
			{
				Color = PieceYellow;
				if (!bShowBoardActive) Color.A = 0.35f;
			}
			DrawCircleAt(Center, Radius, Color);
		}
	}

	// Winning line highlight
	if (Board.bGameOver && Board.Winner != EC4Piece::Empty && !bAnimating)
	{
		for (int32 Idx : Board.WinningLine)
		{
			const int32 c = Idx / FConnectFourBoard::Rows;
			const int32 r = Idx % FConnectFourBoard::Rows;
			const int32 DrawRow = (FConnectFourBoard::Rows - 1) - r;
			const FVector2D Center(OX + c * CS + CS * 0.5f, OY + DrawRow * CS + CS * 0.5f);
			DrawCircleAt(Center, Radius * 1.05f, WinHighlight);
		}
	}

	// Falling-piece animation
	if (bAnimating)
	{
		const float T = GM->GetAnimationT();
		const float TFall = T * T;
		const int32 DrawTargetRow = (FConnectFourBoard::Rows - 1) - GM->GetAnimTargetRow();
		const float TargetY = OY + DrawTargetRow * CS + CS * 0.5f;
		const float TopY = OY - CS * 0.5f;
		const float CurrentY = TopY + (TargetY - TopY) * TFall;
		const float CenterX = OX + GM->GetAnimColumn() * CS + CS * 0.5f;

		const FLinearColor FallColor = (GM->GetAnimPiece() == EC4Piece::Red) ? PieceRed : PieceYellow;
		DrawCircleAt(FVector2D(CenterX, CurrentY), Radius, FallColor);
	}

	// Hover preview piece — only while it's the local player's turn,
	// and always render it in the local player's color (Board.CurrentPlayer
	// already equals LocalSide here, but being explicit avoids future foot-guns).
	if (bLocalTurn && HoverCol >= 0 && !Board.IsColumnFull(HoverCol) && !bAnimating)
	{
		FLinearColor Preview = (GM->GetLocalSide() == EC4Piece::Red) ? PieceRed : PieceYellow;
		Preview.A = 0.6f;
		const FVector2D Center(OX + HoverCol * CS + CS * 0.5f, OY - CS * 0.5f);
		DrawCircleAt(Center, Radius, Preview);
	}
}

// ----------------------------------------------------------------------------
// Bottom: turn indicator + buttons
// ----------------------------------------------------------------------------

void AConnectFourHUD::DrawBottomPanel(AConnectFourGameModeBase* GM, float CanvasW, float CanvasH)
{
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	if (!Font) return;

	const FConnectFourBoard& Board = GM->GetBoard();
	const EConnectFourPhase Phase = GM->GetPhase();

	const float BottomCenterX = CanvasW * 0.5f;
	const float MessageY = CanvasH - BottomReserve + 8.f;
	const float ButtonY = CanvasH - BottomReserve + 40.f;

	FString Message;
	FLinearColor MessageColor = HintColor;
	float MessageScale = 1.4f;

	switch (Phase)
	{
	case EConnectFourPhase::BootingLogin:
		Message = TEXT("Signing in to PlayFab...");
		MessageColor = StatusBusy;
		break;

	case EConnectFourPhase::Menu:
		Message = TEXT("Click Find Match to play online.");
		break;

	case EConnectFourPhase::Matchmaking:
		Message = TEXT("Searching for an opponent...");
		MessageColor = StatusBusy;
		break;

	case EConnectFourPhase::Lobby:
		if (GM->IsLocalOwner())
		{
			Message = GM->IsPartyReady()
				? TEXT("Both players connected. Click Start Game to begin.")
				: TEXT("Connecting to your opponent...");
			MessageColor = GM->IsPartyReady() ? StatusGood : StatusBusy;
		}
		else
		{
			Message = GM->IsPartyReady()
				? TEXT("Connected. Waiting for host to start the game...")
				: TEXT("Connecting to host...");
			MessageColor = GM->IsPartyReady() ? HintColor : StatusBusy;
		}
		break;

	case EConnectFourPhase::Playing:
	{
		// Turn indicator by NAME (color tint only as a visual cue).
		const EC4Piece TurnSide = GM->IsAnimating() ? GM->GetAnimPiece() : Board.CurrentPlayer;
		const FString TurnName = GM->GetNameForSide(TurnSide);
		Message = FString::Printf(TEXT("%s's turn"), *TurnName);
		MessageColor = ColorForSide(TurnSide);
		MessageScale = 1.7f;
		break;
	}

	case EConnectFourPhase::GameOver:
	{
		if (Board.Winner == EC4Piece::Empty)
		{
			Message = TEXT("Draw");
			MessageColor = HintColor;
		}
		else
		{
			const FString WinName = GM->GetNameForSide(Board.Winner);
			Message = FString::Printf(TEXT("%s wins!"), *WinName);
			MessageColor = ColorForSide(Board.Winner);
		}
		MessageScale = 1.7f;
		break;
	}
	}

	if (!Message.IsEmpty())
	{
		DrawCenteredText(Message, BottomCenterX, MessageY, Font, MessageColor, MessageScale);
	}

	// Hint line — always visible at the very bottom
	{
		FString Hint;
		switch (Phase)
		{
		case EConnectFourPhase::Playing:
			Hint = TEXT("Click a column to drop your piece  -  Ctrl+E to exit");
			break;
		case EConnectFourPhase::GameOver:
			Hint = TEXT("Press R or Back to Menu to play again  -  Ctrl+E to exit");
			break;
		default:
			Hint = TEXT("Ctrl+E to exit");
			break;
		}
		DrawCenteredText(Hint, BottomCenterX, CanvasH - 22.f, Font, HintColor, 1.0f);
	}
}

// ----------------------------------------------------------------------------
// DrawHUD: orchestrates everything
// ----------------------------------------------------------------------------

void AConnectFourHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas) return;

	UWorld* World = GetWorld();
	AConnectFourGameModeBase* GM = World ? Cast<AConnectFourGameModeBase>(World->GetAuthGameMode()) : nullptr;
	if (!GM) return;

	const float CanvasW = Canvas->SizeX;
	const float CanvasH = Canvas->SizeY;

	// 1) Layout: board geometry
	float OX = 0.f, OY = 0.f, CS = 0.f;
	ComputeBoardLayout(OX, OY, CS);

	// 2) Build the button list for the current phase
	Buttons.Reset();
	const EConnectFourPhase Phase = GM->GetPhase();
	const float ButtonY = CanvasH - BottomReserve + 40.f;

	auto AddCenterButton = [&](EConnectFourButton Id, const FString& Label, bool bEnabled)
	{
		FButtonRect B;
		B.Id = Id;
		B.Size = FVector2D(ButtonWidth, ButtonHeight);
		B.Pos  = FVector2D(CanvasW * 0.5f - ButtonWidth * 0.5f, ButtonY);
		B.Label = Label;
		B.bEnabled = bEnabled;
		Buttons.Add(B);
	};

	switch (Phase)
	{
	case EConnectFourPhase::Menu:
		AddCenterButton(EConnectFourButton::FindMatch, TEXT("Find Match"), true);
		break;
	case EConnectFourPhase::Matchmaking:
		AddCenterButton(EConnectFourButton::CancelSearch, TEXT("Cancel"), true);
		break;
	case EConnectFourPhase::Lobby:
		if (GM->IsLocalOwner())
		{
			AddCenterButton(EConnectFourButton::StartGame, TEXT("Start Game"), GM->IsStartGameEnabled());
		}
		break;
	case EConnectFourPhase::GameOver:
		AddCenterButton(EConnectFourButton::BackToMenu, TEXT("Back to Menu"), true);
		break;
	default:
		break;
	}

	// 3) Mouse → hovered button + hovered column
	APlayerController* PC = PlayerOwner;
	float MX = 0.f, MY = 0.f;
	const bool bHaveMouse = PC && PC->GetMousePosition(MX, MY);

	LastHoveredButton = bHaveMouse ? ButtonAtPos(MX, MY) : EConnectFourButton::None;

	// Board column hover only valid while it's the local player's turn (and when no button is hovered)
	if (bHaveMouse && GM->IsLocalTurn() && LastHoveredButton == EConnectFourButton::None)
	{
		LastHoveredColumn = ColumnAt(OX, OY, CS, MX, MY);
	}
	else
	{
		LastHoveredColumn = -1;
	}

	// 4) Title + status panel
	DrawTitleAndStatusPanel(GM, CanvasW);

	// 5) Board (always drawn, dimmed unless Playing/GameOver)
	DrawBoard(GM, OX, OY, CS, LastHoveredColumn);

	// 6) Bottom: message + buttons
	DrawBottomPanel(GM, CanvasW, CanvasH);

	for (const FButtonRect& B : Buttons)
	{
		DrawButton(B, B.Id == LastHoveredButton);
	}
}
