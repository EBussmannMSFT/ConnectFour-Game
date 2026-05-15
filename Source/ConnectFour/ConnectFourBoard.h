#pragma once

#include "CoreMinimal.h"

enum class EC4Piece : uint8
{
	Empty = 0,
	Red,
	Yellow
};

/**
 * Pure C++ Connect Four board state and rules.
 * Cells are indexed by [Col * Rows + Row] where Row 0 = bottom of the board.
 */
struct FConnectFourBoard
{
	static constexpr int32 Cols = 7;
	static constexpr int32 Rows = 6;

	FConnectFourBoard();

	void Reset();
	bool DropPiece(int32 Col);

	EC4Piece GetCell(int32 Col, int32 Row) const;
	bool IsColumnFull(int32 Col) const;
	int32 NextOpenRow(int32 Col) const;
	bool IsDraw() const;

	EC4Piece CurrentPlayer = EC4Piece::Red;
	bool bGameOver = false;
	EC4Piece Winner = EC4Piece::Empty;
	TArray<int32> WinningLine;
	int32 LastDropCol = -1;
	int32 LastDropRow = -1;
	int32 MoveCount = 0;

private:
	EC4Piece Cells[Cols * Rows];

	bool CheckWinFrom(int32 Col, int32 Row);
};
