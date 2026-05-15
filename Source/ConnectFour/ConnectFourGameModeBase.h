#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ConnectFourBoard.h"
#include "ConnectFourGameModeBase.generated.h"

UCLASS()
class CONNECTFOUR_API AConnectFourGameModeBase : public AGameModeBase
{
	GENERATED_BODY()

public:
	AConnectFourGameModeBase();

	static constexpr float AnimDuration = 0.30f;

	bool TryDropAtColumn(int32 Col);
	void ResetGame();

	const FConnectFourBoard& GetBoard() const { return Board; }

	bool IsAnimating() const;
	float GetAnimationT() const;
	int32 GetAnimColumn() const { return AnimCol; }
	int32 GetAnimTargetRow() const { return AnimRow; }
	EC4Piece GetAnimPiece() const { return AnimPiece; }

private:
	FConnectFourBoard Board;

	int32 AnimCol = -1;
	int32 AnimRow = -1;
	EC4Piece AnimPiece = EC4Piece::Empty;
	float AnimStartTime = 0.f;
};
