#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "ConnectFourHUD.generated.h"

UCLASS()
class CONNECTFOUR_API AConnectFourHUD : public AHUD
{
	GENERATED_BODY()

public:
	int32 LastHoveredColumn = -1;

protected:
	virtual void DrawHUD() override;

private:
	void ComputeBoardLayout(float& OutOriginX, float& OutOriginY, float& OutCellSize) const;
	int32 ColumnAt(float OX, float OY, float CS, float MouseX, float MouseY) const;
};
