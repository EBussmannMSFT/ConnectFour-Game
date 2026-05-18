#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "ConnectFourHUD.generated.h"

/** Identities for the on-screen Canvas-drawn buttons. */
UENUM()
enum class EConnectFourButton : uint8
{
	None,
	FindMatch,
	CancelSearch,
	StartGame,
	BackToMenu,
};

UCLASS()
class CONNECTFOUR_API AConnectFourHUD : public AHUD
{
	GENERATED_BODY()

public:
	/** Updated each DrawHUD pass. -1 if mouse is not over a board column. */
	int32 LastHoveredColumn = -1;

	/** Updated each DrawHUD pass. EConnectFourButton::None if mouse is not over any button. */
	EConnectFourButton LastHoveredButton = EConnectFourButton::None;

protected:
	virtual void DrawHUD() override;

private:
	struct FButtonRect
	{
		EConnectFourButton Id = EConnectFourButton::None;
		FVector2D Pos = FVector2D::ZeroVector;
		FVector2D Size = FVector2D::ZeroVector;
		FString Label;
		bool bEnabled = true;
	};

	TArray<FButtonRect> Buttons;

	void ComputeBoardLayout(float& OutOriginX, float& OutOriginY, float& OutCellSize) const;
	int32 ColumnAt(float OX, float OY, float CS, float MouseX, float MouseY) const;
	EConnectFourButton ButtonAtPos(float MX, float MY) const;

	void DrawCenteredText(const FString& Text, float CenterX, float Y, class UFont* Font, FLinearColor Color, float Scale = 1.0f);
	void DrawLeftText(const FString& Text, float X, float Y, class UFont* Font, FLinearColor Color, float Scale = 1.0f);
	void DrawRightText(const FString& Text, float RightX, float Y, class UFont* Font, FLinearColor Color, float Scale = 1.0f);
	void DrawButton(const FButtonRect& Btn, bool bHovered);
	void DrawCircleAt(FVector2D Center, float Radius, FLinearColor Color);

	void DrawTitleAndStatusPanel(class AConnectFourGameModeBase* GM, float CanvasW);
	void DrawBoard(AConnectFourGameModeBase* GM, float OX, float OY, float CS, int32 HoverCol);
	void DrawBottomPanel(AConnectFourGameModeBase* GM, float CanvasW, float CanvasH);
};
