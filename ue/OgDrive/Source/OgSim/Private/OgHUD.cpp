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

void AOgHUD::Shade(const FVector2D& Pos, const FVector2D& Size, const FLinearColor& From, const FLinearColor& To, bool bAcross)
{
	// A rectangle whose colour runs from one edge to the opposite one (left to right, or top to bottom).
	if (GWhiteTexture != BatchTex || BatchAdd) { Flush(); BatchTex = GWhiteTexture; BatchAdd = false; }
	const FVector2D P0 = Pos, P1 = Pos + FVector2D(Size.X, 0), P2 = Pos + Size, P3 = Pos + FVector2D(0, Size.Y);
	const FLinearColor C0 = From, C1 = bAcross ? To : From, C2 = To, C3 = bAcross ? From : To;
	FCanvasUVTri A, B;
	A.V0_Pos = P0; A.V1_Pos = P1; A.V2_Pos = P2; A.V0_Color = C0; A.V1_Color = C1; A.V2_Color = C2;
	B.V0_Pos = P0; B.V1_Pos = P2; B.V2_Pos = P3; B.V0_Color = C0; B.V1_Color = C2; B.V2_Color = C3;
	A.V0_UV = A.V1_UV = A.V2_UV = B.V0_UV = B.V1_UV = B.V2_UV = FVector2D(0.5f, 0.5f);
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
	// Lay everything out inside the part of the picture that can actually be seen (see AOgGameMode::BottomInset).
	W = Canvas->ClipX; H = Canvas->ClipY - GM->BottomInset(); U = FMath::Min(H / 1080.f, W / 1700.f);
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
	if (Car->UsingPad())
	{
		Txt(TEXT("RT throttle     LT brake     LEFT STICK steer     A handbrake     Y camera     RIGHT STICK look"), 34 * U, H - 166 * U, 18 * U, Fade(White, 0.7f * HintA), Left, false, false);
		Txt(TEXT("D-PAD: up lights  ·  left traction  ·  down gearbox  ·  right day/night     VIEW reset     MENU garage"), 34 * U, H - 140 * U, 18 * U, Fade(White, 0.7f * HintA), Left, false, false);
	}
	else
	{
		Txt(TEXT("W/S throttle · brake     A/D steer     SPACE handbrake     C camera     1/2/3 look"), 34 * U, H - 166 * U, 18 * U, Fade(White, 0.7f * HintA), Left, false, false);
		Txt(TEXT("L lights     H horn     N day/night     R reset     TAB garage"), 34 * U, H - 140 * U, 18 * U, Fade(White, 0.7f * HintA), Left, false, false);
	}

	DrawSummary(GM);
	DrawDamage(Car);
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
	// The garage: the car has the screen. Settings are a slim column of type on the left, the car's name and numbers
	// sit along the bottom, and there are no boxes: only soft shading so the words read over any backdrop.
	const float T = GM->PhaseTime, In = FMath::Clamp(T / 0.6f, 0.f, 1.f), Ease = 1.f - FMath::Square(1.f - In);
	const float M = 64 * U;   // page margin
	// Soft shading from the left and bottom edges, drawn as one smooth-shaded quad each (no banding, no seams).
	Shade(FVector2D(0, 0), FVector2D(700 * U, H), Fade(Night, 0.8f * In), Fade(Night, 0.f), true);
	Shade(FVector2D(0, H - 380 * U), FVector2D(W, 380 * U), Fade(Night, 0.f), Fade(Night, 0.85f * In), false);
	Shade(FVector2D(0, 0), FVector2D(W, 190 * U), Fade(Night, 0.6f * In), Fade(Night, 0.f), false);

	if (Logo) Tile(Logo, FVector2D(M + 130 * U, 66 * U), FVector2D(260 * U, 260 * U * 640.f / 2048.f), FLinearColor(1, 1, 1, In));
	Txt(TEXT("BEST"), W - M, 36 * U, 17 * U, Fade(Dim, In), Right, false, false);
	Txt(Num(GM->Best), W - M, 58 * U, 34 * U, Fade(Gold, In), Right);
	Txt(FString::Printf(TEXT("LIFETIME  %s"), *Num(GM->Lifetime)), W - M, 100 * U, 17 * U, Fade(Dim, In), Right, false, false);

	if (GM->Cars.Num() == 0) { Txt(TEXT("NO CARS INSTALLED"), W / 2, H / 2, 60 * U, Hot, Centre, true); return; }
	const FOgCarInfo& Car = GM->Cars[GM->CarIdx];
	static const TCHAR* DensityName[3] = {TEXT("LIGHT"), TEXT("BUSY"), TEXT("RUSH HOUR")};
	static const TCHAR* Labels[9] = {TEXT("CAR"), TEXT("START"), TEXT("TIME"), TEXT("TRAFFIC"), TEXT("PAINT"), TEXT("GRAPHICS"), TEXT("RENDER SCALE"), TEXT("WEATHER"), TEXT("DAMAGE")};
	static const TCHAR* DamageName[3] = {TEXT("OFF"), TEXT("COSMETIC"), TEXT("REALISTIC")};
	static const int32 Order[9] = {0, 4, 1, 2, 7, 3, 8, 5, 6};   // on-screen order: car, paint, start, time, weather, traffic, damage, quality (the game is always full screen)
	const FString Values[9] = {Car.Name, GM->Spawns[GM->SpawnIdx].Name, GM->bNightSel ? TEXT("NIGHT") : TEXT("DAY"), DensityName[FMath::Clamp(GM->Density, 0, 2)], GM->PaintName(), FString(GM->GraphicsIdx == 1 ? TEXT("TURBO  ·  full lighting") : TEXT("STANDARD  ·  laptop")), GM->QualityLabel(), AOgEnvironment::WeatherName((EOgWeather)GM->WeatherIdx), DamageName[FMath::Clamp(GM->DamageIdx, 0, 2)]};

	// Settings column.
	const float X0 = M - (1.f - Ease) * 40 * U, Y0 = 150 * U, RowH = 60 * U, ColW = 500 * U;
	for (int32 Slot = 0; Slot < 9; ++Slot)
	{
		const int32 r = Order[Slot];
		const bool bSel = r == GM->MenuRow;
		const float Y = Y0 + Slot * RowH + (Slot >= 7 ? 18 * U : 0.f);   // display settings sit a little apart from the drive settings
		const float A = In * (bSel ? 1.f : 0.62f);
		Txt(Labels[r], X0, Y + 3 * U, 17 * U, Fade(bSel ? Cyan : White, bSel ? In : 0.5f * In), Left, false, false);
		float Sz = (bSel ? 30 : 26) * U; const float Need = Measure(Values[r], Sz).X, Room = ColW - 70 * U; if (Need > Room) Sz *= Room / Need;
		Txt(Values[r], X0, Y + 40 * U, Sz, Fade(White, A), Left, true);
		if (r == 4)
		{
			// Paint: the whole palette as dots, the chosen one ringed.
			const int32 N = GM->NumPaints();
			for (int32 i = 0; i < N; ++i)
			{
				const FVector2D P(X0 + ColW - (N - i) * 24 * U, Y + 14 * U);
				FLinearColor C = GM->PaintAt(i); C = FLinearColor(FMath::Sqrt(C.R), FMath::Sqrt(C.G), FMath::Sqrt(C.B), In * (bSel ? 1.f : 0.6f));
				Tile(Dot, P, FVector2D(15 * U, 15 * U), C);
				if (i == GM->PaintIdx) Tile(Ring, P, FVector2D(26 * U, 26 * U), Fade(White, In));
			}
		}
		if (bSel)
		{
			const float Pulse = 0.7f + 0.3f * FMath::Sin(RealTime * 5.f);
			Txt(TEXT("<"), X0 + ColW - 46 * U, Y + 40 * U, 30 * U, Fade(Cyan, Pulse * In), Centre, true);
			Txt(TEXT(">"), X0 + ColW - 14 * U, Y + 40 * U, 30 * U, Fade(Cyan, Pulse * In), Centre, true);
			// A hairline in the brand colours under the chosen row.
			for (int32 k = 0; k < 24; ++k) Rect(X0 + ColW * k / 24.f, Y + RowH - 4 * U, ColW / 24.f, 2 * U, Fade(Mix(Pink, Cyan, k / 23.f), In * (0.35f + 0.65f * Pulse)));
		}
		else Rect(X0, Y + RowH - 3 * U, ColW, FMath::Max(1.f, U), Fade(White, 0.08f * In));
	}

	// The car, large, along the bottom; its numbers to the right of the name.
	const float By = H - 150 * U;
	Txt(FString::Printf(TEXT("%02d / %02d"), GM->CarIdx + 1, GM->Cars.Num()), M, By - 92 * U, 17 * U, Fade(Cyan, In), Left, false, true);
	{
		float Sz = 70 * U; const float Need = Measure(Car.Name, Sz).X, Room = W * 0.5f - M; if (Need > Room) Sz *= Room / Need;
		Txt(Car.Name, M, By - 30 * U, Sz, Fade(White, In), Left, true);
	}
	Txt(FString::Printf(TEXT("%d-SPEED   ·   %s   ·   %s"), Car.Gears, Car.bTurbo ? TEXT("TURBOCHARGED") : TEXT("NATURALLY ASPIRATED"), Car.bAwd ? TEXT("ALL-WHEEL DRIVE") : TEXT("REAR-WHEEL DRIVE")), M, By + 22 * U, 18 * U, Fade(Dim, In), Left, false, false);
	struct FStat { const TCHAR* Name; float V, Max; const TCHAR* Unit; };
	const FStat Stats[4] = {{TEXT("POWER"), Car.Hp, 900.f, TEXT("HP")}, {TEXT("TORQUE"), Car.Nm, 1000.f, TEXT("NM")}, {TEXT("WEIGHT"), Car.Kg, 2300.f, TEXT("KG")}, {TEXT("TOP SPEED"), Car.TopKmh, 380.f, TEXT("KM/H")}};
	const float Sw = 170 * U, Sx = W - M - 4 * Sw + 20 * U;
	for (int32 i = 0; i < 4; ++i)
	{
		const float X = Sx + i * Sw;
		Txt(Stats[i].Name, X, By - 90 * U, 17 * U, Fade(Dim, In), Left, false, false);
		Txt(Num(Stats[i].V), X, By - 40 * U, 44 * U, Fade(White, In), Left, true);
		Txt(Stats[i].Unit, X + Measure(Num(Stats[i].V), 44 * U).X + 8 * U, By - 30 * U, 17 * U, Fade(Dim, In), Left, true, false);
		const float F = FMath::Clamp(Stats[i].V / Stats[i].Max, 0.f, 1.f) * FMath::Clamp(T / 0.9f, 0.f, 1.f), Bw = Sw - 40 * U;
		Rect(X, By - 4 * U, Bw, 3 * U, Fade(White, 0.14f * In));
		for (int32 k = 0; k < 16; ++k) if ((k + 0.5f) / 16.f <= F) Rect(X + Bw * k / 16.f, By - 4 * U, Bw / 16.f, 3 * U, Fade(Mix(Pink, Cyan, k / 15.f), In));
	}

	// Go.
	const bool bPad = GM->bMenuPad;
	const float Pulse = 0.5f + 0.5f * FMath::Sin(RealTime * 3.2f);
	const FVector2D Go(W - M - 150 * U, H - 62 * U);
	Tile(Pill, Go, FVector2D(300 * U, 58 * U), Fade(Mix(Pink, Cyan, 0.15f + Pulse * 0.3f), 0.95f * In));
	Txt(bPad ? TEXT("A   DRIVE") : TEXT("ENTER   DRIVE"), Go.X, Go.Y, 28 * U, Fade(Night, In), Centre, true);
	Txt(bPad ? TEXT("STICK / D-PAD  select and change        RT  rev the engine") : TEXT("UP / DOWN  select        LEFT / RIGHT  change        W  rev the engine"), M, H - 62 * U, 18 * U, Fade(Dim, In), Left, true, false);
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

void AOgHUD::DrawDamage(const AOgCar* Car)
{
	// What is wrong with the car: a plan view with each wheel and each end coloured by its state, and the worst
	// faults in words. Only shown once something is damaged.
	const FOgDamage& D = Car->Damage();
	if (!D.Any()) return;
	const float X = 40 * U, Y = H - 440 * U, Bw = 62 * U, Bh = 128 * U;
	auto State = [](float Bad) { return Bad < 0.08f ? Lime : Bad < 0.5f ? Mix(Gold, Hot, (Bad - 0.08f) / 0.42f) : Hot; };
	float Front = 0.f, Rear = 0.f, Side = 0.f;
	for (const FOgDent& Dn : D.Dents) { const float K = Dn.Depth / 22.f; if (Dn.Pos.X > 90.f) Front = FMath::Max(Front, K); else if (Dn.Pos.X < -90.f) Rear = FMath::Max(Rear, K); else Side = FMath::Max(Side, K); }
	Rect(X - 14 * U, Y - 16 * U, 300 * U, Bh + 70 * U, Fade(Night, 0.5f));
	Rect(X, Y, Bw, Bh, Fade(State(Side), 0.22f));
	Rect(X, Y, Bw, 16 * U, Fade(State(Front), 0.9f));                      // nose
	Rect(X, Y + Bh - 16 * U, Bw, 16 * U, Fade(State(Rear), 0.9f));         // tail
	for (int32 i = 0; i < 4; ++i)
	{
		const float Bad = FMath::Max(FMath::Max(1.f - D.Tyre[i], D.Bent[i]), FMath::Max(FMath::Abs(D.Toe[i]) / 0.03f, D.Susp[i]));
		const float Wx = X + (i % 2 == 0 ? -12 * U : Bw + 2 * U), Wy = Y + (i < 2 ? 18 * U : Bh - 44 * U);
		Rect(Wx, Wy, 10 * U, 26 * U, D.Tyre[i] < 0.25f && FMath::Fmod(RealTime, 0.6f) < 0.3f ? Fade(Hot, 0.35f) : State(Bad));
	}
	float Ty = Y + 2 * U; const float Tx = X + Bw + 34 * U;
	auto Line = [&](const FString& S, const FLinearColor& C) { Txt(S, Tx, Ty, 18 * U, C, Left, false, true); Ty += 24 * U; };
	static const TCHAR* Cn[4] = {TEXT("FL"), TEXT("FR"), TEXT("RL"), TEXT("RR")};
	for (int32 i = 0; i < 4; ++i) if (D.Tyre[i] < 0.9f) Line(FString::Printf(TEXT("TYRE %s  %d%%"), Cn[i], FMath::RoundToInt(D.Tyre[i] * 100.f)), D.Tyre[i] < 0.3f ? Hot : Gold);
	if (D.Engine < 0.99f) Line(FString::Printf(TEXT("ENGINE  %d%%"), FMath::RoundToInt(D.Engine * 100.f)), State(1.f - D.Engine));
	if (D.Coolant < 0.99f || D.TempC > 100.f) Line(FString::Printf(TEXT("COOLANT %d%%  ·  %d C"), FMath::RoundToInt(D.Coolant * 100.f), FMath::RoundToInt(D.TempC)), D.TempC > 112.f ? Hot : Gold);
	float ToeMax = 0.f; for (int32 i = 0; i < 4; ++i) ToeMax = FMath::Max(ToeMax, FMath::Abs(D.Toe[i]));
	if (ToeMax > 0.003f) Line(FString::Printf(TEXT("ALIGNMENT  %.1f DEG OUT"), FMath::RadiansToDegrees(ToeMax)), State(ToeMax / 0.03f));
	if (D.Body > 0.02f) Line(FString::Printf(TEXT("DRAG  +%d%%"), FMath::RoundToInt(D.Body * 100.f)), Gold);
	Txt(TEXT("R  REPAIR AND RESET"), X - 2 * U, Y + Bh + 22 * U, 15 * U, Dim, Left, false, false);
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
