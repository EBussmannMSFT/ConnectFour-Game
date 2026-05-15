#include "ConnectFourBoard.h"

FConnectFourBoard::FConnectFourBoard()
{
	Reset();
}

void FConnectFourBoard::Reset()
{
	for (int32 i = 0; i < Cols * Rows; ++i)
	{
		Cells[i] = EC4Piece::Empty;
	}
	CurrentPlayer = EC4Piece::Red;
	bGameOver = false;
	Winner = EC4Piece::Empty;
	WinningLine.Reset();
	LastDropCol = -1;
	LastDropRow = -1;
	MoveCount = 0;
}

EC4Piece FConnectFourBoard::GetCell(int32 Col, int32 Row) const
{
	if (Col < 0 || Col >= Cols || Row < 0 || Row >= Rows)
	{
		return EC4Piece::Empty;
	}
	return Cells[Col * Rows + Row];
}

int32 FConnectFourBoard::NextOpenRow(int32 Col) const
{
	if (Col < 0 || Col >= Cols)
	{
		return -1;
	}
	for (int32 r = 0; r < Rows; ++r)
	{
		if (Cells[Col * Rows + r] == EC4Piece::Empty)
		{
			return r;
		}
	}
	return -1;
}

bool FConnectFourBoard::IsColumnFull(int32 Col) const
{
	return NextOpenRow(Col) == -1;
}

bool FConnectFourBoard::IsDraw() const
{
	return MoveCount >= Cols * Rows && Winner == EC4Piece::Empty;
}

bool FConnectFourBoard::DropPiece(int32 Col)
{
	if (bGameOver)
	{
		return false;
	}
	const int32 Row = NextOpenRow(Col);
	if (Row < 0)
	{
		return false;
	}

	Cells[Col * Rows + Row] = CurrentPlayer;
	LastDropCol = Col;
	LastDropRow = Row;
	++MoveCount;

	if (CheckWinFrom(Col, Row))
	{
		Winner = CurrentPlayer;
		bGameOver = true;
	}
	else if (MoveCount >= Cols * Rows)
	{
		bGameOver = true;
	}
	else
	{
		CurrentPlayer = (CurrentPlayer == EC4Piece::Red) ? EC4Piece::Yellow : EC4Piece::Red;
	}
	return true;
}

bool FConnectFourBoard::CheckWinFrom(int32 Col, int32 Row)
{
	const EC4Piece P = Cells[Col * Rows + Row];
	if (P == EC4Piece::Empty)
	{
		return false;
	}

	static const int32 Dirs[4][2] = { {1, 0}, {0, 1}, {1, 1}, {1, -1} };

	for (const auto& D : Dirs)
	{
		const int32 dx = D[0];
		const int32 dy = D[1];

		TArray<int32> Line;
		Line.Add(Col * Rows + Row);

		int32 cx = Col + dx;
		int32 cy = Row + dy;
		while (cx >= 0 && cx < Cols && cy >= 0 && cy < Rows && Cells[cx * Rows + cy] == P)
		{
			Line.Add(cx * Rows + cy);
			cx += dx; cy += dy;
		}

		cx = Col - dx;
		cy = Row - dy;
		while (cx >= 0 && cx < Cols && cy >= 0 && cy < Rows && Cells[cx * Rows + cy] == P)
		{
			Line.Add(cx * Rows + cy);
			cx -= dx; cy -= dy;
		}

		if (Line.Num() >= 4)
		{
			WinningLine = Line;
			return true;
		}
	}
	return false;
}
