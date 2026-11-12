#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "CanvasItem.h"
#include "OgHUD.generated.h"

class UTexture2D;
class AOgGameMode;
class AOgCar;

/**
 * Everything drawn over the picture: the neon loader, the car / spawn menu, the score display with its popups and
 * banners, and the instruments. Text is drawn from the vector fonts in the project's UI folder and every curve
 * from soft-edged textures, so the whole display stays sharp at any resolution, and it is redrawn every frame.
 */
UCLASS()
class OGSIM_API AOgHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

private:
	enum EAlign { Left, Centre, Right };
	FVector2D Measure(const FString& S, float Px, bool bBold = true);
	/** Px = height of a line of text in pixels. bMid: Y is the middle of the line instead of its top. */
	void Txt(const FString& S, float X, float Y, float Px, const FLinearColor& C, EAlign Align = Left, bool bMid = false, bool bBold = true, float Glow = 0.f);
	void Tile(UTexture2D* T, const FVector2D& Centre, const FVector2D& Size, const FLinearColor& C, float RotDeg = 0.f, bool bAdd = false, const FVector2D& UV0 = FVector2D(0, 0), const FVector2D& UV1 = FVector2D(1, 1));
	void Rect(float X, float Y, float W, float H, const FLinearColor& C);
	void Quad(const class FTexture* Tex, const FVector2D& Centre, const FVector2D& Size, const FLinearColor& C, float RotDeg, bool bAdd, const FVector2D& UV0, const FVector2D& UV1);
	void Flush();
	void Shade(const FVector2D& Pos, const FVector2D& Size, const FLinearColor& From, const FLinearColor& To, bool bAcross);
	/** A row of soft bars, pink at one end and cyan at the other, filled up to Frac. */
	void NeonBar(float X, float Y, float W, float H, float Frac, float Alpha = 1.f);

	void DrawLoader(AOgGameMode* GM);
	void DrawMenu(AOgGameMode* GM);
	void DrawScore(AOgGameMode* GM);
	void DrawSummary(AOgGameMode* GM);
	void DrawDamage(const AOgCar* Car);
	void DrawGauges(const AOgCar* Car);

	UPROPERTY() TObjectPtr<UTexture2D> Logo;
	UPROPERTY() TObjectPtr<UTexture2D> Bar;
	UPROPERTY() TObjectPtr<UTexture2D> Dot;
	UPROPERTY() TObjectPtr<UTexture2D> Ring;
	UPROPERTY() TObjectPtr<UTexture2D> Needle;
	UPROPERTY() TObjectPtr<UTexture2D> Glow;
	UPROPERTY() TObjectPtr<UTexture2D> Edge;
	UPROPERTY() TObjectPtr<UTexture2D> Pill;
	UPROPERTY() TObjectPtr<class UFont> Carrier;
	FString FontBold, FontSemi;
	float FontK = 1.f;                 // font size that gives a line one pixel high
	TArray<FVector2D> LogoLetters;     // each letter's [left, right] as a fraction of the logo's width
	TArray<FVector2D> GTrail;
	TArray<FCanvasUVTri> BatchTris;    // shapes waiting to be drawn together
	const class FTexture* BatchTex = nullptr;
	bool BatchAdd = false;
	float W = 1920.f, H = 1080.f, U = 1.f, ShownScore = 0.f, ScorePunch = 0.f, LastScore = 0.f, RealTime = 0.f;
};
