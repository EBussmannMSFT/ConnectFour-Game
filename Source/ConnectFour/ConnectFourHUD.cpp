#include "ConnectFourHUD.h"
#include "ConnectFourGameModeBase.h"
#include "ConnectFourPlayerController.h"
#include "ConnectFourBoard.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "RenderUtils.h"

namespace
{
	const FLinearColor BoardBlue(0.10f, 0.30f, 0.65f, 1.0f);
	const FLinearColor SlotEmpty(0.92f, 0.92f, 0.92f, 1.0f);
	const FLinearColor PieceRed(0.85f, 0.20f, 0.20f, 1.0f);
	const FLinearColor PieceYellow(0.95f, 0.85f, 0.20f, 1.0f);
	const FLinearColor YellowText(0.95f, 0.75f, 0.00f, 1.0f);
	const FLinearColor HoverColumnTint(1.0f, 1.0f, 1.0f, 0.18f);
	const FLinearColor WinHighlight(0.10f, 0.95f, 0.20f, 0.55f);
	const FLinearColor HintColor(0.85f, 0.85f, 0.85f, 1.0f);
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
	const float TopReserve = 100.f;
	const float BottomReserve = 60.f;
	const float SidePad = 40.f;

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

void AConnectFourHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}

	UWorld* World = GetWorld();
	AConnectFourGameModeBase* GM = World ? Cast<AConnectFourGameModeBase>(World->GetAuthGameMode()) : nullptr;
	if (!GM)
	{
		return;
	}

	const FConnectFourBoard& Board = GM->GetBoard();

	float OX = 0.f, OY = 0.f, CS = 0.f;
	ComputeBoardLayout(OX, OY, CS);
	if (CS <= 0.f)
	{
		return;
	}

	APlayerController* PC = PlayerOwner;
	if (PC)
	{
		float MX = 0.f, MY = 0.f;
		if (PC->GetMousePosition(MX, MY))
		{
			LastHoveredColumn = ColumnAt(OX, OY, CS, MX, MY);
		}
		else
		{
			LastHoveredColumn = -1;
		}
	}
	const int32 HoverCol = LastHoveredColumn;

	const bool bAnimating = GM->IsAnimating();
	const int32 AnimCol = GM->GetAnimColumn();
	const int32 AnimRow = GM->GetAnimTargetRow();
	const EC4Piece AnimPiece = GM->GetAnimPiece();

	const float BoardW = CS * FConnectFourBoard::Cols;
	const float BoardH = CS * FConnectFourBoard::Rows;
	const float Radius = CS * 0.42f;

	auto DrawCircle = [this](FVector2D Center, float CircleRadius, FLinearColor Color)
	{
		const int32 Segments = 28;
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(Segments);
		for (int32 i = 0; i < Segments; ++i)
		{
			const float A0 = (2.f * PI * i) / Segments;
			const float A1 = (2.f * PI * (i + 1)) / Segments;
			FCanvasUVTri T;
			T.V0_Pos = Center;
			T.V1_Pos = Center + FVector2D(FMath::Cos(A0) * CircleRadius, FMath::Sin(A0) * CircleRadius);
			T.V2_Pos = Center + FVector2D(FMath::Cos(A1) * CircleRadius, FMath::Sin(A1) * CircleRadius);
			T.V0_Color = T.V1_Color = T.V2_Color = Color;
			T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
			Tris.Add(T);
		}
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	};

	if (HoverCol >= 0 && !Board.bGameOver && !Board.IsColumnFull(HoverCol))
	{
		FCanvasTileItem HoverTile(
			FVector2D(OX + HoverCol * CS, 0.f),
			FVector2D(CS, OY + BoardH),
			HoverColumnTint);
		HoverTile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(HoverTile);
	}

	{
		FCanvasTileItem BoardBg(FVector2D(OX, OY), FVector2D(BoardW, BoardH), BoardBlue);
		BoardBg.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(BoardBg);
	}

	for (int32 c = 0; c < FConnectFourBoard::Cols; ++c)
	{
		for (int32 r = 0; r < FConnectFourBoard::Rows; ++r)
		{
			const int32 DrawRow = (FConnectFourBoard::Rows - 1) - r;
			const FVector2D Center(OX + c * CS + CS * 0.5f, OY + DrawRow * CS + CS * 0.5f);

			EC4Piece P = Board.GetCell(c, r);
			if (bAnimating && c == AnimCol && r == AnimRow)
			{
				P = EC4Piece::Empty;
			}

			FLinearColor Color = SlotEmpty;
			if (P == EC4Piece::Red)
			{
				Color = PieceRed;
			}
			else if (P == EC4Piece::Yellow)
			{
				Color = PieceYellow;
			}
			DrawCircle(Center, Radius, Color);
		}
	}

	if (Board.bGameOver && Board.Winner != EC4Piece::Empty && !bAnimating)
	{
		for (int32 Idx : Board.WinningLine)
		{
			const int32 c = Idx / FConnectFourBoard::Rows;
			const int32 r = Idx % FConnectFourBoard::Rows;
			const int32 DrawRow = (FConnectFourBoard::Rows - 1) - r;
			const FVector2D Center(OX + c * CS + CS * 0.5f, OY + DrawRow * CS + CS * 0.5f);
			DrawCircle(Center, Radius * 1.05f, WinHighlight);
		}
	}

	if (bAnimating)
	{
		const float T = GM->GetAnimationT();
		const float TFall = T * T;
		const int32 DrawTargetRow = (FConnectFourBoard::Rows - 1) - AnimRow;
		const float TargetY = OY + DrawTargetRow * CS + CS * 0.5f;
		const float TopY = OY - CS * 0.5f;
		const float CurrentY = TopY + (TargetY - TopY) * TFall;
		const float CenterX = OX + AnimCol * CS + CS * 0.5f;

		const FLinearColor FallColor = (AnimPiece == EC4Piece::Red) ? PieceRed : PieceYellow;
		DrawCircle(FVector2D(CenterX, CurrentY), Radius, FallColor);
	}

	if (HoverCol >= 0 && !Board.bGameOver && !Board.IsColumnFull(HoverCol) && !bAnimating)
	{
		FLinearColor Preview = (Board.CurrentPlayer == EC4Piece::Red) ? PieceRed : PieceYellow;
		Preview.A = 0.6f;
		const FVector2D Center(OX + HoverCol * CS + CS * 0.5f, OY - CS * 0.5f);
		DrawCircle(Center, Radius, Preview);
	}

	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;

	FString Status;
	FLinearColor StatusColor = FLinearColor::White;
	if (bAnimating)
	{
		Status = (AnimPiece == EC4Piece::Red) ? TEXT("Red's turn") : TEXT("Yellow's turn");
		StatusColor = (AnimPiece == EC4Piece::Red) ? PieceRed : YellowText;
	}
	else if (Board.bGameOver)
	{
		if (Board.Winner == EC4Piece::Red)
		{
			Status = TEXT("Red wins!");
			StatusColor = PieceRed;
		}
		else if (Board.Winner == EC4Piece::Yellow)
		{
			Status = TEXT("Yellow wins!");
			StatusColor = YellowText;
		}
		else
		{
			Status = TEXT("Draw");
		}
	}
	else
	{
		Status = (Board.CurrentPlayer == EC4Piece::Red) ? TEXT("Red's turn") : TEXT("Yellow's turn");
		StatusColor = (Board.CurrentPlayer == EC4Piece::Red) ? PieceRed : YellowText;
	}

	{
		FCanvasTextItem TextItem(FVector2D(OX, 24.f), FText::FromString(Status), Font, StatusColor);
		TextItem.Scale = FVector2D(1.6f, 1.6f);
		TextItem.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(TextItem);
	}

	{
		FCanvasTextItem HintItem(
			FVector2D(OX, OY + BoardH + 12.f),
			FText::FromString(TEXT("Click a column to drop  -  Press R to restart  -  Ctrl+E to exit")),
			Font,
			HintColor);
		HintItem.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(HintItem);
	}
}
