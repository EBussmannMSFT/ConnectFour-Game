#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ConnectFourPlayerController.generated.h"

UCLASS()
class CONNECTFOUR_API AConnectFourPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AConnectFourPlayerController();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

private:
	void HandleClick();
	void HandleRestart();
	void HandleExit();
};
