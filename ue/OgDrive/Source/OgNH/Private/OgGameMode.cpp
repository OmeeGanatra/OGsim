#include "OgGameMode.h"
#include "OgRoad.h"
#include "OgTraffic.h"
#include "Camera/CameraActor.h"
#include "Engine/TextureCube.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "Engine/CollisionProfile.h"
#include "OgCar.h"
#include "DrawDebugHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "GenericPlatform/GenericApplication.h"
#include "OgHUD.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "Engine/CollisionProfile.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Materials/MaterialParameterCollection.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Engine/Engine.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UnrealClient.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"
#include "AudioDevice.h"
#include <initializer_list>

// ------------------------------------------------------------------------------------------------ environment

AOgEnvironment::AOgEnvironment()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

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
	// Sun high and white by day; by night a cool low moon, orange city glow in the haze (Mumbai sodium skyglow).
	const float Day = 1.f - N;
	// Day is late afternoon: a lower, warmer sun gives the cars and the deck long shadows and shape; the sky fill is
	// kept down so shaded sides are properly darker than lit ones (flat, evenly lit scenes are what read as fake).
	Sun->SetWorldRotation(FRotator(FMath::Lerp(-36.f, -28.f, N), FMath::Lerp(128.f, 210.f, N), 0));
	Sun->SetIntensity(FMath::Lerp(0.35f, 10.f, Day));
	Sun->SetLightColor(FMath::Lerp(FLinearColor(1.f, 0.93f, 0.82f), FLinearColor(0.55f, 0.65f, 1.f), N));
	Sky->SetIntensity(FMath::Lerp(1.75f, 0.6f, N));
	// Day: humid coastal haze. Night: sodium-orange city glow low down, not a brown blanket.
	// Sea haze: distance is what sells scale. The far skyline and the horizon sink into warm-grey humid air, and the
	// haze glows towards the sun.
	Fog->SetFogInscatteringColor(FMath::Lerp(FLinearColor(0.56f, 0.66f, 0.80f), FLinearColor(0.06f, 0.04f, 0.035f), N));
	Fog->SetFogDensity(FMath::Lerp(0.0032f, 0.012f, N));
	Fog->SetFogHeightFalloff(FMath::Lerp(0.035f, 0.12f, N));
	Fog->SetStartDistance(FMath::Lerp(4000.f, 0.f, N));
	Fog->SetFogMaxOpacity(FMath::Lerp(0.7f, 1.f, N));
	Fog->SetDirectionalInscatteringColor(FLinearColor(1.f, 0.82f, 0.6f) * Day);
	Fog->SetDirectionalInscatteringExponent(10.f);
	Fog->SetDirectionalInscatteringStartDistance(6000.f);
	// Loaded on first use, not in the constructor, so the class defaults do not pin the asset.
	if (!Mpc) Mpc = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Og/Materials/MPC_Og.MPC_Og"));
	if (Mpc) UKismetMaterialLibrary::SetScalarParameterValue(this, Mpc, TEXT("Night"), N);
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
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = FMath::Lerp(0.1f, 0.48f, K);
	S.bOverride_MotionBlurMax = true; S.MotionBlurMax = FMath::Lerp(2.f, 6.f, K);
	S.bOverride_MotionBlurTargetFPS = true; S.MotionBlurTargetFPS = 60;
	S.VignetteIntensity = FMath::Lerp(0.22f, 0.42f, K);
	S.SceneFringeIntensity = FMath::Lerp(0.1f, 0.55f, FMath::SmoothStep(200.f, 320.f, Kmh));
}

// ------------------------------------------------------------------------------------------------ game mode

namespace
{
	struct FOgRank { const TCHAR* Name; float Score; };
	const FOgRank GRanks[] = {
		{TEXT("ROOKIE"), 0.f}, {TEXT("COMMUTER"), 5000.f}, {TEXT("LANE SPLITTER"), 15000.f}, {TEXT("WEAVER"), 35000.f}, {TEXT("STREET KING"), 75000.f},
		{TEXT("NO-HESI PRO"), 150000.f}, {TEXT("EXPRESSWAY LEGEND"), 300000.f}, {TEXT("THE OG"), 600000.f},
	};
	const float GMultSteps[] = {2.f, 3.f, 5.f, 8.f, 10.f};
	const float GSpeedClubs[] = {200.f, 250.f, 300.f, 330.f};
	const FLinearColor Pink(1.f, 0.16f, 0.62f), Cyan(0.1f, 0.85f, 1.f), Gold(1.f, 0.82f, 0.25f), Hot(1.f, 0.25f, 0.35f), Lime(0.45f, 1.f, 0.4f);

	bool AnyKey(const APlayerController* PC, std::initializer_list<FKey> Keys)
	{
		for (const FKey& K : Keys) if (PC->WasInputKeyJustPressed(K)) return true;
		return false;
	}
}

int32 AOgGameMode::NumRanks() { return UE_ARRAY_COUNT(GRanks); }
const TCHAR* AOgGameMode::RankName(int32 I) { return GRanks[FMath::Clamp(I, 0, NumRanks() - 1)].Name; }
float AOgGameMode::RankScore(int32 I) { return GRanks[FMath::Clamp(I, 0, NumRanks() - 1)].Score; }

AOgGameMode::AOgGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	HUDClass = AOgHUD::StaticClass();
}

namespace
{
	struct FOgPaint { const TCHAR* Name; FLinearColor Color; };
	const FOgPaint GPaints[] = {
		{TEXT("FACTORY"), FLinearColor(1, 1, 1)}, {TEXT("MIDNIGHT BLUE"), FLinearColor(0.015f, 0.07f, 0.36f)}, {TEXT("SIGNAL RED"), FLinearColor(0.5f, 0.012f, 0.02f)},
		{TEXT("GLOSS BLACK"), FLinearColor(0.012f, 0.012f, 0.016f)}, {TEXT("GUNMETAL"), FLinearColor(0.11f, 0.12f, 0.13f)}, {TEXT("RACING GREEN"), FLinearColor(0.004f, 0.16f, 0.09f)},
		{TEXT("SOLAR YELLOW"), FLinearColor(0.85f, 0.5f, 0.015f)}, {TEXT("ULTRA VIOLET"), FLinearColor(0.11f, 0.02f, 0.3f)}, {TEXT("ELECTRIC BLUE"), FLinearColor(0.015f, 0.32f, 0.7f)}, {TEXT("HOT PINK"), FLinearColor(0.8f, 0.03f, 0.3f)},
	};
}
const TCHAR* AOgGameMode::PaintName() const { return GPaints[FMath::Clamp(PaintIdx, 0, (int32)UE_ARRAY_COUNT(GPaints) - 1)].Name; }
FLinearColor AOgGameMode::PaintColor() const { return GPaints[FMath::Clamp(PaintIdx, 0, (int32)UE_ARRAY_COUNT(GPaints) - 1)].Color; }

namespace
{
	struct FOgQuality { const TCHAR* Name; int32 Percent; };
	const FOgQuality GQuality[] = {{TEXT("PERFORMANCE"), 55}, {TEXT("BALANCED"), 67}, {TEXT("SHARP"), 85}, {TEXT("NATIVE"), 100}};
}
int32 AOgGameMode::NumPaints() const { return UE_ARRAY_COUNT(GPaints); }
FLinearColor AOgGameMode::PaintAt(int32 I) const { return GPaints[FMath::Clamp(I, 0, NumPaints() - 1)].Color; }
float AOgGameMode::BottomInset() const { return (!bCustomSize && Displays.IsValidIndex(DisplayIdx) && Displays[DisplayIdx].bFull) ? (float)NotchPx : 0.f; }
FString AOgGameMode::DisplayLabel() const { return bCustomSize ? FString(TEXT("CUSTOM WINDOW")) : Displays.IsValidIndex(DisplayIdx) ? Displays[DisplayIdx].Name : FString(); }
FString AOgGameMode::QualityLabel() const
{
	const FOgQuality& Q = GQuality[FMath::Clamp(QualityIdx, 0, (int32)UE_ARRAY_COUNT(GQuality) - 1)];
	const FIntPoint Sz = GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport ? GEngine->GameViewport->Viewport->GetSizeXY() : FIntPoint(ScreenW, ScreenH);
	return FString::Printf(TEXT("%s  %d x %d"), Q.Name, Sz.X * Q.Percent / 100, Sz.Y * Q.Percent / 100);
}

void AOgGameMode::ApplyDisplay()
{
	QualityIdx = FMath::Clamp(QualityIdx, 0, (int32)UE_ARRAY_COUNT(GQuality) - 1);
	if (!bFixedQuality) GEngine->Exec(GetWorld(), *FString::Printf(TEXT("r.ScreenPercentage %d"), GQuality[QualityIdx].Percent));
	if (bCustomSize || !Displays.IsValidIndex(DisplayIdx)) return;
	const FOgDisplayMode& D = Displays[DisplayIdx];
	if (UGameUserSettings* GS = GEngine->GetGameUserSettings())
	{
		GS->SetScreenResolution(FIntPoint(D.W, D.H));
		GS->SetFullscreenMode(D.bFull ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
		GS->ApplyResolutionSettings(false);
	}
	UE_LOG(LogTemp, Display, TEXT("OG DISPLAY %s (screen %dx%d, notch %d px), quality %s"), *D.Name, ScreenW, ScreenH, NotchPx, GQuality[QualityIdx].Name);
}

void AOgGameMode::LoadProfile()
{
	// Saved/OgProfile.txt: key=value lines. (OgBest.txt is the older, score-only file.)
	FString Text;
	if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectSavedDir() / TEXT("OgBest.txt")))) Best = FCString::Atof(*Text);
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectSavedDir() / TEXT("OgProfile.txt")))) return;
	for (const FString& L : Lines)
	{
		FString K, V;
		if (!L.Split(TEXT("="), &K, &V)) continue;
		if (K == TEXT("best")) Best = FMath::Max(Best, FCString::Atof(*V));
		else if (K == TEXT("lifetime")) Lifetime = FCString::Atof(*V);
		else if (K == TEXT("car")) SavedCar = V;
		else if (K == TEXT("spawn")) SpawnIdx = FCString::Atoi(*V);
		else if (K == TEXT("display")) DisplayIdx = FCString::Atoi(*V);
		else if (K == TEXT("quality")) QualityIdx = FCString::Atoi(*V);
		else if (K == TEXT("paint")) PaintIdx = FMath::Clamp(FCString::Atoi(*V), 0, (int32)UE_ARRAY_COUNT(GPaints) - 1);
		else if (K == TEXT("night")) bNightSel = FCString::Atoi(*V) != 0;
		else if (K == TEXT("traffic")) Density = FMath::Clamp(FCString::Atoi(*V), 0, 2);
	}
}

void AOgGameMode::SaveProfile() const
{
	if (bTestRun) return;   // scripted test runs never touch the player's saved choices or totals
	const FString Text = FString::Printf(TEXT("best=%.0f\nlifetime=%.0f\ncar=%s\nspawn=%d\nnight=%d\ntraffic=%d\npaint=%d\ndisplay=%d\nquality=%d\n"), Best, Lifetime,
		Cars.IsValidIndex(CarIdx) ? *Cars[CarIdx].Id : TEXT(""), SpawnIdx, bNightSel ? 1 : 0, Density, PaintIdx, DisplayIdx, QualityIdx);
	FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("OgProfile.txt")));
}

void AOgGameMode::BuildMenuData()
{
	// Cars: everything with a spec file and an imported model. The numbers shown come from the same spec the car drives on.
	for (const FString& Id : AOgCar::InstalledCars())
	{
		FOgCarSpec S;
		if (!AOgCar::ReadSpec(Id, S)) continue;
		FOgCarInfo I; I.Id = Id; I.Name = S.DisplayName; I.Kg = S.MassKg; I.Gears = S.Gears.Num(); I.bTurbo = S.bTurbo; I.bAwd = S.DriveFront > 0.f;
		float PeakKw = 0.f, PeakNm = 0.f;
		for (const FVector2f& P : S.Torque) { PeakNm = FMath::Max(PeakNm, P.Y * S.PeakTorqueNm); PeakKw = FMath::Max(PeakKw, P.Y * S.PeakTorqueNm * P.X / 9549.f); }
		I.Nm = PeakNm; I.Hp = PeakKw * 1.341f;
		// Top speed: where drag eats all the power at the wheels, or the top-gear rev limit, whichever comes first.
		const float DragTop = FMath::Pow(PeakKw * 1000.f * 0.94f / FMath::Max(S.DragK, 0.05f), 1.f / 3.f) * 3.6f;
		const float GearTop = S.MaxRPM / 9.5493f / (S.Gears.Last() * S.FinalDrive) * S.TyreR.Radius * 3.6f;
		I.TopKmh = FMath::Min(DragTop, GearTop);
		Cars.Add(I);
	}
	FString Want = SavedCar;
	FParse::Value(FCommandLine::Get(), TEXT("OgCar="), Want);
	CarIdx = FMath::Max(0, Cars.IndexOfByPredicate([&](const FOgCarInfo& I) { return I.Id == Want; }));

	const FVector2D Sea = Road->SeaRange();
	const float L = Road->Length();
	Spawns = {
		{TEXT("CITY FLYOVER"), 150.f * 100.f},
		{TEXT("FLYOVER · NORTH END"), FMath::Max(Sea.X - 1800.f * 100.f, 3000.f * 100.f)},
		{TEXT("SEA LINK · NORTH RAMP"), Sea.X + 150.f * 100.f},
		{TEXT("SEA LINK · MID SPAN"), (Sea.X + Sea.Y) * 0.5f},
		{TEXT("HOME SWEEP"), FMath::Min(Sea.Y + 400.f * 100.f, L - 500.f * 100.f)},
	};
	SpawnIdx = FMath::Clamp(SpawnIdx, 0, Spawns.Num() - 1);
	for (const FOgCarInfo& I : Cars) UE_LOG(LogTemp, Display, TEXT("OG MENU car %s \"%s\" %.0f hp %.0f Nm %.0f kg top %.0f"), *I.Id, *I.Name, I.Hp, I.Nm, I.Kg, I.TopKmh);
}

void AOgGameMode::BeginPlay()
{
	Super::BeginPlay();
	LoadProfile();
	// Default = fast profile for the M1 Pro: no Lumen, cascaded shadows, screen-space reflections, 120 fps cap.
	// -OgHigh keeps Lumen + virtual shadow maps (about 40 fps).
	if (!FParse::Param(FCommandLine::Get(), TEXT("OgHigh")))
		for (const TCHAR* Cmd : {TEXT("r.AntiAliasingMethod 2"), TEXT("r.ScreenPercentage 67"), TEXT("t.MaxFPS 120"), TEXT("r.VSync 0"),
		                         TEXT("r.Lumen.DiffuseIndirect.Allow 0"), TEXT("r.Lumen.Reflections.Allow 0"), TEXT("r.Shadow.Virtual.Enable 0"),
		                         TEXT("r.Shadow.CSM.MaxCascades 2"), TEXT("r.Shadow.DistanceScale 0.6"), TEXT("r.VolumetricCloud 0"),
		                         TEXT("r.SSR.Quality 3"), TEXT("r.MotionBlurQuality 3"),
		                         TEXT("r.TranslucencyLightingVolume.Dim 16"), TEXT("r.TranslucencyLightingVolume.Blur 0"), TEXT("r.LensFlareQuality 0"), TEXT("r.DistanceFieldAO 0"),
		                         TEXT("r.BloomQuality 3"), TEXT("r.TemporalAA.Quality 1"),
		                         TEXT("r.ContactShadows 1"), TEXT("r.AmbientOcclusionLevels 2"), TEXT("r.Tonemapper.Sharpen 0.6"), TEXT("r.SkyAtmosphere.FastSkyLUT 1"),
		                         TEXT("r.Shadow.MaxCSMResolution 2048"), TEXT("r.Shadow.CSM.MaxCascades 3"), TEXT("r.Shadow.DistanceScale 0.8")})
			GEngine->Exec(GetWorld(), Cmd);
	else
		for (const TCHAR* Cmd : {TEXT("r.AntiAliasingMethod 2"), TEXT("r.ScreenPercentage 80"), TEXT("t.MaxFPS 60"), TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor 32"), TEXT("r.Lumen.Reflections.DownsampleFactor 2")})
			GEngine->Exec(GetWorld(), Cmd);
	// -OgCvars="r.X 1;r.Y 2" for A/B tests
	FString Extra;
	if (FParse::Value(FCommandLine::Get(), TEXT("OgCvars="), Extra, false))
	{
		TArray<FString> Parts; Extra.TrimQuotes().ParseIntoArray(Parts, TEXT(";"));
		for (const FString& C : Parts) { GEngine->Exec(GetWorld(), *C.TrimStartAndEnd()); UE_LOG(LogTemp, Display, TEXT("OG CVAR %s"), *C); }
	}
	const TCHAR* Cmd = FCommandLine::Get();
	{
		// Picture size is decided here every launch, never taken from a saved engine settings file. The choices offered
		// are the whole screen and the 16:9 windows that fit on it; a size on the command line is a one-off window.
		FDisplayMetrics DM; FDisplayMetrics::RebuildDisplayMetrics(DM);
		ScreenW = DM.PrimaryDisplayWidth; ScreenH = DM.PrimaryDisplayHeight;
		// A MacBook with a camera notch reports the full panel (e.g. 1728 x 1117), but a full-screen app is shown
		// below the notch: the usable picture is the 16:10 area underneath (1728 x 1080) and the strip that no longer
		// fits falls off the bottom edge. Everything on screen is laid out inside the part that can be seen.
		const int32 NotchExtra = ScreenH - FMath::RoundToInt(ScreenW / 1.6f);
		NotchPx = (NotchExtra >= 16 && NotchExtra <= 60) ? NotchExtra : 0;
		Displays.Add({FString::Printf(TEXT("FULL SCREEN  %d x %d"), ScreenW, ScreenH - NotchPx), ScreenW, ScreenH, true});
		for (const FIntPoint Sz : {FIntPoint(2560, 1440), FIntPoint(1920, 1080), FIntPoint(1600, 900), FIntPoint(1280, 720)})
			if (Sz.X <= ScreenW && Sz.Y <= ScreenH - NotchPx - 60) Displays.Add({FString::Printf(TEXT("WINDOW  %d x %d"), Sz.X, Sz.Y), Sz.X, Sz.Y, false});
		int32 RX = 0, RY = 0;
		bCustomSize = FParse::Value(Cmd, TEXT("ResX="), RX) && FParse::Value(Cmd, TEXT("ResY="), RY);
		bFixedQuality = FString(Cmd).Contains(TEXT("r.ScreenPercentage"));
		DisplayIdx = FMath::Clamp(DisplayIdx, 0, Displays.Num() - 1);
		if (bCustomSize)
		{
			if (UGameUserSettings* GS = GEngine->GetGameUserSettings()) { GS->SetScreenResolution(FIntPoint(RX, RY)); GS->SetFullscreenMode(EWindowMode::Windowed); GS->ApplyResolutionSettings(false); }
			UE_LOG(LogTemp, Display, TEXT("OG DISPLAY %dx%d window from the command line (screen %dx%d, notch %d)"), RX, RY, ScreenW, ScreenH, NotchPx);
		}
		ApplyDisplay();
	}
	bShots = FParse::Param(Cmd, TEXT("OgShots"));
	bTour = FParse::Param(Cmd, TEXT("OgTour"));
	const bool bAutopilot = bShots || FParse::Param(Cmd, TEXT("OgAutopilot"));
	// Test runs skip the loader and the menu and go straight to driving.
	const bool bSkip = bAutopilot || FParse::Param(Cmd, TEXT("OgDyno")) || FParse::Param(Cmd, TEXT("OgKeys")) || FParse::Param(Cmd, TEXT("OgBrakeTest")) || FParse::Param(Cmd, TEXT("OgBurnout")) || FParse::Param(Cmd, TEXT("OgSkipMenu"));

	SpawnWorld();
	BuildMenuData();
	bTestRun = bSkip || bTour;
	if (bSkip) { SpawnIdx = 0; bNightSel = true; }
	FParse::Value(Cmd, TEXT("OgTraffic="), Density);
	if (FParse::Param(Cmd, TEXT("OgDay"))) bNightSel = false;
	if (FParse::Value(Cmd, TEXT("OgSpawn="), SpawnIdx)) SpawnIdx = FMath::Clamp(SpawnIdx, 0, Spawns.Num() - 1);
	FParse::Value(Cmd, TEXT("OgPaint="), PaintIdx); PaintIdx = FMath::Clamp(PaintIdx, 0, (int32)UE_ARRAY_COUNT(GPaints) - 1);
	Night = NightTarget = bNightSel ? 1.f : 0.f;
	Env->SetNight(Night);
	Traffic->SetDensity(Density);
	SpawnPlayer(Cars.IsValidIndex(CarIdx) ? Cars[CarIdx].Id : FString(), Spawns[SpawnIdx].DistCm);
	if (bSkip) StartDrive();
	else { Phase = EOgPhase::Boot; PhaseTime = 0.f; PlayerCar->SetFrozen(true); PlayerCar->SetCameraMode(6); }
	if (bAutopilot)
	{
		// -OgAutoKmh=230 -OgAutoLane=2: test driver speed and lane (lane 2 is the slow lane: it will hit something).
		float AutoKmh = 140.f; int32 AutoLane = 1;
		FParse::Value(Cmd, TEXT("OgAutoKmh="), AutoKmh);
		FParse::Value(Cmd, TEXT("OgAutoLane="), AutoLane);
		PlayerCar->SetAutopilot(Road, OgLanes::Offset(AutoLane), AutoKmh);
	}
}

void AOgGameMode::SpawnWorld()
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Road = GetWorld()->SpawnActor<AOgRoad>(AOgRoad::StaticClass(), FTransform::Identity, P);
	Env = GetWorld()->SpawnActor<AOgEnvironment>(AOgEnvironment::StaticClass(), FTransform::Identity, P);
	Env->SetNight(Night);
	Traffic = GetWorld()->SpawnActor<AOgTraffic>(AOgTraffic::StaticClass(), FTransform::Identity, P);
	Traffic->Init(Road, FParse::Param(FCommandLine::Get(), TEXT("OgNoTraffic")) ? 0 : 56);
	Traffic->OnPass.AddUObject(this, &AOgGameMode::HandlePass);
}

void AOgGameMode::SpawnPlayer(const FString& CarId, float DistCm)
{
	const bool bWasFrozen = PlayerCar && PlayerCar->IsFrozen();
	if (PlayerCar) { PlayerCar->Destroy(); PlayerCar = nullptr; }
	const FTransform Start = Road->At(DistCm, OgLanes::Offset(1));
	PlayerCar = GetWorld()->SpawnActorDeferred<AOgCar>(AOgCar::StaticClass(), Start, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	PlayerCar->CarId = CarId;
	PlayerCar->FinishSpawning(Start);
	PlayerCar->SetRoad(Road);
	PlayerCar->OnCrash.AddUObject(this, &AOgGameMode::HandleCrash);
	PlayerCar->SetHeadlights(NightTarget > 0.5f);
	PlayerCar->SetPaint(PaintColor());
	if (bWasFrozen) { PlayerCar->SetFrozen(true); PlayerCar->SetCameraMode(6); }
	Traffic->Populate(DistCm);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->Possess(PlayerCar);
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
	}
	UE_LOG(LogTemp, Display, TEXT("OG SPAWN car=%s at %.0f m"), *CarId, DistCm / 100.f);
}

void AOgGameMode::Sfx(const TCHAR* Name, float Volume, float Pitch)
{
	// Interface sounds live in /Game/Og/UI (made by Scripts/import_ui.py); the game is simply quieter without them.
	const FName Key(Name);
	TObjectPtr<USoundWave>* Found = SfxCache.Find(Key);
	if (!Found) Found = &SfxCache.Add(Key, LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Og/UI/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
	if (*Found) UGameplayStatics::PlaySound2D(this, *Found, Volume, Pitch);
}

void AOgGameMode::AddPopup(const FString& Text, const FLinearColor& Color, float Size)
{
	if (Popups.Num() > 3) Popups.RemoveAt(0);
	Popups.Add({Text, Color, 0.f, Size});
}

void AOgGameMode::SetBanner(const FString& Text, const FLinearColor& Color) { Banner = {Text, Color, 0.f, 1.f}; }

// ---------------------------------------------------------------- phases

void AOgGameMode::TickBoot(float Dt)
{
	// The loader: the world streams in behind it, sound fades up as it lifts.
	if (FAudioDeviceHandle Audio = GetWorld()->GetAudioDevice()) Audio->SetTransientPrimaryVolume(FMath::Clamp((PhaseTime - (BootSeconds - 1.2f)) / 1.2f, 0.f, 1.f));
	if (PhaseTime >= BootSeconds) EnterMenu();
}

void AOgGameMode::EnterMenu()
{
	if (FAudioDeviceHandle Audio = GetWorld()->GetAudioDevice()) Audio->SetTransientPrimaryVolume(1.f);
	Phase = EOgPhase::Menu; PhaseTime = 0.f; MenuRow = 0;
	SummaryTime = 0.f; Popups.Reset(); Banner.Age = 99.f;
	Score = 0.f; Multiplier = 1.f; ComboTime = 0.f;
	PlayerCar->SetManualInputs(false);
	PlayerCar->SetFrozen(true);
	PlayerCar->ResetTo(Road->At(Spawns[SpawnIdx].DistCm, OgLanes::Offset(1)));
	PlayerCar->SetCameraMode(6);
	Traffic->Populate(Spawns[SpawnIdx].DistCm);
}

void AOgGameMode::TickMenu(float Dt)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || Cars.Num() == 0) return;
	const int32 Rows = 7;
	if (AnyKey(PC, {EKeys::Up, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up})) { MenuRow = (MenuRow + Rows - 1) % Rows; Sfx(TEXT("ui_move"), 0.5f); }
	if (AnyKey(PC, {EKeys::Down, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down})) { MenuRow = (MenuRow + 1) % Rows; Sfx(TEXT("ui_move"), 0.5f); }
	const int32 Step = AnyKey(PC, {EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right, EKeys::Gamepad_RightShoulder}) ? 1 : AnyKey(PC, {EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left, EKeys::Gamepad_LeftShoulder}) ? -1 : 0;
	if (Step != 0)
	{
		Sfx(TEXT("ui_move"), 0.6f, 1.2f);
		if (MenuRow == 0)
		{
			CarIdx = (CarIdx + Step + Cars.Num()) % Cars.Num();
			SpawnPlayer(Cars[CarIdx].Id, Spawns[SpawnIdx].DistCm);   // the new car arrives with its own model, engine and sound
		}
		else if (MenuRow == 1)
		{
			SpawnIdx = (SpawnIdx + Step + Spawns.Num()) % Spawns.Num();
			PlayerCar->ResetTo(Road->At(Spawns[SpawnIdx].DistCm, OgLanes::Offset(1)));
			Traffic->Populate(Spawns[SpawnIdx].DistCm);
		}
		else if (MenuRow == 2) { bNightSel = !bNightSel; NightTarget = bNightSel ? 1.f : 0.f; PlayerCar->SetHeadlights(bNightSel); }
		else if (MenuRow == 5) { if (!bCustomSize && Displays.Num() > 1) { DisplayIdx = (DisplayIdx + Step + Displays.Num()) % Displays.Num(); ApplyDisplay(); } }
		else if (MenuRow == 6) { QualityIdx = (QualityIdx + Step + UE_ARRAY_COUNT(GQuality)) % UE_ARRAY_COUNT(GQuality); ApplyDisplay(); }
		else if (MenuRow == 4) { PaintIdx = (PaintIdx + Step + UE_ARRAY_COUNT(GPaints)) % UE_ARRAY_COUNT(GPaints); PlayerCar->SetPaint(PaintColor()); }
		else { Density = (Density + Step + 3) % 3; Traffic->SetDensity(Density); Traffic->Populate(Spawns[SpawnIdx].DistCm); }
	}
	bMenuPad = PlayerCar->UsingPad() || (bMenuPad && !PC->WasInputKeyJustPressed(EKeys::AnyKey));
	for (const FKey& K : {EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Up, EKeys::Gamepad_LeftStick_Down, EKeys::Gamepad_LeftStick_Left, EKeys::Gamepad_LeftStick_Right, EKeys::Gamepad_FaceButton_Bottom}) if (PC->WasInputKeyJustPressed(K)) bMenuPad = true;
	for (const FKey& K : {EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right, EKeys::Enter, EKeys::W, EKeys::A, EKeys::D}) if (PC->WasInputKeyJustPressed(K)) bMenuPad = false;
	if (AnyKey(PC, {EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_Special_Right})) StartDrive();
}

void AOgGameMode::StartDrive()
{
	Phase = EOgPhase::Drive; PhaseTime = 0.f;
	if (FAudioDeviceHandle Audio = GetWorld()->GetAudioDevice()) Audio->SetTransientPrimaryVolume(1.f);
	SaveProfile();
	PlayerCar->SetFrozen(false);
	PlayerCar->SetCameraMode(0);
	PlayerCar->SetHeadlights(NightTarget > 0.5f);
	Traffic->ClearAround(Spawns[SpawnIdx].DistCm, 140 * 100.f);
	Score = 0.f; Multiplier = 1.f; ComboTime = 0.f; NearMisses = Overtakes = Chain = BestChain = Rank = 0;
	TopKmh = RunKm = KmAcc = 0.f; BestMult = 1.f; MultStep = SpeedClub = 0; SummaryTime = 0.f; SlowTime = 0.f;
	Popups.Reset();
	if (!bShots) { SetBanner(TEXT("DRIVE THE GAP"), Cyan); Sfx(TEXT("ui_start"), 0.8f); }
}

void AOgGameMode::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!PlayerCar) return;
	PhaseTime += Dt;
	TestScripts(Dt);

	// Day / night blend, street-light pool and the speed effects run in every phase.
	if (!FMath::IsNearlyEqual(Night, NightTarget))
	{
		Night = FMath::FInterpConstantTo(Night, NightTarget, Dt, bShots ? 5.f : 0.6f);
		Env->SetNight(Night);
	}
	if ((LampTimer -= Dt) <= 0.f)
	{
		LampTimer = 0.2f;
		TArray<FTransform> Heads;
		Road->NearestLamps(PlayerCar->GetActorLocation(), 28, Heads);
		Env->UpdateLampPool(Heads, Night);
	}
	Env->SetSpeed(FMath::Abs(PlayerCar->SpeedKmh()));
	if (FParse::Param(FCommandLine::Get(), TEXT("OgTrafficLog")))
	{
		// How often is the road ahead blocked across all three lanes? Logged every 5 s; -OgQuitAfter=<s> ends the run.
		static float Acc = 0.f, Blocked = 0.f, Total = 0.f, Worst = 0.f; static int32 Shot = 0;
		Acc += Dt; Total += Dt; if (Traffic->WorstWallM() > 0.f) Blocked += Dt; Worst = FMath::Max(Worst, Traffic->WorstWallM());
		if (Acc > 5.f)
		{
			Acc = 0.f;
			UE_LOG(LogTemp, Display, TEXT("OG WALL t=%.0f kmh=%.0f window=%.0fm walled %.1f%% of the time, worst shortfall %.0fm"), Total, PlayerCar->SpeedKmh(), Traffic->GapWindowM(), 100.f * Blocked / Total, Worst);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("traffic_%02d.png"), Shot++), true, false);
		}
		float QuitAfter = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("OgQuitAfter="), QuitAfter) && Total > QuitAfter) UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false);
	}

	Banner.Age += Dt;
	for (FOgPopup& Pp : Popups) Pp.Age += Dt;
	Popups.RemoveAll([](const FOgPopup& Pp) { return Pp.Age > 2.4f; });
	SummaryTime = FMath::Max(0.f, SummaryTime - Dt);

	if (Phase == EOgPhase::Boot) TickBoot(Dt);
	else if (Phase == EOgPhase::Menu) TickMenu(Dt);
	else TickDrive(Dt);
}

void AOgGameMode::TickDrive(float Dt)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && AnyKey(PC, {EKeys::N, EKeys::Gamepad_DPad_Right}))
	{
		NightTarget = NightTarget > 0.5f ? 0.f : 1.f;
		PlayerCar->SetHeadlights(NightTarget > 0.5f);
	}
	if (PC && AnyKey(PC, {EKeys::Tab, EKeys::Escape, EKeys::Gamepad_Special_Right}) && !bShots) { EndRun(TEXT("BACK TO THE GARAGE")); SummaryTime = 0.f; EnterMenu(); return; }

	const float Kmh = PlayerCar->SpeedKmh();
	// After a crash: a beat to take the hit, then the car is put back in its lane already rolling, untouchable for a moment.
	if (RecoverT > 0.f && (RecoverT -= Dt) <= 0.f)
	{
		const float S = Road->DistanceOf(PlayerCar->GetActorLocation());
		const int32 Lane = FMath::Clamp(FMath::RoundToInt((-PlayerCar->LateralM() - OgLanes::InnerEdge) / OgLanes::LaneWidth - 0.5f), 0, 2);
		PlayerCar->Recover(Road->At(S + 1500.f, OgLanes::Offset(Lane)), RecoverKmh, 2.6f);
		Traffic->ClearAround(S + 1500.f, 45 * 100.f);
		RecoverT = 0.f;
	}
	Traffic->SetGhost(PlayerCar->IsGhost());
	if (RecoverT <= 0.f) PreCrashKmh = FMath::FInterpTo(PreCrashKmh, FMath::Abs(Kmh), Dt, 3.f);
	if (RecoverT > 0.f) return;
	TopKmh = FMath::Max(TopKmh, Kmh);

	// Speed tier: the faster band you hold, the more everything is worth.
	const float Tier = Kmh >= 300.f ? 3.f : Kmh >= 250.f ? 2.f : Kmh >= 200.f ? 1.5f : 1.f;
	if (Tier > SpeedTier) AddPopup(FString::Printf(TEXT("SPEED BONUS  x%s"), Tier == 1.5f ? TEXT("1.5") : *FString::FromInt((int32)Tier)), Cyan, 1.1f);
	SpeedTier = Tier;

	// Speed points, scaled by the combo multiplier and the speed tier.
	if (Kmh > 80.f) Score += (Kmh - 80.f) * 0.6f * Multiplier * SpeedTier * Dt;

	// Clean distance: every kilometre covered at speed pays out.
	if (Kmh > 100.f)
	{
		RunKm += Kmh / 3600.f * Dt; KmAcc += Kmh / 3600.f * Dt;
		if (KmAcc >= 1.f)
		{
			KmAcc -= 1.f;
			const int32 Pts = FMath::RoundToInt(300.f * Multiplier);
			Score += Pts;
			AddPopup(FString::Printf(TEXT("CLEAN KM %d  +%d"), FMath::FloorToInt(RunKm), Pts), Lime);
		}
	}

	// Speed clubs: a one-off bonus the first time each mark is passed in a run.
	if (SpeedClub < UE_ARRAY_COUNT(GSpeedClubs) && Kmh >= GSpeedClubs[SpeedClub])
	{
		const int32 Pts = 1000 * (SpeedClub + 1) * (SpeedClub + 1);
		Score += Pts;
		SetBanner(FString::Printf(TEXT("%.0f KM/H CLUB  +%d"), GSpeedClubs[SpeedClub], Pts), Cyan);
		Sfx(TEXT("ui_combo"), 0.7f, 1.f + 0.1f * SpeedClub);
		++SpeedClub;
	}

	// Combo: near misses keep it alive; it drains once the timer runs out, and is lost outright by dawdling.
	ComboTime -= Dt;
	if (ComboTime <= 0.f)
	{
		Multiplier = FMath::Max(1.f, Multiplier - 0.35f * Dt);
		Chain = 0;
		while (MultStep > 0 && Multiplier < GMultSteps[MultStep - 1]) --MultStep;
	}
	SlowTime = Kmh < 50.f ? SlowTime + Dt : 0.f;
	if (SlowTime > 4.f && Multiplier > 1.f) { Multiplier = 1.f; MultStep = 0; Chain = 0; AddPopup(TEXT("TOO SLOW · COMBO LOST"), FLinearColor(1, .5f, .2f)); }

	// Rank: climbs with the run's score.
	while (Rank + 1 < NumRanks() && Score >= GRanks[Rank + 1].Score)
	{
		++Rank;
		SetBanner(FString::Printf(TEXT("RANK UP · %s"), GRanks[Rank].Name), Gold);
		Sfx(TEXT("ui_rank"), 0.9f);
	}

	// Fell off the world (e.g. jumped the parapet): put the car back.
	if (PlayerCar->GetActorLocation().Z < -500.f) { EndRun(TEXT("OFF THE ROAD")); ResetCarToRoad(true); }
}

void AOgGameMode::HandlePass(const FOgPass& E)
{
	if (Phase != EOgPhase::Drive || RecoverT > 0.f || PlayerCar->IsGhost()) return;
	++Overtakes;
	if (E.ClearM < 1.8f) Sfx(TEXT("whoosh"), FMath::Clamp(E.RelKmh / 160.f, 0.25f, 1.f) * (E.bNear ? 1.f : 0.5f), FMath::FRandRange(0.9f, 1.15f));
	if (!E.bNear)
	{
		Score += 30.f * (1.f + E.RelKmh / 100.f) * Multiplier * SpeedTier;   // a plain overtake: small change, no fanfare
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const float Closeness = FMath::Clamp(1.1f - E.ClearM, 0.f, 1.1f);
	const int32 Pts = FMath::RoundToInt(120.f * (1.f + E.RelKmh / 60.f) * (1.f + Closeness * 1.5f) * Multiplier * SpeedTier);
	Score += Pts;
	++NearMisses;
	const bool bInsane = E.ClearM < 0.25f;
	AddPopup(FString::Printf(TEXT("%s  %s  +%s"), bInsane ? TEXT("INSANE") : E.ClearM < 0.6f ? TEXT("CLOSE CALL") : TEXT("NEAR MISS"), *E.Type.ToString().ToUpper(), *FText::AsNumber(Pts).ToString()),
		bInsane ? Hot : Gold, bInsane ? 1.25f : 1.f);
	Sfx(TEXT("ui_near"), 0.55f, FMath::Min(1.f + Chain * 0.08f, 1.8f));

	// Chain: near misses in quick succession pay a growing bonus.
	Chain = (Now - LastNearTime < 2.2f) ? Chain + 1 : 1;
	BestChain = FMath::Max(BestChain, Chain);
	if (Chain >= 2)
	{
		static const TCHAR* Names[] = {TEXT("DOUBLE"), TEXT("TRIPLE"), TEXT("QUAD"), TEXT("PENTA"), TEXT("RAMPAGE")};
		const int32 Bonus = FMath::RoundToInt(150.f * Chain * Multiplier);
		Score += Bonus;
		AddPopup(FString::Printf(TEXT("%s  x%d CHAIN  +%s"), Names[FMath::Min(Chain - 2, 4)], Chain, *FText::AsNumber(Bonus).ToString()), Pink, 1.15f);
	}
	// Threading the needle: one on the left and one on the right, almost together.
	if (Now - LastNearTime < 0.75f && LastNearSide * E.Side < 0.f)
	{
		const int32 Bonus = FMath::RoundToInt(600.f * Multiplier);
		Score += Bonus;
		SetBanner(FString::Printf(TEXT("THREADED THE NEEDLE  +%s"), *FText::AsNumber(Bonus).ToString()), Pink);
		Sfx(TEXT("ui_combo"), 0.8f, 1.2f);
	}
	LastNearTime = Now; LastNearSide = E.Side;

	// Multiplier, with a fanfare each time it crosses a step.
	Multiplier = FMath::Min(MaxMultiplier, Multiplier + (E.ClearM < 0.35f ? 0.75f : 0.5f));
	BestMult = FMath::Max(BestMult, Multiplier);
	ComboTime = ComboSeconds;
	while (MultStep < UE_ARRAY_COUNT(GMultSteps) && Multiplier >= GMultSteps[MultStep])
	{
		const bool bMax = GMultSteps[MultStep] >= MaxMultiplier;
		SetBanner(bMax ? FString(TEXT("MAX COMBO  x10")) : FString::Printf(TEXT("COMBO  x%.0f"), GMultSteps[MultStep]), bMax ? Hot : Gold);
		Sfx(TEXT("ui_combo"), 0.8f, 1.f + 0.12f * MultStep);
		++MultStep;
	}
}

void AOgGameMode::HandleCrash(AActor* Other, float ImpactKmh)
{
	UE_LOG(LogTemp, Display, TEXT("OG CRASH other=%s impact=%.0f"), Other ? *Other->GetName() : TEXT("none"), ImpactKmh);
	if (Phase != EOgPhase::Drive) return;
	if (ImpactKmh < 0.f)   // R pressed
	{
		EndRun(TEXT("RESET"));
		ResetCarToRoad(true);
		return;
	}
	if (!(Other && Other->ActorHasTag(TEXT("Traffic"))))
	{
		// A wall: the car scrapes along and keeps going. It costs the combo, not the run.
		if (Multiplier > 1.f || Chain > 0) AddPopup(TEXT("WALL · COMBO LOST"), FLinearColor(1, .5f, .2f));
		Multiplier = 1.f; MultStep = 0; Chain = 0; ComboTime = 0.f;
		return;
	}
	if (RecoverT > 0.f) return;   // already tumbling from this crash
	if (ImpactKmh < 30.f)
	{
		// A touch, not a crash: trading paint costs the combo and nothing else.
		if (Multiplier > 1.f || Chain > 0) AddPopup(TEXT("CONTACT · COMBO LOST"), FLinearColor(1, .5f, .2f));
		Multiplier = 1.f; MultStep = 0; Chain = 0; ComboTime = 0.f;
		return;
	}
	RecoverKmh = FMath::Clamp(FMath::Max(PreCrashKmh, FMath::Abs(PlayerCar->SpeedKmh())) * 0.62f, 110.f, 170.f);
	EndRun(TEXT("CRASHED"));
	RecoverT = 0.75f;   // long enough to see and feel the hit, then straight back into it
}

void AOgGameMode::EndRun(const FString& Why)
{
	if (Score > 0.f || Multiplier > 1.f)
	{
		Summary = {Why, RankName(Rank), Score, TopKmh, RunKm, BestMult, NearMisses, BestChain, Overtakes, Score > Best && Score > 500.f};
		SummaryTime = Score > 500.f ? 4.5f : 0.f;
		Lifetime += Score;
		if (Score > Best) Best = Score;
		if (Summary.bNewBest) { Sfx(TEXT("ui_rank"), 1.f, 1.1f); }
		SaveProfile();
	}
	Score = 0.f; Multiplier = 1.f; ComboTime = 0.f;
	NearMisses = Overtakes = Chain = BestChain = Rank = 0; MultStep = SpeedClub = 0;
	TopKmh = RunKm = KmAcc = 0.f; BestMult = 1.f; SpeedTier = 1.f;
	Popups.Reset(); Banner.Age = 99.f;
}

void AOgGameMode::ResetCarToRoad(bool bClearTraffic)
{
	const float S = Road->DistanceOf(PlayerCar->GetActorLocation());
	FTransform T = Road->At(S, OgLanes::Offset(2));
	PlayerCar->ResetTo(T);
	if (bClearTraffic) Traffic->ClearAround(S, 80 * 100.f);
}

// ---------------------------------------------------------------- scripted test runs

void AOgGameMode::TestTour(float Dt)
{
	// -OgTour: walks the whole front end by itself and photographs it: loader, menu, a car change, then a drive with
	// scoring events injected so the score effects can be checked without a human at the wheel.
	struct FStep { float At; int32 Act; const TCHAR* Shot; };
	static const FStep Steps[] = {
		{1.3f, 0, TEXT("tour_loader_a")}, {3.0f, 0, TEXT("tour_loader_b")}, {6.2f, 0, TEXT("tour_menu")}, {6.6f, 1, nullptr}, {9.0f, 0, TEXT("tour_menu_car2")},
		{9.3f, 2, nullptr}, {9.6f, 3, nullptr}, {11.5f, 0, TEXT("tour_menu_day")}, {11.8f, 4, nullptr}, {12.4f, 0, TEXT("tour_go")}, {19.f, 5, nullptr}, {19.5f, 0, TEXT("tour_score_a")},
		{20.2f, 6, nullptr}, {20.6f, 0, TEXT("tour_score_b")}, {22.f, 7, nullptr}, {22.5f, 0, TEXT("tour_rank")}, {26.f, 9, nullptr}, {26.8f, 0, TEXT("tour_speed")}, {30.f, 8, nullptr}, {31.2f, 0, TEXT("tour_summary")}, {34.f, 10, nullptr},
	};
	static int32 Idx = 0; static float T = 0.f;
	T += Dt;
	if (Phase == EOgPhase::Drive && Idx > 9) { PlayerCar->SetAutopilot(Road, OgLanes::Offset(0), Idx >= 17 ? 300.f : 210.f); }
	if (Idx >= UE_ARRAY_COUNT(Steps) || T < Steps[Idx].At) return;
	const FStep& S = Steps[Idx++];
	if (S.Shot) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / (FString(S.Shot) + TEXT(".png")), true, false); UE_LOG(LogTemp, Display, TEXT("OG TOUR shot %s phase=%d %s"), S.Shot, (int32)Phase, *PlayerCar->DebugLine()); }
	auto Near = [&](float Clear, float Side) { FOgPass E; E.ClearM = Clear; E.RelKmh = 130.f; E.Type = TEXT("Truck"); E.Side = Side; E.bNear = true; HandlePass(E); };
	switch (S.Act)
	{
	case 1: if (Cars.Num() > 1) { CarIdx = (CarIdx + 1) % Cars.Num(); SpawnPlayer(Cars[CarIdx].Id, Spawns[SpawnIdx].DistCm); } break;
	case 2: SpawnIdx = 3 % Spawns.Num(); MenuRow = 1; PlayerCar->ResetTo(Road->At(Spawns[SpawnIdx].DistCm, OgLanes::Offset(1))); Traffic->Populate(Spawns[SpawnIdx].DistCm); break;
	case 3: bNightSel = false; NightTarget = 0.f; MenuRow = 2; PlayerCar->SetHeadlights(false); break;
	case 4: StartDrive(); Traffic->SetDensity(0); break;
	case 5: Near(0.5f, -1.f); Near(0.2f, 1.f); break;
	case 6: for (int32 k = 0; k < 6; ++k) Near(0.3f, k % 2 ? 1.f : -1.f); break;
	case 7: Score += 16000.f; break;
	case 8: HandleCrash(Traffic, 80.f); break;
	case 9: for (int32 k = 0; k < 12; ++k) Near(0.2f, -1.f); break;
	case 10: UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); break;
	default: break;
	}
}

void AOgGameMode::TestShots(float Dt)
{
	// Scripted look at the game for verification: screenshots from several cameras, night then day, then quit.
	struct FShot { float At; int32 Cam; float Night; const TCHAR* Name; };
	static const FShot Shots[] = {
		{3.6f, 0, 0.f, TEXT("launch")}, {6.f, 4, 0.f, TEXT("day_side_wheels")}, {6.6f, 1, 0.f, TEXT("slide_far")}, {9.f, 0, 1.f, TEXT("night_chase")}, {13.f, 1, 1.f, TEXT("night_far")}, {17.f, 2, 1.f, TEXT("night_cockpit")},
		{21.f, 3, 1.f, TEXT("night_bumper")}, {32.f, 0, 0.f, TEXT("day_chase")}, {36.f, 1, 0.f, TEXT("day_far")},
	};
	ShotClock += Dt;
	{
		static float FpsAcc = 0.f; static int32 Frames = 0;
		FpsAcc += Dt; ++Frames;
		if (FpsAcc > 2.f)
		{
			UE_LOG(LogTemp, Display, TEXT("OG FPS %.1f game=%.1fms render=%.1fms rhi=%.1fms gpu=%.1fms"), Frames / FpsAcc,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
				FPlatformTime::ToMilliseconds(GRHIThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			FpsAcc = 0.f; Frames = 0;
			static int32 FpsLogs = 0;
			if (++FpsLogs == 3 && FParse::Param(FCommandLine::Get(), TEXT("OgProfileGPU"))) GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
		}
	}
	if (ShotIndex >= UE_ARRAY_COUNT(Shots))
	{
		if (ShotClock > Shots[UE_ARRAY_COUNT(Shots) - 1].At + 3.f) UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false);
		return;
	}
	const FShot& S = Shots[ShotIndex];
	if (ShotClock > S.At - 2.5f) { PlayerCar->SetCameraMode(S.Cam); NightTarget = S.Night; PlayerCar->SetHeadlights(S.Night > 0.5f); }
	if (ShotClock > S.At)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("%02d_%s.png"), ShotIndex, S.Name), false, false);
		UE_LOG(LogTemp, Display, TEXT("OG SHOT %s speed=%.0f score=%.0f near=%d mult=%.1f"), S.Name, PlayerCar->SpeedKmh(), Score, NearMisses, Multiplier);
		++ShotIndex;
	}
}

void AOgGameMode::TestScripts(float Dt)
{
	if (bTour) TestTour(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("OgBurnout")))
	{
		// Smoke / skid-mark check: traction-control-off launch, then a handbrake turn at speed.
		static float T = 0.f; T += Dt;
		PlayerCar->SetManualInputs(true);
		PlayerCar->SetInputs(T < 5.2f ? 1.f : 0.f, 0.f, T > 5.2f && T < 5.6f ? 0.6f : 0.f);   // launch with wheelspin, then a handbrake turn at speed
		PlayerCar->SetHandbrake(T > 5.3f ? 1.f : 0.f);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("OgPadTest")))
	{
		// Controller check: asks whoever is at the machine to move everything, and logs what actually arrived.
		static float T = 0.f, Mx[6] = {0, 0, 0, 0, 0, 0}; static TSet<FString> Seen;
		T += Dt;
		Banner.Text = TEXT("CONTROLLER TEST  ·  MOVE BOTH STICKS, SQUEEZE TRIGGERS, PRESS EVERY BUTTON"); Banner.Color = Gold; Banner.Age = 0.6f;
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			const FKey Axes[6] = {EKeys::Gamepad_LeftX, EKeys::Gamepad_LeftY, EKeys::Gamepad_RightX, EKeys::Gamepad_RightY, EKeys::Gamepad_LeftTriggerAxis, EKeys::Gamepad_RightTriggerAxis};
			for (int32 i = 0; i < 6; ++i) Mx[i] = FMath::Max(Mx[i], FMath::Abs(PC->GetInputAnalogKeyState(Axes[i])));
			TArray<FKey> All; EKeys::GetAllKeys(All);
			for (const FKey& K : All) if (K.IsGamepadKey() && !K.IsAnalog() && PC->WasInputKeyJustPressed(K)) Seen.Add(K.ToString());
		}
		if (T > 22.f)
		{
			UE_LOG(LogTemp, Display, TEXT("OG PADTEST attached=%d"), FSlateApplication::IsInitialized() && FSlateApplication::Get().IsGamepadAttached() ? 1 : 0);
			UE_LOG(LogTemp, Display, TEXT("OG PADTEST sticks LX %.2f LY %.2f RX %.2f RY %.2f, triggers L %.2f R %.2f, buttons: %s"), Mx[0], Mx[1], Mx[2], Mx[3], Mx[4], Mx[5], Seen.Num() ? *FString::Join(Seen.Array(), TEXT(" ")) : TEXT("none"));
			UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("OgBrakeTest")) && Phase == EOgPhase::Drive)
	{
		// Brake-lamp check: up to 130, one photo off the brakes, one hard on them, measured stop, quit.
		static float T = 0.f, Mark = -1.f, From = 0.f; static FVector At; static int32 St = 0;
		T += Dt; PlayerCar->SetManualInputs(true); PlayerCar->SetAutopilot(Road, OgLanes::Offset(1), 0.f);
		const float K = PlayerCar->SpeedKmh();
		auto Shot = [&](const TCHAR* N) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / (FString(N) + TEXT("_") + Cars[CarIdx].Id + TEXT(".png")), false, false); };
		if (St == 0) { PlayerCar->SetInputs(1, 0, 9); if (K > 130.f) { St = 1; Mark = T; Shot(TEXT("lamps_off")); } }
		else if (St == 1) { PlayerCar->SetInputs(0.3f, 0, 9); if (T - Mark > 0.5f) { St = 2; Mark = T; From = K; At = PlayerCar->GetActorLocation(); } }
		else if (St == 2) { PlayerCar->SetInputs(0, 1, 9); if (T - Mark > 0.5f) { St = 3; Shot(TEXT("lamps_brake")); } }
		else { PlayerCar->SetInputs(0, 1, 9); if (K < 1.f) { UE_LOG(LogTemp, Display, TEXT("OG BRAKETEST %s %.0f-0 km/h in %.1f m"), *Cars[CarIdx].Id, From, FVector::Dist2D(At, PlayerCar->GetActorLocation()) / 100.f); UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); } }
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("OgLaneDebug")) && Phase == EOgPhase::Drive)
	{
		// Draws where the code believes the lane centres (green), lane edges (white) and the car's own centre (red) are.
		const float PS = Road->DistanceOf(PlayerCar->GetActorLocation());
		for (float D = -1000.f; D < 9000.f; D += 500.f)
		{
			for (int32 i = 0; i < 3; ++i) DrawDebugLine(GetWorld(), Road->At(PS + D, OgLanes::Offset(i)).GetLocation() + FVector(0, 0, 8), Road->At(PS + D + 500.f, OgLanes::Offset(i)).GetLocation() + FVector(0, 0, 8), FColor::Green, false, -1.f, 0, 6.f);
			for (float E : {-0.9f, -4.4f, -7.9f, -11.4f}) DrawDebugLine(GetWorld(), Road->At(PS + D, E).GetLocation() + FVector(0, 0, 8), Road->At(PS + D + 500.f, E).GetLocation() + FVector(0, 0, 8), FColor::White, false, -1.f, 0, 3.f);
		}
		const FVector P = PlayerCar->GetActorLocation();
		DrawDebugLine(GetWorld(), P + FVector(0, 0, 10), P + PlayerCar->GetActorForwardVector() * 1500.f + FVector(0, 0, 10), FColor::Red, false, -1.f, 0, 8.f);
	}
	float HandsKmh = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("OgHandsOff="), HandsKmh) && Phase == EOgPhase::Drive)
	{
		// Nobody steering: does the car keep its place in the lane round the whole loop? Logs the drift every 5 s.
		static float T = 0.f, Lat0 = 0.f, Worst = 0.f, LogT = 0.f; static bool bSet = false;
		T += Dt; PlayerCar->SetManualInputs(true);
		const float K = PlayerCar->SpeedKmh();
		PlayerCar->SetInputs(FMath::Clamp((HandsKmh - K) * 0.2f + 0.4f, 0.f, 1.f), 0.f, 0.f);
		if (!bSet && K > HandsKmh - 5.f) { bSet = true; Lat0 = PlayerCar->LateralM(); }
		if (bSet) Worst = FMath::Max(Worst, FMath::Abs(PlayerCar->LateralM() - Lat0));
		if ((LogT += Dt) > 5.f) { LogT = 0.f; UE_LOG(LogTemp, Display, TEXT("OG HANDSOFF t=%.0f %.0f km/h, now %.2f m from where it started, worst %.2f m, heading %.2f deg"), T, K, bSet ? PlayerCar->LateralM() - Lat0 : 0.f, Worst, FMath::RadiansToDegrees(PlayerCar->RoadRelRad())); }
		float QuitAfter = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("OgQuitAfter="), QuitAfter) && T > QuitAfter) UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false);
	}
	float BotKmh = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("OgBot="), BotKmh) && Phase == EOgPhase::Drive)
	{
		// A stand-in for a player on a keyboard: full-or-nothing steering keys pressed a reaction time late, eyes on the
		// three lanes ahead. It reports how the run went, so traffic and steering can be judged together without a human.
		static float T = 0.f, React = 0.f, Held = 0.f, LogT = 0.f, LastLat = 0.f, KmhSum = 0.f, Blocked = 0.f; static int32 BotLane = 1, Crashes = 0, Walls = 0, Frames = 0; static bool bHooked = false;
		if (!bHooked) { bHooked = true; PlayerCar->OnCrash.AddLambda([](AActor* O, float Kmh) { if (Kmh > 0.f) { if (O) ++Crashes; else ++Walls; } }); }
		T += Dt; ++Frames; PlayerCar->SetManualInputs(true);
		const float K = PlayerCar->SpeedKmh(), Lat = PlayerCar->LateralM(), LatV = (Lat - LastLat) / FMath::Max(Dt, 1e-3f); LastLat = Lat;
		KmhSum += K * Dt;
		const float PS = Road->DistanceOf(PlayerCar->GetActorLocation());
		float FreeM[3], Vk[3];
		for (int32 i = 0; i < 3; ++i) FreeM[i] = Traffic->FreeAhead(PS, OgLanes::Offset(i), 1.0f, 400.f, Vk[i]);
		const int32 Cur = FMath::Clamp(FMath::RoundToInt((-Lat - OgLanes::InnerEdge) / OgLanes::LaneWidth - 0.5f), 0, 2);
		// Decide a few times a second, like a person: stay if the lane is open far enough, otherwise the best lane next door.
		if ((React -= Dt) <= 0.f)
		{
			React = 0.16f;
			auto Need = [&](int32 i) { return FMath::Max(0.f, K - Vk[i]) / 3.6f * 2.3f + 12.f; };
			if (FreeM[BotLane] < Need(BotLane) || BotLane != Cur)
			{
				int32 Pick = Cur; float BestScore = FreeM[Cur] - Need(Cur);
				for (int32 i = FMath::Max(0, Cur - 1); i <= FMath::Min(2, Cur + 1); ++i) { const float Sc = FreeM[i] - Need(i) - (i != Cur ? 6.f : 0.f); if (Sc > BestScore) { BestScore = Sc; Pick = i; } }
				if (BotLane == Cur || FreeM[BotLane] < Need(BotLane) * 0.6f) BotLane = Pick;
			}
			const float Err = OgLanes::Offset(BotLane) - (Lat + LatV * 0.38f);   // where the car will be once it has straightened
			Held = FMath::Abs(Err) > 0.45f ? FMath::Sign(Err) : 0.f;
		}
		// Pedals: flat out to the target speed; brake only when every way through is shut.
		const float Closing = FMath::Max(0.f, K - Vk[Cur]) / 3.6f;
		const bool bShut = FreeM[Cur] < Closing * 1.1f + 6.f && FreeM[BotLane] < Closing * 1.1f + 6.f;
		if (bShut) Blocked += Dt;
		PlayerCar->SetInputs(bShut ? 0.f : FMath::Clamp((BotKmh - K) * 0.2f + 0.4f, 0.f, 1.f), bShut ? 1.f : 0.f, Held);
		if ((LogT += Dt) > 10.f)
		{
			LogT = 0.f;
			UE_LOG(LogTemp, Display, TEXT("OG BOTPOS lane %d target %.2f m, car at %.2f m (room to median %.2f, to parapet %.2f), heading %.2f deg"), BotLane, OgLanes::Offset(BotLane), Lat, PlayerCar->RoomRight(), PlayerCar->RoomLeft(), FMath::RadiansToDegrees(PlayerCar->RoadRelRad()));
			UE_LOG(LogTemp, Display, TEXT("OG BOT t=%.0f avg %.0f km/h, traffic crashes %d, wall hits %d, braking for a shut road %.1f%% of the time, score %.0f x%.1f near %d, fps %.0f (game %.1f ms, render %.1f ms, gpu %.1f ms)"), T, KmhSum / T, Crashes, Walls, 100.f * Blocked / T, Score, Multiplier, NearMisses, Frames / T,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
		}
		float QuitAfter = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("OgQuitAfter="), QuitAfter) && T > QuitAfter) UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false);
		{ static bool bCamSet = false; int32 Cam = 0; if (!bCamSet && T > 1.f && FParse::Value(FCommandLine::Get(), TEXT("OgCam="), Cam)) { bCamSet = true; PlayerCar->SetCameraMode(Cam); } }
		static bool bSized = false;
		if (!bSized && T > 6.f && GEngine->GameViewport && GEngine->GameViewport->Viewport) { bSized = true; const FIntPoint V = GEngine->GameViewport->Viewport->GetSizeXY(); FVector2D Wn(0, 0); if (GEngine->GameViewport->GetWindow().IsValid()) Wn = GEngine->GameViewport->GetWindow()->GetSizeInScreen(); const FVector2D Wp = GEngine->GameViewport->GetWindow().IsValid() ? GEngine->GameViewport->GetWindow()->GetPositionInScreen() : FVector2D(0, 0); UE_LOG(LogTemp, Display, TEXT("OG VIEWPORT %dx%d window %.0fx%.0f at %.0f,%.0f inset %.0f"), V.X, V.Y, Wn.X, Wn.Y, Wp.X, Wp.Y, BottomInset()); }
		static bool bProfiled = false;
		if (!bProfiled && T > 22.f && FParse::Param(FCommandLine::Get(), TEXT("OgProfileGPU"))) { bProfiled = true; GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); }
		float ShotEvery = 0.f; static float ShotT = 0.f; static int32 ShotN = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("OgShotEvery="), ShotEvery) && (ShotT += Dt) > ShotEvery) { ShotT = 0.f; FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("bot_%03d.png"), ShotN++), true, false); }
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("OgKeys")))
	{
		// Drives like someone on a keyboard: holds speed, then presses a steering key for a set time and lets go.
		// Logs where the car ends up, how long it takes to be straight again, and whether it ever slid.
		struct FKeyTest { float Kmh, Hold, Dir, Hold2; };   // Hold2 > 0: immediately followed by the opposite key (a flick back)
		static const FKeyTest Tests[] = {{120, .1f, 1, 0}, {120, .5f, -1, 0}, {200, .08f, 1, 0}, {200, .2f, -1, 0}, {200, .45f, 1, 0}, {200, .8f, -1, 0}, {200, 0.f, 1, 0}, {200, 3.f, -1, 0},
			{270, 0.f, -1, 0}, {270, .45f, 1, 0}, {270, .5f, -1, .5f}};
		static int32 Idx = 0, St = 0; static float T = 0.f, Lat0 = 0, Peak = 0, Settle = 0, SlideMax = 0, T50 = -1, YawMax = 0, LogT = 0, AtRel = 0;
		T += Dt; PlayerCar->SetManualInputs(true);
		const float K = PlayerCar->SpeedKmh();
		if (Idx >= UE_ARRAY_COUNT(Tests)) { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); return; }
		const FKeyTest& Q = Tests[Idx];
		const float Cruise = FMath::Clamp((Q.Kmh - K) * 0.3f + 0.5f, 0.f, 1.f);
		if (St == 0)
		{
			if (T < 0.1f) PlayerCar->SetAutopilot(Road, OgLanes::Offset(1), 0.f);
			PlayerCar->SetInputs(Cruise, 0, 9);
			if ((FMath::Abs(K - Q.Kmh) < 3.f && T > 2.5f && FMath::Abs(PlayerCar->LateralM() - OgLanes::Offset(1)) < 0.12f && FMath::Abs(PlayerCar->RoadRelRad()) < 0.002f) || T > 40.f) { St = 1; T = 0.f; Lat0 = PlayerCar->LateralM(); Peak = 0; Settle = 0; SlideMax = 0; T50 = -1; YawMax = 0; }
		}
		else
		{
			const float In = T < Q.Hold ? Q.Dir : T < Q.Hold + Q.Hold2 ? -Q.Dir : 0.f;
			PlayerCar->SetInputs(Cruise, 0, In);
			const float Moved = (PlayerCar->LateralM() - Lat0) * Q.Dir;
			Peak = FMath::Max(Peak, Moved);
			if (T <= Q.Hold) AtRel = Moved;
			if (T50 < 0 && Moved > 3.5f) T50 = T;
			const float RelDeg = FMath::RadiansToDegrees(PlayerCar->RoadRelRad());
			if (T > Q.Hold + Q.Hold2 && FMath::Abs(RelDeg) > 0.35f) Settle = T - Q.Hold - Q.Hold2;
			YawMax = FMath::Max(YawMax, FMath::Abs(RelDeg));
			SlideMax = FMath::Max(SlideMax, PlayerCar->SlideNow());
			if ((LogT += Dt) > 0.1f && Idx == 4) { LogT = 0; UE_LOG(LogTemp, Display, TEXT("OG KEYLOG t=%.2f in=%.0f moved=%.2f rel=%.2fdeg %s"), T, In, Moved, RelDeg, *PlayerCar->DebugLine()); }
			if (T > Q.Hold + Q.Hold2 + 2.6f)
			{
				UE_LOG(LogTemp, Display, TEXT("OG KEYS %3.0f km/h hold %.2fs%s: %.2f m at release, ends %.2f m (peak %.2f), one lane at %.2fs, straight %.2fs after release, max angle %.1f deg, slide %.2f, wall room L%.1f R%.1f"),
					Q.Kmh, Q.Hold, Q.Hold2 > 0 ? TEXT("+flick") : TEXT(""), AtRel, Moved, Peak, T50, Settle, YawMax, SlideMax, PlayerCar->RoomLeft(), PlayerCar->RoomRight());
				++Idx; St = 0; T = 0.f;
			}
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("OgDyno")))
	{
		// Scripted performance run: launch to 300, brake to a stop, then a lane change and a hard swerve at 200. Logged at 20 Hz.
		static float T = 0.f, Mark = 0.f, T100 = -1, T200 = -1, T300 = -1, BrakeFrom = 0, BrakeS = 0, VMax = 0, LatMax = 0; static int32 DynoPhase = 0; static float LogT = 0.f;
		static FVector BrakeAt;
		T += Dt; PlayerCar->SetManualInputs(true); if (DynoPhase == 0) PlayerCar->SetAutopilot(Road, OgLanes::Offset(1), 0.f);
		const float K = PlayerCar->SpeedKmh();
		VMax = FMath::Max(VMax, K);
		if (DynoPhase == 0) { PlayerCar->SetInputs(0, 0, 9); if (T > 1.5f) { DynoPhase = 1; Mark = T; } }
		else if (DynoPhase == 1)
		{
			PlayerCar->SetInputs(1, 0, 9);
			if (T100 < 0 && K >= 100) T100 = T - Mark;
			if (T200 < 0 && K >= 200) T200 = T - Mark;
			if (T300 < 0 && K >= 300) T300 = T - Mark;
			if (K >= 300 || T - Mark > 45) { DynoPhase = 2; BrakeAt = PlayerCar->GetActorLocation(); BrakeFrom = K; }
		}
		else if (DynoPhase == 2)
		{
			PlayerCar->SetInputs(0, 1, 9);
			if (K < 1.f) { BrakeS = FVector::Dist2D(BrakeAt, PlayerCar->GetActorLocation()) / 100.f; DynoPhase = 3; Mark = T;
				UE_LOG(LogTemp, Display, TEXT("OG DYNO 0-100=%.2fs 0-200=%.2fs 0-300=%.2fs vmax=%.0f brake %.0f-0 in %.0fm"), T100, T200, T300, VMax, BrakeFrom, BrakeS); }
		}
		else if (DynoPhase >= 3)
		{
			// Keyboard-style steering taps at 200 and 280 km/h: 0.2 s tap right, 0.5 s hold left. Reports how far the car moves
			// sideways and whether it ends up straight.
			static const float Speeds[2] = {200.f, 270.f}; static int32 Run = 0; static float Lat0 = 0, LatPeak = 0, AyPeak = 0; static int32 Step = 0;
			const float Target = Speeds[Run];
			const float Cruise = FMath::Clamp((Target - K) * 0.3f + 0.55f, 0.f, 1.f);
			auto Lat = [&]() { const float D = Road->DistanceOf(PlayerCar->GetActorLocation()); const FTransform RT = Road->At(D, 0); return (float)FVector::DotProduct(PlayerCar->GetActorLocation() - RT.GetLocation(), RT.GetRotation().GetRightVector()) / 100.f; };
			const float U = T - Mark;
			if (DynoPhase == 3) { PlayerCar->SetInputs(Cruise, 0, 9); if ((FMath::Abs(K - Target) < 4.f && U > 3.f) || U > 40.f) { DynoPhase = 4; Mark = T; Lat0 = Lat(); LatPeak = 0; Step = 0; } }
			else
			{
				const float Hold = Step == 0 ? 0.25f : 0.5f, Dir = Step == 0 ? 1.f : -1.f;
				PlayerCar->SetInputs(Cruise, 0, U < Hold ? Dir : 0.f);
				LatPeak = FMath::Max(LatPeak, FMath::Abs(Lat() - Lat0));
				if (U > 3.f)
				{
					UE_LOG(LogTemp, Display, TEXT("OG TAP %.0f km/h hold %.1fs: moved %.2f m (peak %.2f m), now %s"), Target, Hold, Lat() - Lat0, LatPeak, *PlayerCar->DebugLine());
					if (++Step > 1) { Step = 0; if (++Run > 1) UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); DynoPhase = 3; Run = FMath::Min(Run, 1); }
					Mark = T; Lat0 = Lat(); LatPeak = 0;
					if (DynoPhase == 3) PlayerCar->SetAutopilot(Road, OgLanes::Offset(1), 0.f);
				}
			}
		}
		if ((LogT += Dt) > (DynoPhase == 4 ? 0.05f : 0.5f)) { LogT = 0; UE_LOG(LogTemp, Display, TEXT("OG DYNO p%d t=%.2f %s"), DynoPhase, T, *PlayerCar->DebugLine()); }
	}
	if (bShots)
	{
		{
			static float Early = 0.f; static int32 Logged = 0;
			Early += Dt;
			if (Early < 2.5f && Early > Logged * 0.1f)
			{
				++Logged;
				if (Logged == 5)
				{
					TArray<FOverlapResult> Ov;
					FCollisionQueryParams Q; Q.AddIgnoredActor(PlayerCar);
					GetWorld()->OverlapMultiByObjectType(Ov, PlayerCar->GetActorLocation(), FQuat::Identity, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeBox(FVector(400, 300, 300)), Q);
					for (const FOverlapResult& O : Ov) UE_LOG(LogTemp, Display, TEXT("OG OVERLAP %s / %s (%s)"), O.GetActor() ? *O.GetActor()->GetName() : TEXT("-"), O.GetComponent() ? *O.GetComponent()->GetName() : TEXT("-"), O.GetComponent() ? *O.GetComponent()->GetClass()->GetName() : TEXT("-"));
					UE_LOG(LogTemp, Display, TEXT("OG OVERLAP count %d"), Ov.Num());
				}
				UE_LOG(LogTemp, Display, TEXT("OG EARLY t=%.2f loc=%s rot=%s vel=%s"), Early, *PlayerCar->GetActorLocation().ToString(), *PlayerCar->GetActorRotation().ToString(), *PlayerCar->GetVelocity().ToString());
			}
		}
		TestShots(Dt);
		static float Acc = 0.f;
		if ((Acc += Dt) > 0.5f)
		{
			Acc = 0.f;
			UE_LOG(LogTemp, Display, TEXT("OG CAR t=%.1f %s"), ShotClock, *PlayerCar->DebugLine());
		}
	}
}
