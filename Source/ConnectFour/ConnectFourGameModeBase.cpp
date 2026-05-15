#include "ConnectFourGameModeBase.h"
#include "ConnectFourPlayerController.h"
#include "ConnectFourHUD.h"
#include "Engine/World.h"

AConnectFourGameModeBase::AConnectFourGameModeBase()
{
	PlayerControllerClass = AConnectFourPlayerController::StaticClass();
	HUDClass = AConnectFourHUD::StaticClass();
	DefaultPawnClass = nullptr;
}

bool AConnectFourGameModeBase::TryDropAtColumn(int32 Col)
{
	if (IsAnimating())
	{
		return false;
	}
	if (Board.bGameOver)
	{
		return false;
	}

	const int32 PendingRow = Board.NextOpenRow(Col);
	if (PendingRow < 0)
	{
		return false;
	}
	const EC4Piece DroppingPiece = Board.CurrentPlayer;

	if (!Board.DropPiece(Col))
	{
		return false;
	}

	AnimCol = Col;
	AnimRow = PendingRow;
	AnimPiece = DroppingPiece;
	AnimStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	return true;
}

void AConnectFourGameModeBase::ResetGame()
{
	Board.Reset();
	AnimCol = -1;
	AnimRow = -1;
	AnimPiece = EC4Piece::Empty;
	AnimStartTime = 0.f;
}

bool AConnectFourGameModeBase::IsAnimating() const
{
	if (AnimCol < 0)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const float Elapsed = World->GetTimeSeconds() - AnimStartTime;
	return Elapsed < AnimDuration;
}

float AConnectFourGameModeBase::GetAnimationT() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 1.f;
	}
	const float Elapsed = World->GetTimeSeconds() - AnimStartTime;
	return FMath::Clamp(Elapsed / AnimDuration, 0.f, 1.f);
}
