#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HiggsHUD.generated.h"

/** Canvas HUD: score + combo up top, speed/gear/rpm bottom right, popups, crash banner. */
UCLASS()
class HIGGSNH_API AHiggsHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
private:
	void Text(const FString& S, float X, float Y, float Scale, const FLinearColor& C, bool bCentre = false, bool bRight = false);
};
