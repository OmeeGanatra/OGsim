#include "OgEnvironment.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/SpotLightComponent.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialInterface.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Sound/SoundWave.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

// ------------------------------------------------------------------------------------------------ environment

AOgEnvironment::AOgEnvironment()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	PrimaryActorTick.bCanEverTick = true;

	// Lightning: a second, shadowless directional light that is only ever on for a few frames.
	Bolt = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Lightning"));
	Bolt->SetupAttachment(RootComponent);
	Bolt->SetMobility(EComponentMobility::Movable);
	Bolt->SetCastShadows(false);
	Bolt->SetLightColor(FLinearColor(0.75f, 0.82f, 1.f));
	Bolt->SetIntensity(0.f);

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunMoon"));
	Sun->SetupAttachment(RootComponent);
	Sun->SetAtmosphereSunLight(true);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetDynamicShadowDistanceMovableLight(25000.f);
	Sun->DynamicShadowCascades = 4;
	Sun->ContactShadowLength = 0.05f;   // small gaps (under bumpers, wheel arches) still get a shadow

	Sky = CreateDefaultSubobject<USkyLightComponent>(TEXT("Sky"));
	Sky->SetupAttachment(RootComponent);
	Sky->SetMobility(EComponentMobility::Movable);
	Sky->bRealTimeCapture = true;

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(RootComponent);

	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Fog->SetupAttachment(RootComponent);
	Fog->SetFogDensity(0.012f);
	Fog->SetFogHeightFalloff(0.06f);
	Fog->SetVolumetricFog(false);

	Clouds = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("Clouds"));
	Clouds->SetupAttachment(RootComponent);
	Clouds->SetLayerBottomAltitude(1.6f);     // km: Mumbai's low monsoon-season cloud deck
	Clouds->SetLayerHeight(4.f);
	Clouds->SetViewSampleCountScale(0.6f);    // M1 Pro budget
	Clouds->SetReflectionViewSampleCountScale(0.3f);
	Clouds->SetShadowViewSampleCountScale(0.4f);
	if (UMaterialInterface* CM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
		Clouds->SetMaterial(CM);

	Post = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Post"));
	Post->SetupAttachment(RootComponent);
	Post->bUnbound = true;
	FPostProcessSettings& S = Post->Settings;
	const bool bHigh = FParse::Param(FCommandLine::Get(), TEXT("OgHigh"));
	S.bOverride_AutoExposureMinBrightness = S.bOverride_AutoExposureMaxBrightness = true;
	S.AutoExposureMinBrightness = 1.f;    // EV100: keep night dark instead of auto-brightening it to day
	S.AutoExposureMaxBrightness = 13.f;
	S.bOverride_AutoExposureSpeedUp = S.bOverride_AutoExposureSpeedDown = true;
	S.AutoExposureSpeedUp = 2.f; S.AutoExposureSpeedDown = 1.f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.55f;
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = 0.2f;
	S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.22f;
	S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.1f;
	S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.15f;
	S.bOverride_DynamicGlobalIlluminationMethod = true; S.DynamicGlobalIlluminationMethod = bHigh ? EDynamicGlobalIlluminationMethod::Lumen : EDynamicGlobalIlluminationMethod::None;
	S.bOverride_LumenSceneLightingQuality = true; S.LumenSceneLightingQuality = 1.0f;
	S.bOverride_LumenReflectionQuality = true; S.LumenReflectionQuality = 1.0f;
	S.bOverride_LumenFinalGatherQuality = true; S.LumenFinalGatherQuality = 1.0f;
	// Grade: slightly warm highlights, cool shadows, a touch of contrast; local exposure keeps headlights + dark streets readable.
	S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.08f, 1.08f, 1.08f, 1.f);
	S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.06f, 1.05f, 1.02f, 1.f);
	S.bOverride_ColorGain = true; S.ColorGain = FVector4(1.02f, 1.0f, 0.97f, 1.f);
	S.bOverride_ColorGainShadows = true; S.ColorGainShadows = FVector4(0.96f, 0.99f, 1.05f, 1.f);
	S.bOverride_LocalExposureHighlightContrastScale = true; S.LocalExposureHighlightContrastScale = 1.0f;
	S.bOverride_LocalExposureShadowContrastScale = true; S.LocalExposureShadowContrastScale = 0.9f;
	S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.0f;
	S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.7f;
	S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 120.f;
	S.bOverride_AmbientOcclusionPower = true; S.AmbientOcclusionPower = 2.4f;
	// Filmic response: a toe that keeps blacks black, a gentle shoulder so the sky and headlights roll off instead of clipping.
	S.bOverride_FilmSlope = true; S.FilmSlope = 0.9f;
	S.bOverride_FilmToe = true; S.FilmToe = 0.6f;
	S.bOverride_FilmShoulder = true; S.FilmShoulder = 0.24f;
	S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.35f;
	S.bOverride_Sharpen = true; S.Sharpen = 0.6f;
	S.bOverride_ReflectionMethod = true; S.ReflectionMethod = bHigh ? EReflectionMethod::Lumen : EReflectionMethod::ScreenSpace;

}

void AOgEnvironment::SetNight(float N)
{
	NightNow = N;
	ApplyLook();
}

// Everything the time of day and the weather decide together: sun, sky fill, haze, the cloud sheet, the wet and snow
// state of the materials. Called whenever either changes (every frame while the weather is moving).
void AOgEnvironment::ApplyLook()
{
	const float N = NightNow, Day = 1.f - N;
	FLook L = Look;
	L.Haze = 1.f + (Look.Haze - 1.f) * FMath::Lerp(1.f, 0.3f, N);   // at night thick air would glow like a veil under the street lamps
	const float Flash = State.Flash;
	// Day is late afternoon: a lower, warmer sun gives the cars and the deck long shadows and shape; the sky fill is
	// kept down so shaded sides are properly darker than lit ones. Cloud takes the direct light away and gives a
	// flatter, greyer fill back; a storm takes most of both.
	Sun->SetWorldRotation(FRotator(FMath::Lerp(-36.f, -28.f, N), FMath::Lerp(128.f, 210.f, N), 0));
	Sun->SetIntensity(FMath::Lerp(0.35f, 10.f, Day) * L.Sun);
	const FLinearColor SunCol = FMath::Lerp(FLinearColor(1.f, 0.93f, 0.82f), FLinearColor(0.55f, 0.65f, 1.f), N);
	Sun->SetLightColor(FMath::Lerp(SunCol, FLinearColor(0.9f, 0.92f, 0.95f), L.Grey * 0.7f));
	Sky->SetIntensity(FMath::Lerp(1.75f, 0.6f, N) * L.Fill + Flash * 2.5f);
	Sky->SetLightColor(FMath::Lerp(FLinearColor::White, FLinearColor(0.78f, 0.82f, 0.9f), L.Grey));
	// Sea haze by day, sodium city glow by night; weather thickens it and drains its colour.
	const FLinearColor HazeDay = FMath::Lerp(FLinearColor(0.56f, 0.66f, 0.80f), FLinearColor(0.50f, 0.53f, 0.57f) * FMath::Lerp(1.f, 0.55f, L.Dark), L.Grey);
	const FLinearColor HazeNight = FMath::Lerp(FLinearColor(0.06f, 0.04f, 0.035f), FLinearColor(0.045f, 0.04f, 0.04f), L.Grey);
	const FLinearColor Haze = FMath::Lerp(HazeDay, HazeNight, N) + FLinearColor(0.5f, 0.55f, 0.7f) * Flash * 0.6f;
	Fog->SetFogInscatteringColor(Haze);
	Fog->SetFogDensity(FMath::Lerp(0.0032f, 0.012f, N) * L.Haze);
	Fog->SetFogHeightFalloff(FMath::Lerp(0.035f, 0.12f, N) / FMath::Lerp(1.f, 2.2f, FMath::Clamp((L.Haze - 1.f) / 4.f, 0.f, 1.f)));   // bad weather fills the air higher up too
	Fog->SetStartDistance(FMath::Lerp(4000.f, 0.f, FMath::Max(N, FMath::Clamp(L.Haze - 1.f, 0.f, 1.f))));
	Fog->SetFogMaxOpacity(FMath::Lerp(FMath::Lerp(0.7f, 1.f, N), 1.f, FMath::Clamp(L.Haze - 1.f, 0.f, 1.f)));
	Fog->SetDirectionalInscatteringColor(FLinearColor(1.f, 0.82f, 0.6f) * Day * L.Sun);
	Fog->SetDirectionalInscatteringExponent(10.f);
	Fog->SetDirectionalInscatteringStartDistance(6000.f);
	// Flat light under cloud: less contrast and colour in the picture itself.
	FPostProcessSettings& S = Post->Settings;
	const float Sat = FMath::Lerp(1.f, 0.8f, L.Grey);
	S.ColorSaturation = FVector4(1.06f * Sat, 1.05f * Sat, 1.02f * Sat, 1.f);
	S.ColorContrast = FVector4(FMath::Lerp(1.08f, 1.0f, L.Grey), FMath::Lerp(1.08f, 1.0f, L.Grey), FMath::Lerp(1.08f, 1.0f, L.Grey), 1.f);

	// Loaded on first use, not in the constructor, so the class defaults do not pin the asset.
	if (!Mpc) Mpc = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Og/Materials/MPC_Og.MPC_Og"));
	if (Mpc)
	{
		UKismetMaterialLibrary::SetScalarParameterValue(this, Mpc, TEXT("Night"), N);
		UKismetMaterialLibrary::SetScalarParameterValue(this, Mpc, TEXT("Wet"), State.Wet);
		UKismetMaterialLibrary::SetScalarParameterValue(this, Mpc, TEXT("Snow"), State.Snow);
	}
	if (CloudMid)
	{
		// Cloud colours follow the light that is left: sunlit tops and grey bases by day, a faint sodium-lit base at night.
		const FLinearColor LitDay = FMath::Lerp(FLinearColor(1.25f, 1.2f, 1.12f), FLinearColor(0.62f, 0.64f, 0.68f), L.Grey) * FMath::Lerp(1.f, 0.5f, L.Dark);
		const FLinearColor ShadeDay = FMath::Lerp(FLinearColor(0.55f, 0.58f, 0.66f), FLinearColor(0.30f, 0.31f, 0.34f), L.Grey) * FMath::Lerp(1.f, 0.42f, L.Dark);
		const FLinearColor LitNight(0.030f, 0.026f, 0.026f), ShadeNight(0.016f, 0.013f, 0.013f);
		CloudMid->SetScalarParameterValue(TEXT("Cover"), L.Cloud);
		CloudMid->SetVectorParameterValue(TEXT("Lit"), FMath::Lerp(LitDay, LitNight, N));
		CloudMid->SetVectorParameterValue(TEXT("Shade"), FMath::Lerp(ShadeDay, ShadeNight, N));
		CloudMid->SetVectorParameterValue(TEXT("Glow"), FLinearColor(0.7f, 0.78f, 1.f) * Flash * 2.2f);
		CloudMid->SetVectorParameterValue(TEXT("Haze"), Haze * FMath::Lerp(FMath::Lerp(1.6f, 1.15f, L.Grey), 1.f, N));
		CloudMid->SetVectorParameterValue(TEXT("Scroll"), FLinearColor(CloudScroll.X, CloudScroll.Y, 0.f, 0.f));
	}
}

void AOgEnvironment::UpdateLampPool(const TArray<FTransform>& Heads, float N)
{
	while (LampPool.Num() < 28)
	{
		auto* L = NewObject<USpotLightComponent>(this);
		L->SetupAttachment(RootComponent);
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetAttenuationRadius(3200.f);
		L->SetInnerConeAngle(35.f);
		L->SetOuterConeAngle(68.f);
		L->SetLightColor(FLinearColor(1.f, 0.82f, 0.6f));   // warm LED, a little sodium
		L->SetCastShadows(false);
		L->RegisterComponent();
		LampPool.Add(L);
	}
	for (int32 i = 0; i < LampPool.Num(); ++i)
	{
		const bool bOn = i < Heads.Num() && N > 0.05f;
		LampPool[i]->SetVisibility(bOn);
		if (!bOn) continue;
		LampPool[i]->SetWorldLocationAndRotation(Heads[i].GetLocation(), FRotator(-90, 0, 0));
		LampPool[i]->SetIntensity(2200.f * N);
	}
}

void AOgEnvironment::SetSpeed(float Kmh)
{
	// A little motion blur that grows with speed (none of it at town speeds), with the edges of the picture closing in
	// and fringing slightly at the very top end. Blur is tied to a 60 fps shutter so it looks the same at any frame rate.
	const float K = FMath::SmoothStep(90.f, 300.f, Kmh);
	FPostProcessSettings& S = Post->Settings;
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = FMath::Lerp(0.12f, 0.8f, K);
	S.bOverride_MotionBlurMax = true; S.MotionBlurMax = FMath::Lerp(2.f, 11.f, K);
	S.bOverride_MotionBlurTargetFPS = true; S.MotionBlurTargetFPS = 60;
	S.VignetteIntensity = FMath::Lerp(0.22f, 0.42f, K);
	S.SceneFringeIntensity = FMath::Lerp(0.1f, 0.55f, FMath::SmoothStep(200.f, 320.f, Kmh));
}


// ------------------------------------------------------------------------------------------------ weather

const TCHAR* AOgEnvironment::WeatherName(EOgWeather W)
{
	static const TCHAR* Names[] = {TEXT("CLEAR"), TEXT("CLOUDY"), TEXT("OVERCAST"), TEXT("RAIN"), TEXT("THUNDERSTORM"), TEXT("SNOW")};
	return Names[FMath::Clamp((int32)W, 0, (int32)EOgWeather::Num - 1)];
}

AOgEnvironment::FLook AOgEnvironment::LookFor(EOgWeather W)
{
	FLook L;
	switch (W)
	{
	case EOgWeather::Cloudy:   L.Cloud = 0.5f;  L.Dark = 0.1f;  L.Sun = 0.8f;  L.Fill = 1.05f; L.Haze = 1.15f; L.Grey = 0.25f; L.Wind = 5.f;  L.Gust = 3.f;  break;
	case EOgWeather::Overcast: L.Cloud = 1.f;   L.Dark = 0.35f; L.Sun = 0.07f; L.Fill = 0.95f; L.Haze = 2.2f;  L.Grey = 0.85f; L.Wind = 4.f;  L.Gust = 2.f;  break;
	case EOgWeather::Rain:     L.Cloud = 1.f;   L.Dark = 0.55f; L.Sun = 0.04f; L.Fill = 0.8f;  L.Haze = 3.6f;  L.Grey = 1.f;   L.Rain = 0.55f; L.Wet = 0.8f; L.Wind = 6.f; L.Gust = 4.f; break;
	case EOgWeather::Storm:    L.Cloud = 1.f;   L.Dark = 1.f;   L.Sun = 0.015f; L.Fill = 0.5f; L.Haze = 5.5f;  L.Grey = 1.f;   L.Rain = 1.f;  L.Wet = 1.f; L.Wind = 12.f; L.Gust = 10.f; L.Storm = 1.f; break;
	case EOgWeather::Snow:     L.Cloud = 1.f;   L.Dark = 0.2f;  L.Sun = 0.06f; L.Fill = 1.1f;  L.Haze = 4.2f;  L.Grey = 1.f;   L.Flakes = 1.f; L.Cover = 1.f; L.Wind = 3.f; L.Gust = 3.f; break;
	default: L.Cloud = 0.3f; break;   // Clear: a few fair-weather clouds
	}
	return L;
}

void AOgEnvironment::BeginPlay()
{
	Super::BeginPlay();
	BuildWeather();
	// Stand-alone fallback (tests, or a game mode that never chooses): -OgWeather=<0..5>.
	int32 W = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("OgWeather="), W)) SetWeather((EOgWeather)FMath::Clamp(W, 0, (int32)EOgWeather::Num - 1), true);
}

void AOgEnvironment::BuildWeather()
{
	if (bWeatherBuilt) return;
	bWeatherBuilt = true;
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* CloudM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Og/Weather/M_Clouds.M_Clouds"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* PrecipM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Og/Weather/M_Precip.M_Precip"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Plane && CloudM)
	{
		// The cloud deck: one sheet 2 km up, 60 km across, that follows the camera. (The fast graphics profile has
		// volumetric clouds switched off; this costs a fraction of a millisecond and can also close into a full overcast.)
		CloudSheet = NewObject<UStaticMeshComponent>(this, TEXT("CloudSheet"));
		CloudSheet->SetStaticMesh(Plane);
		CloudSheet->SetMobility(EComponentMobility::Movable);
		CloudSheet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CloudSheet->SetCastShadow(false);
		CloudSheet->SetupAttachment(RootComponent);
		CloudSheet->SetWorldScale3D(FVector(60000.f, 60000.f, 1.f));
		CloudSheet->RegisterComponent();
		CloudMid = CloudSheet->CreateDynamicMaterialInstance(0, CloudM);
		Clouds->SetVisibility(false);   // one cloud system at a time
	}
	if (Plane && PrecipM)
	{
		// Rain and snow: a few thousand quads that the material places itself (see Scripts/weather_assets.py).
		Precip = NewObject<UInstancedStaticMeshComponent>(this, TEXT("Precipitation"));
		Precip->SetStaticMesh(Plane);
		Precip->SetMobility(EComponentMobility::Movable);
		Precip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Precip->SetCastShadow(false);
		Precip->SetupAttachment(RootComponent);
		Precip->RegisterComponent();
		PrecipMid = UMaterialInstanceDynamic::Create(PrecipM, this);
		Precip->SetMaterial(0, PrecipMid);
		Precip->SetNumCustomDataFloats(3);
		TArray<FTransform> Tf; Tf.Init(FTransform::Identity, 2600);
		Precip->AddInstances(Tf, false);
		FRandomStream Rs(977);
		for (int32 i = 0; i < Tf.Num(); ++i) Precip->SetCustomData(i, {Rs.FRand(), Rs.FRand(), Rs.FRand()}, i == Tf.Num() - 1);
		Precip->SetBoundsScale(1e6f);   // the shader moves every quad: never cull by the mesh's own bounds
		Precip->SetVisibility(false);
	}
	auto Wave = [](const TCHAR* N) { return LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Og/UI/%s.%s"), N, N), nullptr, LOAD_NoWarn | LOAD_Quiet); };
	auto LoopSnd = [&](const TCHAR* N) -> UAudioComponent*
	{
		USoundWave* Wv = Wave(N);
		if (!Wv) return nullptr;
		Wv->bLooping = true;
		UAudioComponent* A = NewObject<UAudioComponent>(this);
		A->SetupAttachment(RootComponent); A->SetSound(Wv); A->bAutoActivate = false; A->bAllowSpatialization = false; A->bIsUISound = true;
		A->RegisterComponent(); A->SetVolumeMultiplier(0.001f); A->Play();
		return A;
	};
	RainSnd = LoopSnd(TEXT("rain_loop")); HeavySnd = LoopSnd(TEXT("rain_heavy_loop")); WindSnd = LoopSnd(TEXT("wind_loop"));
	for (int32 i = 0; i < 4; ++i) if (USoundWave* Wv = Wave(*FString::Printf(TEXT("thunder_%d"), i))) Thunder.Add(Wv);
	UE_LOG(LogTemp, Display, TEXT("OG WEATHER built: clouds=%d precipitation=%d rain=%d heavy=%d wind=%d thunder=%d"), CloudMid ? 1 : 0, PrecipMid ? 1 : 0, RainSnd ? 1 : 0, HeavySnd ? 1 : 0, WindSnd ? 1 : 0, Thunder.Num());
	ApplyLook();
}

void AOgEnvironment::SetWeather(EOgWeather W, bool bInstant)
{
	WeatherNow = (EOgWeather)FMath::Clamp((int32)W, 0, (int32)EOgWeather::Num - 1);
	if (bInstant)
	{
		Look = LookFor(WeatherNow);
		State.Wet = Look.Wet; State.Snow = Look.Cover;
		NextStrike = 3.f;
		ApplyLook();
	}
	UE_LOG(LogTemp, Display, TEXT("OG WEATHER %s%s"), WeatherName(WeatherNow), bInstant ? TEXT(" (instant)") : TEXT(""));
}

void AOgEnvironment::Strike()
{
	// A flash from a random quarter of the sky; the thunder follows after the time sound takes to arrive.
	FlashAge = 0.f;
	FlashPeak = FMath::FRandRange(0.5f, 1.f);
	const float Km = FMath::FRandRange(0.25f, 2.2f);
	ThunderIn = Km / 0.343f;
	ThunderVol = FMath::Clamp(1.15f - Km * 0.35f, 0.3f, 1.f);
	if (Bolt) Bolt->SetWorldRotation(FRotator(FMath::FRandRange(-70.f, -35.f), FMath::FRandRange(0.f, 360.f), 0.f));
	NextStrike = FMath::FRandRange(4.f, 15.f);
	UE_LOG(LogTemp, Display, TEXT("OG WEATHER lightning %.1f km away, thunder in %.1f s"), Km, ThunderIn);
}

void AOgEnvironment::Tick(float Dt)
{
	Super::Tick(Dt);
	// If the game mode is not driving the weather this frame, do it from here with the player's camera.
	if (LastWeatherFrame + 1 >= GFrameCounter) return;
	FVector Cam = FVector::ZeroVector, Vel = FVector::ZeroVector;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager) Cam = PC->PlayerCameraManager->GetCameraLocation();
		if (const APawn* P = PC->GetPawn()) Vel = P->GetVelocity();
	}
	TickWeather(Dt, Cam, Vel);
	LastWeatherFrame = 0;   // still not the game mode's call
}

void AOgEnvironment::TickWeather(float Dt, const FVector& CamPos, const FVector& CamVel)
{
	LastWeatherFrame = GFrameCounter;
	BuildWeather();
	Dt = FMath::Min(Dt, 0.1f);
	WeatherClock += Dt;

	// ---- blend the look towards the chosen weather (about six seconds), the ground more slowly: a road takes a
	// while to soak or dry, snow longer still to settle or clear.
	const FLook T = LookFor(WeatherNow);
	const float K = FMath::Min(1.f, Dt / 2.2f);
	auto To = [K](float& V, float Target) { V += (Target - V) * K; };
	To(Look.Cloud, T.Cloud); To(Look.Dark, T.Dark); To(Look.Sun, T.Sun); To(Look.Fill, T.Fill); To(Look.Haze, T.Haze); To(Look.Grey, T.Grey);
	To(Look.Rain, T.Rain); To(Look.Flakes, T.Flakes); To(Look.Wind, T.Wind); To(Look.Gust, T.Gust); To(Look.Storm, T.Storm);
	Look.Wet = T.Wet; Look.Cover = T.Cover;
	State.Wet = FMath::FInterpConstantTo(State.Wet, FMath::Max(T.Wet, State.Snow > 0.3f && T.Cover < 0.5f ? 0.5f : 0.f), Dt, T.Wet > State.Wet ? 1.f / 9.f : 1.f / 30.f);
	State.Snow = FMath::FInterpConstantTo(State.Snow, T.Cover, Dt, T.Cover > State.Snow ? 1.f / 25.f : 1.f / 20.f);

	// ---- wind: a steady flow whose direction wanders, with gusts that build and die over a few seconds.
	WindAngle += Dt * 0.05f * FMath::Sin(WeatherClock * 0.13f + 1.7f);
	const float GustWave = FMath::Max(0.f, FMath::Sin(WeatherClock * 0.47f) * 0.6f + FMath::Sin(WeatherClock * 1.31f + 2.f) * 0.3f + FMath::Sin(WeatherClock * 2.9f + 0.6f) * 0.25f);
	GustNow = FMath::FInterpTo(GustNow, GustWave, Dt, 1.6f);
	const float Speed = Look.Wind + Look.Gust * GustNow;
	const float GustDir = WindAngle + 0.35f * FMath::Sin(WeatherClock * 0.71f) * GustNow;
	State.WindMs = FVector2D(FMath::Cos(GustDir), FMath::Sin(GustDir)) * Speed;

	// ---- lightning and thunder
	FlashAge += Dt;
	if (Look.Storm > 0.5f && (NextStrike -= Dt) <= 0.f) Strike();
	// One strike is a bright stroke, a flicker, and often a second return stroke a moment later.
	const float A = FlashAge;
	float Flash = FMath::Exp(-A * 16.f) + 0.7f * FMath::Exp(-FMath::Square((A - 0.16f) / 0.03f)) + 0.45f * FMath::Exp(-FMath::Square((A - 0.31f) / 0.05f));
	Flash *= FlashPeak * (0.75f + 0.25f * FMath::Sin(A * 140.f));
	State.Flash = A < 1.f ? FMath::Clamp(Flash, 0.f, 1.f) : 0.f;
	if (Bolt) Bolt->SetIntensity(State.Flash * FMath::Lerp(14.f, 5.f, NightNow));
	if (ThunderIn > 0.f && (ThunderIn -= Dt) <= 0.f && Thunder.Num())
		UGameplayStatics::PlaySound2D(this, Thunder[FMath::RandHelper(Thunder.Num())], ThunderVol, FMath::FRandRange(0.92f, 1.06f));

	// ---- what the car and the sound need to know
	const float Falling = FMath::Max(Look.Rain, Look.Flakes);
	State.Rain = Falling;
	const float WetGrip = FMath::Lerp(1.f, FMath::Lerp(0.72f, 0.62f, FMath::Clamp((State.Wet - 0.8f) / 0.2f, 0.f, 1.f)), FMath::Clamp(State.Wet / 0.8f, 0.f, 1.f));
	State.Grip = FMath::Lerp(WetGrip, 0.38f, State.Snow);
	State.Visibility = FMath::Clamp(1.f / FMath::Max(Look.Haze, 1.f) + 0.1f, 0.f, 1.f);

	// ---- clouds drift with the wind (much faster aloft than at the road), and the sheet stays over the camera
	CloudScroll += FVector2D(State.WindMs.X, State.WindMs.Y) * Dt * 3.2f / 9000.f;
	CloudScroll.X = FMath::Fmod(CloudScroll.X, 64.f); CloudScroll.Y = FMath::Fmod(CloudScroll.Y, 64.f);
	if (CloudSheet) CloudSheet->SetWorldLocation(FVector(CamPos.X, CamPos.Y, 200000.f));

	// ---- rain and snow
	if (Precip && PrecipMid)
	{
		const bool bOn = Falling > 0.02f;
		if (bOn != Precip->IsVisible()) Precip->SetVisibility(bOn);
		if (bOn)
		{
			const bool bSnow = Look.Flakes > Look.Rain;
			const float Box = bSnow ? 2200.f : 3000.f;                               // cm: the block of air that is filled
			// A drop's own velocity: terminal fall plus the wind. Flakes drift far more than they fall.
			const FVector Fall = FVector(State.WindMs.X, State.WindMs.Y, 0.f) * (bSnow ? 100.f : 55.f) + FVector(0, 0, bSnow ? -140.f : -850.f);
			PrecipOffset += Fall * Dt;
			PrecipOffset.X = FMath::Fmod(PrecipOffset.X, Box); PrecipOffset.Y = FMath::Fmod(PrecipOffset.Y, Box); PrecipOffset.Z = FMath::Fmod(PrecipOffset.Z, Box * 0.6f);
			// The streak is the drop's travel relative to the camera during the exposure; flakes are dots until speed smears them.
			const FVector Rel = Fall - CamVel;
			const float Travel = Rel.Size() * (bSnow ? 1.f / 220.f : 1.f / 95.f);
			const FVector Streak = Rel.GetSafeNormal() * FMath::Clamp(Travel, bSnow ? 3.5f : 12.f, bSnow ? 45.f : 110.f);
			// Fill the air ahead: the box sits a third of its size in front of the camera along the way it is moving / looking.
			FVector Ahead = CamVel.GetSafeNormal2D();
			if (const APlayerController* PC = GetWorld()->GetFirstPlayerController()) if (PC->PlayerCameraManager) Ahead = FMath::Lerp(PC->PlayerCameraManager->GetCameraRotation().Vector(), Ahead, FMath::Clamp(CamVel.Size() / 3000.f, 0.f, 0.6f)).GetSafeNormal();
			const FVector Centre = CamPos + Ahead * Box * 0.30f;
			Precip->SetWorldLocation(CamPos);
			PrecipMid->SetVectorParameterValue(TEXT("Centre"), FLinearColor(Centre.X, Centre.Y, Centre.Z, 0.f));
			PrecipMid->SetVectorParameterValue(TEXT("Offset"), FLinearColor(PrecipOffset.X, PrecipOffset.Y, PrecipOffset.Z, 0.f));
			PrecipMid->SetVectorParameterValue(TEXT("Streak"), FLinearColor(Streak.X, Streak.Y, Streak.Z, 0.f));
			PrecipMid->SetScalarParameterValue(TEXT("Box"), Box);
			static const float Dbg = FParse::Param(FCommandLine::Get(), TEXT("OgPrecipDebug")) ? 10.f : 1.f;
			PrecipMid->SetScalarParameterValue(TEXT("Width"), (bSnow ? 4.2f : 2.1f) * Dbg);
			PrecipMid->SetScalarParameterValue(TEXT("Flake"), bSnow ? FMath::Clamp(1.f - (Travel - 6.f) / 30.f, 0.f, 1.f) : 0.f);
			// Drops are lit by whatever light there is: daylight, street lamps and headlights at night, lightning.
			const float DayLum = (bSnow ? 2.0f : 1.9f) * Look.Fill * FMath::Lerp(1.f, 0.6f, Look.Dark);   // lit by the same grey light as everything else
			const float Lum = FMath::Lerp(DayLum, bSnow ? 0.42f : 0.5f, NightNow) + State.Flash * 2.5f;
			PrecipMid->SetVectorParameterValue(TEXT("Color"), FLinearColor(Lum * 0.92f, Lum * 0.96f, Lum, (bSnow ? 0.9f : 0.55f) * FMath::Clamp(Falling * 1.4f, 0.f, 1.f)));
		}
	}

	// ---- sound: light rain gives way to the heavy loop as it sets in; the wind follows its speed
	if (RainSnd) RainSnd->SetVolumeMultiplier(FMath::Max(0.001f, Look.Rain * (1.f - FMath::Clamp((Look.Rain - 0.5f) / 0.5f, 0.f, 1.f) * 0.6f) * 0.5f));
	if (HeavySnd) HeavySnd->SetVolumeMultiplier(FMath::Max(0.001f, FMath::Clamp((Look.Rain - 0.5f) / 0.5f, 0.f, 1.f) * 0.6f));
	if (WindSnd)
	{
		const float Wv = FMath::Clamp((Speed - 4.f) / 16.f, 0.f, 1.f);
		WindSnd->SetVolumeMultiplier(FMath::Max(0.001f, Wv * 0.55f));
		WindSnd->SetPitchMultiplier(0.85f + 0.4f * Wv);
	}

	ApplyLook();
}

void AOgEnvironment::SetLumen(bool bOn)
{
	// Global illumination and reflections: Lumen in the TURBO graphics profile, none / screen-space in STANDARD.
	FPostProcessSettings& S = Post->Settings;
	S.bOverride_DynamicGlobalIlluminationMethod = true; S.DynamicGlobalIlluminationMethod = bOn ? EDynamicGlobalIlluminationMethod::Lumen : EDynamicGlobalIlluminationMethod::None;
	S.bOverride_ReflectionMethod = true; S.ReflectionMethod = bOn ? EReflectionMethod::Lumen : EReflectionMethod::ScreenSpace;
	bLumen = bOn;
}
