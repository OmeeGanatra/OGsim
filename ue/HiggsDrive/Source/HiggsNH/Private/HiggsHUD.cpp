#include "HiggsHUD.h"
#include "HiggsGameMode.h"
#include "HiggsCar.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "CanvasItem.h"

void AHiggsHUD::Text(const FString& S, float X, float Y, float Scale, const FLinearColor& C, bool bCentre, bool bRight)
{
	UFont* F = GEngine->GetLargeFont();
	float W, H;
	Canvas->StrLen(F, S, W, H);
	W *= Scale;
	if (bCentre) X -= W / 2;
	if (bRight) X -= W;
	FCanvasTextItem Shadow(FVector2D(X + 2, Y + 2), FText::FromString(S), F, FLinearColor(0, 0, 0, 0.6f * C.A));
	Shadow.Scale = FVector2D(Scale, Scale);
	Canvas->DrawItem(Shadow);
	FCanvasTextItem T(FVector2D(X, Y), FText::FromString(S), F, C);
	T.Scale = FVector2D(Scale, Scale);
	Canvas->DrawItem(T);
}

void AHiggsHUD::DrawHUD()
{
	Super::DrawHUD();
	const AHiggsGameMode* GM = GetWorld()->GetAuthGameMode<AHiggsGameMode>();
	if (!GM || !GM->Car()) return;
	const AHiggsCar* Car = GM->Car();
	const float W = Canvas->ClipX, H = Canvas->ClipY, U = H / 1080.f;
	const FLinearColor White(1, 1, 1), Dim(1, 1, 1, 0.55f), Amber(1.f, 0.78f, 0.2f);

	// Score + multiplier (top centre).
	Text(FString::Printf(TEXT("%s"), *FText::AsNumber(FMath::FloorToInt(GM->Score)).ToString()), W / 2, 28 * U, 3.2f * U, White, true);
	const FLinearColor MultC = GM->Multiplier > 4.f ? FLinearColor(1.f, 0.3f, 0.35f) : GM->Multiplier > 1.5f ? Amber : Dim;
	Text(FString::Printf(TEXT("x%.1f"), GM->Multiplier), W / 2, 98 * U, 1.8f * U, MultC, true);
	if (GM->ComboTime > 0.f)
	{
		const float Frac = FMath::Clamp(GM->ComboTime / 6.f, 0.f, 1.f);
		FCanvasTileItem Bar(FVector2D(W / 2 - 110 * U, 136 * U), FVector2D(220 * U * Frac, 4 * U), Amber);
		Bar.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Bar);
	}
	Text(FString::Printf(TEXT("BEST  %s"), *FText::AsNumber(FMath::FloorToInt(GM->Best)).ToString()), W - 32 * U, 28 * U, 1.1f * U, Dim, false, true);
	Text(FString::Printf(TEXT("NEAR MISSES  %d"), GM->NearMisses), W - 32 * U, 56 * U, 1.1f * U, Dim, false, true);

	// Popups rise and fade.
	float Y = 170 * U;
	for (const FHiggsPopup& P : GM->Popups)
	{
		FLinearColor C = P.Color; C.A = FMath::Clamp(2.2f - P.Age, 0.f, 1.f);
		Text(P.Text, W / 2, Y - P.Age * 30 * U, 1.5f * U, C, true);
		Y += 40 * U;
	}

	if (GM->CrashBanner > 0.f)
	{
		FLinearColor C(1.f, 0.2f, 0.2f, FMath::Clamp(GM->CrashBanner, 0.f, 1.f));
		Text(GM->LastCrashBy, W / 2, H * 0.36f, 3.f * U, C, true);
		Text(TEXT("RUN OVER"), W / 2, H * 0.36f + 80 * U, 1.6f * U, FLinearColor(1, 1, 1, C.A), true);
	}

	const FHiggsTelemetry T = Car->Telemetry();
	const FLinearColor Red(1.f, 0.16f, 0.14f), Green(0.25f, 0.95f, 0.45f), Cyan(0.3f, 0.85f, 1.f), Faint(1, 1, 1, 0.18f);

	// Shift lights (top centre): fill from 60 % of the rev range, all flash blue at the limiter.
	{
		const float F = T.Rpm / T.MaxRpm; const int32 N = 12;
		const bool bFlash = F > 0.975f && FMath::Fmod(GetWorld()->GetTimeSeconds(), 0.12f) < 0.06f;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bOn = F > 0.6f + 0.36f * i / N;
			const FLinearColor C = F > 0.975f ? (bFlash ? Cyan : Faint) : !bOn ? Faint : i < 5 ? Green : i < 9 ? Amber : Red;
			FCanvasTileItem Led(FVector2D(W / 2 + (i - N / 2.f) * 26 * U, 150 * U), FVector2D(20 * U, 9 * U), C);
			Led.BlendMode = SE_BLEND_Translucent; Canvas->DrawItem(Led);
		}
	}

	// Tachometer (bottom right): 260-degree sweep, numbered every 1000 rpm, red zone, needle; gear and speed inside.
	// In the cockpit the car's own dashboard does this job, so the dial stays out of the way.
	if (!Car->IsCockpit())
	{
		const FVector2D C(W - 215 * U, H - 215 * U); const float R = 165 * U;
		const float A0 = 140.f, Sweep = 260.f, Top = FMath::CeilToFloat(T.MaxRpm / 1000.f) * 1000.f;
		auto Pt = [&](float Frac, float Rad) { const float A = FMath::DegreesToRadians(A0 + Sweep * Frac); return C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rad; };
		const int32 Seg = 78; const float Now = FMath::Clamp(T.Rpm / Top, 0.f, 1.f), RedAt = (T.MaxRpm - 500.f) / Top;
		for (int32 i = 0; i < Seg; ++i)
		{
			const float F0 = (float)i / Seg, F1 = (i + 1.f) / Seg;
			const FVector2D P0 = Pt(F0, R), P1 = Pt(F1, R);
			DrawLine(P0.X, P0.Y, P1.X, P1.Y, F0 >= RedAt ? Red : Faint, 3.f * U);
			if (F1 <= Now) { const FVector2D Q0 = Pt(F0, R - 9 * U), Q1 = Pt(F1, R - 9 * U); DrawLine(Q0.X, Q0.Y, Q1.X, Q1.Y, F0 >= RedAt ? Red : Now > RedAt - 0.08f ? Amber : White, 9.f * U); }
		}
		for (int32 k = 0; k <= (int32)(Top / 1000.f); ++k)
		{
			const float F = k * 1000.f / Top;
			const FVector2D P0 = Pt(F, R + 2 * U), P1 = Pt(F, R - 20 * U), PL = Pt(F, R - 40 * U);
			DrawLine(P0.X, P0.Y, P1.X, P1.Y, F >= RedAt ? Red : White, 2.5f * U);
			Text(FString::FromInt(k), PL.X, PL.Y - 12 * U, 1.05f * U, F >= RedAt ? Red : Dim, true);
		}
		const FVector2D N0 = Pt(Now, 58 * U), N1 = Pt(Now, R - 4 * U);
		DrawLine(N0.X, N0.Y, N1.X, N1.Y, T.bLimiter ? Red : Amber, 4.f * U);
		Text(T.Gear < 0 ? TEXT("R") : T.Gear == 0 ? TEXT("N") : FString::FromInt(T.Gear), C.X, C.Y - 78 * U, 4.6f * U, T.bLimiter ? Red : White, true);
		Text(FString::FromInt(FMath::RoundToInt(T.Kmh)), C.X, C.Y + 22 * U, 3.0f * U, White, true);
		Text(TEXT("KM/H"), C.X, C.Y + 84 * U, 0.9f * U, Dim, true);
		Text(TEXT("x1000 RPM"), C.X, C.Y + 112 * U, 0.75f * U, Dim, true);

		// Pedals: throttle and brake bars to the left of the dial; boost under them on turbo cars.
		auto Bar = [&](float X, float Frac, const FLinearColor& Col, const TCHAR* Label)
		{
			const float Hh = 150 * U, Y0 = C.Y + 70 * U;
			FCanvasTileItem B0(FVector2D(X, Y0 - Hh), FVector2D(14 * U, Hh), Faint); B0.BlendMode = SE_BLEND_Translucent; Canvas->DrawItem(B0);
			FCanvasTileItem B1(FVector2D(X, Y0 - Hh * FMath::Clamp(Frac, 0.f, 1.f)), FVector2D(14 * U, Hh * FMath::Clamp(Frac, 0.f, 1.f)), Col); Canvas->DrawItem(B1);
			Text(Label, X + 7 * U, Y0 + 6 * U, 0.75f * U, Dim, true);
		};
		Bar(C.X - R - 96 * U, T.Brake, Red, TEXT("BRK"));
		Bar(C.X - R - 66 * U, T.Throttle, Green, TEXT("THR"));
		if (T.bTurbo) Bar(C.X - R - 36 * U, T.Boost, Cyan, TEXT("BST"));

		// G-meter: where the car is being pushed (up = braking, right = turning left).
		const FVector2D Gc(C.X - R - 190 * U, C.Y + 0 * U); const float Gr = 62 * U;
		for (int32 i = 0; i < 40; ++i)
		{
			const float A1 = 2 * PI * i / 40, A2 = 2 * PI * (i + 1) / 40;
			DrawLine(Gc.X + FMath::Cos(A1) * Gr, Gc.Y + FMath::Sin(A1) * Gr, Gc.X + FMath::Cos(A2) * Gr, Gc.Y + FMath::Sin(A2) * Gr, Faint, 2.f * U);
			DrawLine(Gc.X + FMath::Cos(A1) * Gr * 0.5f, Gc.Y + FMath::Sin(A1) * Gr * 0.5f, Gc.X + FMath::Cos(A2) * Gr * 0.5f, Gc.Y + FMath::Sin(A2) * Gr * 0.5f, Faint, 1.f * U);
		}
		DrawLine(Gc.X - Gr, Gc.Y, Gc.X + Gr, Gc.Y, Faint, 1.f * U); DrawLine(Gc.X, Gc.Y - Gr, Gc.X, Gc.Y + Gr, Faint, 1.f * U);
		const FVector2D Dot = Gc + FVector2D(FMath::Clamp(-T.Ay / 2.f, -1.f, 1.f), FMath::Clamp(T.Ax / 2.f, -1.f, 1.f)) * Gr;
		FCanvasTileItem D(Dot - FVector2D(6 * U, 6 * U), FVector2D(12 * U, 12 * U), Amber); Canvas->DrawItem(D);
		Text(FString::Printf(TEXT("%.1f G"), FMath::Sqrt(T.Ax * T.Ax + T.Ay * T.Ay)), Gc.X, Gc.Y + Gr + 8 * U, 0.9f * U, Dim, true);

		// Warning lamps.
		float Lx = C.X - R - 250 * U; const float Ly = H - 62 * U;
		auto Lamp = [&](const TCHAR* Label, bool bLit, const FLinearColor& Col) { Text(Label, Lx, Ly, 0.95f * U, bLit ? Col : Faint); Lx += 78 * U; };
		Lamp(TEXT("TC"), T.bTc, Amber); Lamp(TEXT("ABS"), T.bAbs, Amber); Lamp(TEXT("LIGHTS"), T.bLights, Cyan); Lx += 30 * U; Lamp(TEXT("HANDBRAKE"), T.bHand, Red);
	}

	// Bottom left: car + controls.
	Text(Car->DisplayName(), 32 * U, H - 152 * U, 1.1f * U, White);
	Text(Car->AidsLine(), 32 * U, H - 120 * U, 0.85f * U, Dim);
	Text(FString::Printf(TEXT("%s CAM · C camera · 1/2/3 look left/behind/right · L lights · H horn · N day/night"), *Car->CameraName().ToString()), 32 * U, H - 92 * U, 0.85f * U, Dim);
	Text(TEXT("W/S throttle and brake · A/D steer · Space handbrake · R reset"), 32 * U, H - 64 * U, 0.85f * U, Dim);
}
