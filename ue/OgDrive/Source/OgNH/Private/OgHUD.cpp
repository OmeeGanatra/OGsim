#include "OgHUD.h"
#include "OgGameMode.h"
#include "OgCar.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/Font.h"
#include "CanvasItem.h"
#include "ImageUtils.h"
#include "Fonts/SlateFontInfo.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const FLinearColor White(1, 1, 1), Dim(1, 1, 1, 0.6f), Faint(1, 1, 1, 0.16f), Night(0.0025f, 0.003f, 0.008f);
	const FLinearColor Pink(1.f, 0.16f, 0.62f), Cyan(0.1f, 0.85f, 1.f), Gold(1.f, 0.82f, 0.25f), Hot(1.f, 0.2f, 0.26f), Lime(0.4f, 1.f, 0.45f), Violet(0.62f, 0.4f, 1.f);
	FLinearColor Fade(const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, C.A * A); }
	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T) { return FMath::Lerp(A, B, FMath::Clamp(T, 0.f, 1.f)); }
	float Hash(float N) { return FMath::Frac(FMath::Sin(N * 12.9898f) * 43758.5453f); }
	FString Num(float V) { return FText::AsNumber(FMath::FloorToInt(V)).ToString(); }
}

void AOgHUD::BeginPlay()
{
	Super::BeginPlay();
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("UI"));
	auto Tex = [&](const TCHAR* Name) -> UTexture2D*
	{
		UTexture2D* T = FImageUtils::ImportFileAsTexture2D(Dir / Name);
		if (!T) UE_LOG(LogTemp, Warning, TEXT("OG HUD missing %s (run branding/make_brand.py)"), Name);
		return T;
	};
	Logo = Tex(TEXT("logo.png")); Bar = Tex(TEXT("bar.png")); Dot = Tex(TEXT("dot.png")); Ring = Tex(TEXT("ring.png"));
	Needle = Tex(TEXT("needle.png")); Glow = Tex(TEXT("glow.png")); Edge = Tex(TEXT("edge.png")); Pill = Tex(TEXT("pill.png"));
	FontBold = Dir / TEXT("Rajdhani-Bold.ttf"); FontSemi = Dir / TEXT("Rajdhani-SemiBold.ttf");
	// The canvas only draws text that carries a font object, so every text item gets this empty one; the typeface and
	// size actually used come from the font file named in the item's own font description.
	Carrier = NewObject<UFont>(this);
	Carrier->FontCacheType = EFontCacheType::Runtime;

	FString Text; TSharedPtr<FJsonObject> J;
	if (FFileHelper::LoadFileToString(Text, *(Dir / TEXT("logo.json"))) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) && J.IsValid())
		for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("letters"))) LogoLetters.Add(FVector2D(V->AsArray()[0]->AsNumber(), V->AsArray()[1]->AsNumber()));

	// Work out which font size gives a line of text exactly one pixel high, so everything else can be asked for in pixels.
	if (FSlateApplication::IsInitialized())
	{
		const double H100 = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(TEXT("0"), FSlateFontInfo(FontBold, 100.f)).Y;
		if (H100 > 1.0) FontK = 100.f / (float)H100;
	}
	UE_LOG(LogTemp, Display, TEXT("OG HUD logo=%d textures=%d letters=%d fontK=%.3f"), Logo ? 1 : 0, (Bar && Dot && Ring && Needle && Glow && Edge && Pill) ? 1 : 0, LogoLetters.Num(), FontK);
}

FVector2D AOgHUD::Measure(const FString& S, float Px, bool bBold)
{
	if (!FSlateApplication::IsInitialized()) return FVector2D(S.Len() * Px * 0.5f, Px);
	const auto Sz = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, FSlateFontInfo(bBold ? FontBold : FontSemi, Px * FontK));
	return FVector2D((double)Sz.X, (double)Sz.Y);
}

void AOgHUD::Txt(const FString& S, float X, float Y, float Px, const FLinearColor& C, EAlign Align, bool bMid, bool bBold, float GlowPx)
{
	if (S.IsEmpty() || Px < 1.f || C.A <= 0.003f || !Carrier) return;
	Flush();   // keep the drawing order: shapes queued so far go under this text
	FSlateFontInfo Font(bBold ? FontBold : FontSemi, Px * FontK);
	const FVector2D Sz = Measure(S, Px, bBold);
	if (Align == Centre) X -= Sz.X * 0.5f; else if (Align == Right) X -= Sz.X;
	if (bMid) Y -= Sz.Y * 0.5f;
	const FText T = FText::FromString(S);
	if (GlowPx > 0.5f)
	{
		// Neon: two soft coloured halos under the text, then the text itself nearly white.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			FSlateFontInfo G = Font;
			G.OutlineSettings.OutlineSize = FMath::Max(1, FMath::RoundToInt(GlowPx * (Pass == 0 ? 1.f : 0.45f)));
			G.OutlineSettings.OutlineColor = Fade(C, Pass == 0 ? 0.22f : 0.5f);
			FCanvasTextItem It(FVector2D(X, Y), T, Carrier, Fade(C, 0.f));
			It.SlateFontInfo = G;
			It.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(It);
		}
		FCanvasTextItem It(FVector2D(X, Y), T, Carrier, Mix(C, FLinearColor(1, 1, 1, C.A), 0.75f));
		It.SlateFontInfo = Font;
		It.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(It);
		return;
	}
	FCanvasTextItem It(FVector2D(X, Y), T, Carrier, C);
	It.SlateFontInfo = Font;
	It.BlendMode = SE_BLEND_Translucent;
	It.EnableShadow(FLinearColor(0, 0, 0, 0.55f * C.A), FVector2D(FMath::Max(1.f, Px * 0.035f), FMath::Max(1.f, Px * 0.035f)));
	Canvas->DrawItem(It);
}

// Everything that is not text goes through here. Shapes are collected into one triangle list for as long as they
// share a texture and are sent to the canvas as a single draw: the rev counter alone is ~200 pieces, and drawn one
// at a time they cost more GPU time than the rest of the scene.
void AOgHUD::Flush()
{
	if (BatchTris.Num() == 0 || !Canvas) { BatchTris.Reset(); return; }
	FCanvasTriangleItem It(BatchTris, BatchTex);
	It.BlendMode = BatchAdd ? SE_BLEND_Additive : SE_BLEND_Translucent;
	Canvas->DrawItem(It);
	BatchTris.Reset();
}

void AOgHUD::Quad(const FTexture* Tex, const FVector2D& Centre, const FVector2D& Size, const FLinearColor& C, float RotDeg, bool bAdd, const FVector2D& UV0, const FVector2D& UV1)
{
	if (!Tex || C.A <= 0.003f) return;
	if (Tex != BatchTex || bAdd != BatchAdd) { Flush(); BatchTex = Tex; BatchAdd = bAdd; }
	const float Rad = FMath::DegreesToRadians(RotDeg), Cs = FMath::Cos(Rad), Sn = FMath::Sin(Rad);
	const FVector2D Hx = FVector2D(Cs, Sn) * Size.X * 0.5f, Hy = FVector2D(-Sn, Cs) * Size.Y * 0.5f;
	const FVector2D P0 = Centre - Hx - Hy, P1 = Centre + Hx - Hy, P2 = Centre + Hx + Hy, P3 = Centre - Hx + Hy;
	FCanvasUVTri A, B;
	A.V0_Pos = P0; A.V1_Pos = P1; A.V2_Pos = P2; A.V0_UV = UV0; A.V1_UV = FVector2D(UV1.X, UV0.Y); A.V2_UV = UV1;
	B.V0_Pos = P0; B.V1_Pos = P2; B.V2_Pos = P3; B.V0_UV = UV0; B.V1_UV = UV1; B.V2_UV = FVector2D(UV0.X, UV1.Y);
	A.V0_Color = A.V1_Color = A.V2_Color = B.V0_Color = B.V1_Color = B.V2_Color = C;
	BatchTris.Add(A); BatchTris.Add(B);
}

void AOgHUD::Tile(UTexture2D* T, const FVector2D& Centre, const FVector2D& Size, const FLinearColor& C, float RotDeg, bool bAdd, const FVector2D& UV0, const FVector2D& UV1)
{
	if (T && T->GetResource()) Quad(T->GetResource(), Centre, Size, C, RotDeg, bAdd, UV0, UV1);
}

void AOgHUD::Rect(float X, float Y, float Wd, float Ht, const FLinearColor& C)
{
	Quad(GWhiteTexture, FVector2D(X + Wd * 0.5f, Y + Ht * 0.5f), FVector2D(Wd, Ht), C, 0.f, false, FVector2D(0, 0), FVector2D(1, 1));
}

void AOgHUD::NeonBar(float X, float Y, float Wd, float Ht, float Frac, float Alpha)
{
	const int32 N = FMath::Max(8, FMath::RoundToInt(Wd / (Ht * 0.62f)));
	const float Step = Wd / N;
	for (int32 i = 0; i < N; ++i)
	{
		const float F = (i + 0.5f) / N;
		const bool bOn = F <= Frac;
		Tile(Bar, FVector2D(X + Step * (i + 0.5f), Y + Ht * 0.5f), FVector2D(Step * 0.78f, Ht), bOn ? Fade(Mix(Pink, Cyan, F), Alpha) : Fade(Faint, Alpha));
	}
	if (Frac > 0.01f && Frac < 0.995f) Tile(Glow, FVector2D(X + Wd * Frac, Y + Ht * 0.5f), FVector2D(Ht * 4.f, Ht * 4.f), Fade(Mix(Pink, Cyan, Frac), 0.16f * Alpha), 0.f, true);
}

void AOgHUD::DrawHUD()
{
	Super::DrawHUD();
	AOgGameMode* GM = GetWorld()->GetAuthGameMode<AOgGameMode>();
	if (!GM || !GM->Car() || !Canvas) return;
	W = Canvas->ClipX; H = Canvas->ClipY; U = H / 1080.f;
	RealTime += FMath::Min(GetWorld()->GetDeltaSeconds(), 0.05f);

	if (GM->Phase == EOgPhase::Boot) { DrawLoader(GM); Flush(); return; }
	if (GM->Phase == EOgPhase::Menu) { DrawMenu(GM); Flush(); return; }

	const AOgCar* Car = GM->Car();
	DrawScore(GM);
	if (!Car->IsCockpit()) DrawGauges(Car);
	// The drive opens out of black for a moment after the menu.
	if (GM->PhaseTime < 0.5f) Rect(0, 0, W, H, Fade(Night, 1.f - GM->PhaseTime / 0.5f));

	// Bottom left: the car, its driving aids, and the controls for the first seconds of a drive.
	const float HintA = FMath::Clamp(14.f - GM->PhaseTime, 0.f, 1.f);
	Txt(Car->DisplayName(), 34 * U, H - 96 * U, 26 * U, White);
	Txt(Car->AidsLine(), 34 * U, H - 64 * U, 19 * U, Dim, Left, false, false);
	Txt(FString::Printf(TEXT("%s CAM"), *Car->CameraName().ToString()), 34 * U, H - 38 * U, 17 * U, Fade(Cyan, 0.8f), Left, false, false);
	Txt(TEXT("W/S throttle · brake     A/D steer     SPACE handbrake     C camera     1/2/3 look"), 34 * U, H - 166 * U, 18 * U, Fade(White, 0.7f * HintA), Left, false, false);
	Txt(TEXT("L lights     H horn     N day/night     R reset     TAB garage"), 34 * U, H - 140 * U, 18 * U, Fade(White, 0.7f * HintA), Left, false, false);

	DrawSummary(GM);
	Flush();
}

// ------------------------------------------------------------------------------------------------ loader

void AOgHUD::DrawLoader(AOgGameMode* GM)
{
	const float T = GM->PhaseTime, Len = AOgGameMode::BootSeconds;
	const float Out = FMath::Clamp((Len - T) / 0.55f, 0.f, 1.f);   // lifts off the world at the end
	Rect(0, 0, W, H, Fade(Night, FMath::Min(1.f, Out * 1.6f)));

	// The sign: each tube strikes in turn, stutters for a moment, then holds with a faint mains shimmer.
	const float Lw = FMath::Min(W * 0.66f, H * 1.5f), Lh = Lw * 640.f / 2048.f;
	const FVector2D C(W * 0.5f, H * 0.44f);
	const int32 N = LogoLetters.Num();
	float AllOn = 0.f;
	if (Logo && N > 0)
	{
		for (int32 i = 0; i < N; ++i)
		{
			const float U0 = i == 0 ? 0.f : (LogoLetters[i - 1].Y + LogoLetters[i].X) * 0.5f, U1 = i == N - 1 ? 1.f : (LogoLetters[i].Y + LogoLetters[i + 1].X) * 0.5f;
			const float Since = T - (0.45f + i * 0.3f);
			float A = 0.05f;   // unlit glass
			if (Since > 0.f)
			{
				const float Settle = FMath::Clamp(Since / 0.45f, 0.f, 1.f);
				const bool bStutter = Settle < 1.f && Hash(FMath::FloorToFloat(T * 34.f) + i * 17.f) > 0.35f + 0.6f * Settle;
				A = bStutter ? 0.12f : 0.93f + 0.07f * FMath::Sin(T * 61.f + i * 2.1f);
				// One of the tubes never quite behaves.
				if (i == 3 && Settle >= 1.f && Hash(FMath::FloorToFloat(T * 21.f)) > 0.93f) A = 0.45f;
			}
			AllOn += A / N;
			const float X0 = C.X - Lw * 0.5f + Lw * U0, Wd = Lw * (U1 - U0);
			Tile(Logo, FVector2D(X0 + Wd * 0.5f, C.Y), FVector2D(Wd, Lh), FLinearColor(1, 1, 1, A * Out), 0.f, false, FVector2D(U0, 0), FVector2D(U1, 1));
		}
	}
	else { Txt(TEXT("OGSIM"), C.X, C.Y, 190 * U, Fade(Pink, Out), Centre, true, true, 22 * U); AllOn = FMath::Clamp(T / 2.f, 0.f, 1.f); }

	// Progress.
	const float P = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(T / (Len - 0.8f), 0.f, 1.f));
	const float Bw = FMath::Min(520 * U, W * 0.5f), By = C.Y + Lh * 0.62f;
	NeonBar(C.X - Bw * 0.5f, By, Bw, 9 * U, P, Out);
	Txt(P < 0.995f ? FString::Printf(TEXT("LOADING   %d%%"), FMath::RoundToInt(P * 100.f)) : FString(TEXT("READY")), C.X, By + 30 * U, 24 * U, Fade(P < 0.995f ? Dim : Cyan, Out), Centre, false, true);
	static const TCHAR* Tips[] = {
		TEXT("Pass close to traffic to build your combo. Crash and the run is over."),
		TEXT("Hold 200, 250 and 300 km/h for bigger speed bonuses."),
		TEXT("One on the left, one on the right, almost together: that is threading the needle."),
	};
	Txt(Tips[FMath::Min(2, (int32)(T / (Len / 3.f)))], C.X, H - 120 * U, 22 * U, Fade(White, 0.5f * Out), Centre, false, false);
	Txt(TEXT("VERSION 2"), W - 40 * U, H - 54 * U, 17 * U, Fade(White, 0.3f * Out), Right, false, false);
}

// ------------------------------------------------------------------------------------------------ menu

void AOgHUD::DrawMenu(AOgGameMode* GM)
{
	const float T = GM->PhaseTime, In = FMath::Clamp(T / 0.6f, 0.f, 1.f);
	// Darken the edges so the panels read over any backdrop; the middle stays clear for the car.
	Rect(0, 0, W, 150 * U, Fade(Night, 0.55f)); Rect(0, H - 150 * U, W, 150 * U, Fade(Night, 0.6f));

	if (Logo) Tile(Logo, FVector2D(56 * U + 190 * U, 76 * U), FVector2D(380 * U, 380 * U * 640.f / 2048.f), FLinearColor(1, 1, 1, In));
	Txt(FString::Printf(TEXT("BEST  %s"), *Num(GM->Best)), W - 56 * U, 44 * U, 30 * U, Fade(Gold, In), Right);
	Txt(FString::Printf(TEXT("LIFETIME  %s"), *Num(GM->Lifetime)), W - 56 * U, 82 * U, 20 * U, Fade(Dim, In), Right, false, false);

	if (GM->Cars.Num() == 0) { Txt(TEXT("NO CARS INSTALLED"), W / 2, H / 2, 60 * U, Hot, Centre, true); return; }
	const FOgCarInfo& Car = GM->Cars[GM->CarIdx];
	static const TCHAR* DensityName[3] = {TEXT("LIGHT"), TEXT("BUSY"), TEXT("RUSH HOUR")};
	const FString Values[5] = {Car.Name, GM->Spawns[GM->SpawnIdx].Name, GM->bNightSel ? TEXT("NIGHT") : TEXT("DAY"), DensityName[FMath::Clamp(GM->Density, 0, 2)], GM->PaintName()};
	const FString Extra[5] = {FString::Printf(TEXT("%d / %d"), GM->CarIdx + 1, GM->Cars.Num()), FString::Printf(TEXT("%d / %d"), GM->SpawnIdx + 1, GM->Spawns.Num()), FString(), FString(), FString()};
	static const TCHAR* Labels[5] = {TEXT("CAR"), TEXT("SPAWN POINT"), TEXT("TIME"), TEXT("TRAFFIC"), TEXT("PAINT")};

	// Left: the five choices.
	const float Px = 56 * U - (1.f - In) * 60 * U, Py = 200 * U, RowH = 112 * U, Pw = 560 * U;
	for (int32 r = 0; r < 5; ++r)
	{
		const bool bSel = r == GM->MenuRow;
		const float Y = Py + r * RowH;
		Rect(Px, Y, Pw, RowH - 12 * U, Fade(Night, bSel ? 0.78f : 0.5f * In));
		if (bSel)
		{
			const float Pulse = 0.75f + 0.25f * FMath::Sin(RealTime * 5.f);
			Rect(Px, Y, 5 * U, RowH - 12 * U, Fade(Pink, Pulse));
			Tile(Glow, FVector2D(Px, Y + (RowH - 12 * U) * 0.5f), FVector2D(70 * U, RowH * 1.2f), Fade(Pink, 0.12f * Pulse), 0.f, true);
			Txt(TEXT("<"), Px + Pw - 74 * U, Y + 50 * U, 40 * U, Fade(Cyan, Pulse), Centre, true);
			Txt(TEXT(">"), Px + Pw - 34 * U, Y + 50 * U, 40 * U, Fade(Cyan, Pulse), Centre, true);
		}
		Txt(Labels[r], Px + 26 * U, Y + 12 * U, 19 * U, Fade(bSel ? Cyan : Dim, In), Left, false, false);
		if (!Extra[r].IsEmpty()) Txt(Extra[r], Px + Pw - 110 * U, Y + 12 * U, 19 * U, Fade(Dim, In), Right, false, false);
		// Long names shrink to fit.
		float Sz = 44 * U; const float Room = Pw - (bSel ? 150 : 60) * U;
		const float Need = Measure(Values[r], Sz).X; if (Need > Room) Sz *= Room / Need;
		Txt(Values[r], Px + 26 * U, Y + 62 * U, Sz, Fade(bSel ? White : FLinearColor(1, 1, 1, 0.78f), In), Left, true);
	}

	// Right: what the chosen car is, straight from the data it drives on.
	const float Rw = 470 * U, Rx = W - 56 * U - Rw + (1.f - In) * 60 * U, Ry = 250 * U;
	Rect(Rx, Ry, Rw, 440 * U, Fade(Night, 0.62f * In));
	Rect(Rx, Ry, Rw, 4 * U, Fade(Cyan, In));
	{
		float Sz = 36 * U; const float Need = Measure(Car.Name, Sz).X; if (Need > Rw - 48 * U) Sz *= (Rw - 48 * U) / Need;
		Txt(Car.Name, Rx + 24 * U, Ry + 44 * U, Sz, Fade(White, In), Left, true);
	}
	Txt(FString::Printf(TEXT("%d-SPEED  ·  %s  ·  %s"), Car.Gears, Car.bTurbo ? TEXT("TURBO") : TEXT("NATURALLY ASPIRATED"), Car.bAwd ? TEXT("ALL-WHEEL DRIVE") : TEXT("REAR-WHEEL DRIVE")), Rx + 24 * U, Ry + 78 * U, 18 * U, Fade(Dim, In), Left, false, false);
	struct FStat { const TCHAR* Name; float V, Max; const TCHAR* Unit; };
	const FStat Stats[4] = {{TEXT("POWER"), Car.Hp, 900.f, TEXT("HP")}, {TEXT("TORQUE"), Car.Nm, 1000.f, TEXT("NM")}, {TEXT("WEIGHT"), Car.Kg, 2300.f, TEXT("KG")}, {TEXT("TOP SPEED"), Car.TopKmh, 380.f, TEXT("KM/H")}};
	for (int32 i = 0; i < 4; ++i)
	{
		const float Y = Ry + 128 * U + i * 74 * U;
		Txt(Stats[i].Name, Rx + 24 * U, Y, 18 * U, Fade(Dim, In), Left, false, false);
		Txt(FString::Printf(TEXT("%s %s"), *Num(Stats[i].V), Stats[i].Unit), Rx + Rw - 24 * U, Y - 8 * U, 28 * U, Fade(White, In), Right);
		NeonBar(Rx + 24 * U, Y + 32 * U, Rw - 48 * U, 10 * U, FMath::Clamp(Stats[i].V / Stats[i].Max, 0.f, 1.f) * FMath::Clamp(T / 0.9f, 0.f, 1.f), In);
	}
	Txt(TEXT("Hold W to rev the engine"), Rx + 24 * U, Ry + 440 * U + 14 * U, 18 * U, Fade(Dim, In), Left, false, false);

	// Bottom: go.
	const float Pulse = 0.5f + 0.5f * FMath::Sin(RealTime * 3.2f);
	const FVector2D Go(W / 2, H - 92 * U);
	Tile(Pill, Go, FVector2D(430 * U, 74 * U), Fade(Mix(Pink, Cyan, Pulse * 0.35f), 0.92f * In));
	Txt(TEXT("ENTER   ·   DRIVE"), Go.X, Go.Y, 38 * U, Fade(Night, In), Centre, true);
	Txt(TEXT("UP / DOWN choose     LEFT / RIGHT change     gamepad: D-pad and A"), W / 2, H - 40 * U, 18 * U, Fade(Dim, In), Centre, false, false);

	if (T < 0.6f) Rect(0, 0, W, H, Fade(Night, 0.f));
}

// ------------------------------------------------------------------------------------------------ score

void AOgHUD::DrawScore(AOgGameMode* GM)
{
	const float Dt = FMath::Min(GetWorld()->GetDeltaSeconds(), 0.05f);
	// The counter rolls up to the real score and kicks when a lump of points lands.
	if (GM->Score > LastScore + 60.f) ScorePunch = 1.f;
	LastScore = GM->Score;
	ShownScore = GM->Score < ShownScore ? GM->Score : FMath::Min(GM->Score, ShownScore + FMath::Max(40.f, (GM->Score - ShownScore) * 9.f) * Dt);
	ScorePunch = FMath::Max(0.f, ScorePunch - Dt * 4.5f);

	const float Mult = GM->Multiplier, Heat = FMath::Clamp((Mult - 1.f) / (AOgGameMode::MaxMultiplier - 1.f), 0.f, 1.f);
	const FLinearColor MultC = Mult >= 8.f ? Hot : Mult >= 3.f ? Mix(Gold, Hot, (Mult - 3.f) / 5.f) : Mult > 1.05f ? Mix(White, Gold, (Mult - 1.f) / 2.f) : Dim;

	Rect(W / 2 - 300 * U, 0, 600 * U, 4 * U, Fade(Mix(Pink, Cyan, 0.5f), 0.5f));
	Txt(Num(ShownScore), W / 2, 58 * U, (74 + 16 * ScorePunch) * U, White, Centre, true, true, ScorePunch > 0.05f ? 10 * U * ScorePunch : 0.f);

	// Multiplier, with its timer as a neon bar that runs down.
	const float Row = 118 * U;
	Txt(FString::Printf(TEXT("x%.1f"), Mult), W / 2 - 128 * U, Row, (40 + 10 * Heat) * U, MultC, Right, true, true, Mult >= 3.f ? 7 * U : 0.f);
	NeonBar(W / 2 - 112 * U, Row - 5 * U, 224 * U, 10 * U, FMath::Clamp(GM->ComboTime / AOgGameMode::ComboSeconds, 0.f, 1.f), GM->ComboTime > 0.f ? 1.f : 0.45f);
	if (GM->SpeedTier > 1.f) Txt(FString::Printf(TEXT("SPEED x%s"), GM->SpeedTier == 1.5f ? TEXT("1.5") : *FString::FromInt((int32)GM->SpeedTier)), W / 2 + 128 * U, Row, 30 * U, Cyan, Left, true, true, 5 * U);
	if (GM->Chain >= 2) Txt(FString::Printf(TEXT("CHAIN  %d"), GM->Chain), W / 2, Row + 30 * U, 22 * U, Pink, Centre, true);

	// Rank and progress to the next one (top left).
	const int32 R = GM->Rank, NR = AOgGameMode::NumRanks();
	Txt(TEXT("RANK"), 36 * U, 26 * U, 17 * U, Dim, Left, false, false);
	Txt(AOgGameMode::RankName(R), 36 * U, 46 * U, 32 * U, Gold, Left);
	if (R + 1 < NR)
	{
		const float A = AOgGameMode::RankScore(R), B = AOgGameMode::RankScore(R + 1);
		NeonBar(36 * U, 90 * U, 300 * U, 8 * U, FMath::Clamp((GM->Score - A) / (B - A), 0.f, 1.f));
		Txt(FString::Printf(TEXT("NEXT  %s  ·  %s"), AOgGameMode::RankName(R + 1), *Num(B)), 36 * U, 106 * U, 16 * U, Dim, Left, false, false);
	}

	// Run tallies (top right).
	Txt(FString::Printf(TEXT("BEST  %s"), *Num(FMath::Max(GM->Best, GM->Score))), W - 36 * U, 26 * U, 26 * U, GM->Score > GM->Best && GM->Best > 0.f ? Gold : Dim, Right);
	Txt(FString::Printf(TEXT("NEAR MISSES  %d"), GM->NearMisses), W - 36 * U, 62 * U, 19 * U, Dim, Right, false, false);
	Txt(FString::Printf(TEXT("OVERTAKES  %d"), GM->Overtakes), W - 36 * U, 86 * U, 19 * U, Dim, Right, false, false);
	Txt(FString::Printf(TEXT("%.1f KM  ·  TOP %.0f"), GM->RunKm, GM->TopKmh), W - 36 * U, 110 * U, 19 * U, Dim, Right, false, false);

	// Event feed: a short column on the left edge, clear of the road ahead. Newest at the top.
	float Y = 190 * U;
	for (int32 i = GM->Popups.Num() - 1; i >= 0; --i)
	{
		const FOgPopup& P = GM->Popups[i];
		const float In = 1.f - FMath::Exp(-P.Age * 14.f);
		const float A = FMath::Clamp((2.4f - P.Age) / 0.5f, 0.f, 1.f);
		Rect(36 * U, Y - 11 * U, 3 * U, 22 * U, Fade(P.Color, A));
		Txt(P.Text, (48 - 14 * (1.f - In)) * U, Y, 21 * U * FMath::Min(P.Size, 1.1f), Fade(P.Color, A * In), Left, true, true);
		Y += 30 * U;
	}

	// The big moments: one line under the score, up in the sky, never on the road.
	if (GM->Banner.Age < 2.2f && !GM->Banner.Text.IsEmpty())
	{
		const float Age = GM->Banner.Age, A = FMath::Clamp((2.2f - Age) / 0.4f, 0.f, 1.f);
		const float Punch = 1.f + 0.35f * FMath::Exp(-Age * 10.f);
		Txt(GM->Banner.Text, W / 2, 186 * U, 30 * U * Punch, Fade(GM->Banner.Color, A), Centre, true, true, 4 * U);
	}
}

void AOgHUD::DrawSummary(AOgGameMode* GM)
{
	// Last run, as a small card on the left edge: the drive carries on underneath it.
	if (GM->SummaryTime <= 0.f) return;
	const FOgRunSummary& S = GM->Summary;
	const float A = FMath::Clamp(GM->SummaryTime / 0.5f, 0.f, 1.f);
	const float X = 36 * U, Y = H * 0.40f, Pw = 330 * U, Ph = 150 * U;
	const FLinearColor EdgeC = S.bNewBest ? Gold : Hot;
	Rect(X, Y, Pw, Ph, Fade(Night, 0.72f * A));
	Rect(X, Y, 3 * U, Ph, Fade(EdgeC, A));
	Txt(S.bNewBest ? FString(TEXT("NEW BEST")) : S.Why, X + 18 * U, Y + 24 * U, 19 * U, Fade(EdgeC, A), Left, true);
	Txt(Num(S.Score), X + 18 * U, Y + 64 * U, 46 * U, Fade(White, A), Left, true);
	Txt(S.Rank, X + Pw - 16 * U, Y + 24 * U, 17 * U, Fade(Gold, A), Right, true);
	Txt(FString::Printf(TEXT("%d NEAR  ·  CHAIN %d  ·  x%.0f  ·  %.0f KM/H"), S.NearMisses, S.BestChain, S.BestMult, S.TopKmh), X + 18 * U, Y + 116 * U, 16 * U, Fade(Dim, A), Left, true, false);
}

// ------------------------------------------------------------------------------------------------ instruments

void AOgHUD::DrawGauges(const AOgCar* Car)
{
	const FOgTelemetry T = Car->Telemetry();
	const float Time = GetWorld()->GetTimeSeconds();
	// The instruments are drawn at three quarters of the layout scale and kept in the bottom right corner, so nothing
	// sits over the car or the road at any window shape.
	struct FScale { float& Ref; float Old; ~FScale() { Ref = Old; } } Restore{U, U};
	U *= 0.76f;
	const FVector2D C(W - 226 * U, H - 226 * U); const float R = 186 * U;
	auto Dir = [](float Deg) { const float A = FMath::DegreesToRadians(Deg); return FVector2D(FMath::Cos(A), FMath::Sin(A)); };
	const float A0 = 135.f, Sweep = 270.f, Top = FMath::CeilToFloat(T.MaxRpm / 1000.f) * 1000.f;
	const float Now = FMath::Clamp(T.Rpm / Top, 0.f, 1.f), RedAt = (T.MaxRpm - 500.f) / Top;
	const bool bFlash = T.Rpm / T.MaxRpm > 0.975f && FMath::Fmod(Time, 0.1f) < 0.05f;

	// Shift lights in an arc over the dial: green, amber, red, then all blue at the limiter.
	{
		const float F = T.Rpm / T.MaxRpm; const int32 N = 13;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bOn = F > 0.6f + 0.36f * i / N;
			const FLinearColor Col = F > 0.975f ? (bFlash ? Cyan : Faint) : !bOn ? Faint : i < 6 ? Lime : i < 10 ? Gold : Hot;
			Tile(Dot, C + Dir(270.f + (i - (N - 1) / 2.f) * 6.2f) * (R + 46 * U), FVector2D(15 * U, 15 * U), Col);
		}
	}

	// Dial: dark glass, a fine outer ring, 135 segments that fill with the revs.
	Tile(Dot, C, FVector2D(R * 2.f + 64 * U, R * 2.f + 64 * U), FLinearColor(0.01f, 0.012f, 0.025f, 0.62f));
	Tile(Ring, C, FVector2D(R * 2.f + 34 * U, R * 2.f + 34 * U), FLinearColor(1, 1, 1, 0.28f));
	const int32 Seg = 135;
	for (int32 i = 0; i < Seg; ++i)
	{
		const float F = (i + 0.5f) / Seg, Deg = A0 + Sweep * F;
		const bool bLit = F <= Now, bRed = F >= RedAt;
		const FLinearColor Col = bLit ? (bRed ? Hot : Now > RedAt - 0.1f ? Mix(White, Gold, (Now - (RedAt - 0.1f)) / 0.1f) : Mix(Cyan, White, F / FMath::Max(Now, 0.01f) * 0.6f + 0.4f)) : (bRed ? Fade(Hot, 0.4f) : Faint);
		Tile(Bar, C + Dir(Deg) * (R - 9 * U), FVector2D(5.2f * U, bLit ? 20 * U : 15 * U), bFlash && bLit ? Hot : Col, Deg + 90.f);
	}
	// Numbered every 1000 rpm.
	const int32 Marks = (int32)(Top / 1000.f);
	for (int32 k = 0; k <= Marks; ++k)
	{
		const float F = k * 1000.f / Top, Deg = A0 + Sweep * F;
		const FLinearColor Col = F >= RedAt ? Hot : White;
		Tile(Bar, C + Dir(Deg) * (R - 36 * U), FVector2D(5 * U, 22 * U), Col, Deg + 90.f);
		const FVector2D P = C + Dir(Deg) * (R - 68 * U);
		Txt(FString::FromInt(k), P.X, P.Y, 27 * U, F >= RedAt ? Hot : Fade(White, 0.85f), Centre, true);
	}
	// Needle, with its glow.
	{
		const float Deg = A0 + Sweep * Now, R0 = 74 * U, R1 = R - 24 * U;
		const FLinearColor Col = T.bLimiter ? Hot : Pink;
		Tile(Needle, C + Dir(Deg) * (R0 + R1) * 0.5f, FVector2D(30 * U, R1 - R0 + 16 * U), Fade(Col, 0.3f), Deg + 90.f);
		Tile(Needle, C + Dir(Deg) * (R0 + R1) * 0.5f, FVector2D(11 * U, R1 - R0), Mix(Col, White, 0.25f), Deg + 90.f);
	}
	// Gear and speed in the middle.
	Txt(T.Gear < 0 ? TEXT("R") : T.Gear == 0 ? TEXT("N") : FString::FromInt(T.Gear), C.X, C.Y - 44 * U, 104 * U, T.bLimiter ? Hot : White, Centre, true, true, T.bLimiter ? 10 * U : 0.f);
	Txt(FString::FromInt(FMath::RoundToInt(T.Kmh)), C.X, C.Y + 52 * U, 76 * U, White, Centre, true);
	Txt(TEXT("KM/H"), C.X, C.Y + 100 * U, 19 * U, Dim, Centre, true, false);

	// Pedals: throttle and brake, and boost on turbo cars.
	auto Pedal = [&](float X, float Frac, const FLinearColor& Col, const TCHAR* Label)
	{
		const float Hh = 168 * U, Y0 = C.Y + 78 * U; const int32 N = 21;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bOn = (i + 0.5f) / N <= Frac;
			Tile(Bar, FVector2D(X, Y0 - Hh * (i + 0.5f) / N), FVector2D(6 * U, 20 * U), bOn ? Col : Faint, 90.f);
		}
		Txt(Label, X, Y0 + 16 * U, 15 * U, Dim, Centre, true, false);
	};
	const float Px = C.X - R - 62 * U;
	Pedal(Px - (T.bTurbo ? 68 : 34) * U, T.Brake, Hot, TEXT("BRK"));
	Pedal(Px - (T.bTurbo ? 34 : 0) * U, T.Throttle, Lime, TEXT("THR"));
	if (T.bTurbo) Pedal(Px, T.Boost, Cyan, TEXT("BST"));

	// G-meter: where the car is being pushed (up = braking, right = turning left), with a short trail.
	const FVector2D Gc(Px - 150 * U, C.Y + 100 * U - 56 * U); const float Gr = 56 * U;
	Tile(Dot, Gc, FVector2D(Gr * 2.f + 26 * U, Gr * 2.f + 26 * U), FLinearColor(0.01f, 0.012f, 0.025f, 0.55f));
	Tile(Ring, Gc, FVector2D(Gr * 2.f, Gr * 2.f), FLinearColor(1, 1, 1, 0.3f));
	Tile(Ring, Gc, FVector2D(Gr, Gr), FLinearColor(1, 1, 1, 0.16f));
	Rect(Gc.X - Gr, Gc.Y - 0.5f * U, Gr * 2.f, FMath::Max(1.f, U), Faint); Rect(Gc.X - 0.5f * U, Gc.Y - Gr, FMath::Max(1.f, U), Gr * 2.f, Faint);
	const FVector2D GNow(FMath::Clamp(-T.Ay / 2.f, -1.f, 1.f), FMath::Clamp(T.Ax / 2.f, -1.f, 1.f));
	GTrail.Add(GNow); if (GTrail.Num() > 24) GTrail.RemoveAt(0);
	for (int32 i = 0; i < GTrail.Num(); ++i) Tile(Dot, Gc + GTrail[i] * Gr, FVector2D(7 * U, 7 * U), Fade(Gold, 0.5f * (i + 1.f) / GTrail.Num()));
	Tile(Dot, Gc + GNow * Gr, FVector2D(15 * U, 15 * U), Gold);
	Txt(FString::Printf(TEXT("%.1f G"), FMath::Sqrt(T.Ax * T.Ax + T.Ay * T.Ay)), Gc.X, Gc.Y + Gr + 24 * U, 19 * U, Dim, Centre, true);

	// Warning lamps.
	float Lx = C.X - 52 * U; const float Ly = C.Y + 134 * U;
	auto Lamp = [&](const TCHAR* Label, bool bLit, const FLinearColor& Col)
	{
		const float Wd = Measure(Label, 18 * U).X + 22 * U;
		Tile(Pill, FVector2D(Lx + Wd * 0.5f, Ly), FVector2D(Wd, 28 * U), bLit ? Fade(Col, 0.95f) : Faint);
		Txt(Label, Lx + Wd * 0.5f, Ly, 18 * U, bLit ? FLinearColor(0.02f, 0.02f, 0.04f) : Fade(White, 0.4f), Centre, true);
		Lx += Wd + 10 * U;
	};
	Lamp(TEXT("TC"), T.bTc, Gold); Lamp(TEXT("ABS"), T.bAbs, Gold);
}
