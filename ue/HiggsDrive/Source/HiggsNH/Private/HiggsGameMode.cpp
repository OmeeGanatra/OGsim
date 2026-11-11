#include "HiggsGameMode.h"
#include "HiggsRoad.h"
#include "HiggsTraffic.h"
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
#include "HiggsCar.h"
#include "HiggsHUD.h"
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

// ------------------------------------------------------------------------------------------------ environment

AHiggsEnvironment::AHiggsEnvironment()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunMoon"));
	Sun->SetupAttachment(RootComponent);
	Sun->SetAtmosphereSunLight(true);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetDynamicShadowDistanceMovableLight(25000.f);
	Sun->DynamicShadowCascades = 4;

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
	const bool bHigh = FParse::Param(FCommandLine::Get(), TEXT("HiggsHigh"));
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
	S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.16f, 1.16f, 1.16f, 1.f);
	S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.2f, 1.18f, 1.14f, 1.f);
	S.bOverride_ColorGain = true; S.ColorGain = FVector4(1.02f, 1.0f, 0.97f, 1.f);
	S.bOverride_ColorGainShadows = true; S.ColorGainShadows = FVector4(0.96f, 0.99f, 1.05f, 1.f);
	S.bOverride_LocalExposureHighlightContrastScale = true; S.LocalExposureHighlightContrastScale = 1.0f;
	S.bOverride_LocalExposureShadowContrastScale = true; S.LocalExposureShadowContrastScale = 0.9f;
	S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.0f;
	S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.6f;
	S.bOverride_ReflectionMethod = true; S.ReflectionMethod = bHigh ? EReflectionMethod::Lumen : EReflectionMethod::ScreenSpace;

	Mpc = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Higgs/Materials/MPC_Higgs.MPC_Higgs"));
}

void AHiggsEnvironment::SetNight(float N)
{
	// Sun high and white by day; by night a cool low moon, orange city glow in the haze (Mumbai sodium skyglow).
	const float Day = 1.f - N;
	Sun->SetWorldRotation(FRotator(FMath::Lerp(-42.f, -28.f, N), FMath::Lerp(120.f, 210.f, N), 0));
	Sun->SetIntensity(FMath::Lerp(0.35f, 9.5f, Day));
	Sun->SetLightColor(FMath::Lerp(FLinearColor(1.f, 0.96f, 0.9f), FLinearColor(0.55f, 0.65f, 1.f), N));
	Sky->SetIntensity(FMath::Lerp(1.7f, 0.6f, N));   // no Lumen bounce in the fast profile: the sky fills the shadows
	// Day: humid coastal haze. Night: sodium-orange city glow low down, not a brown blanket.
	Fog->SetFogInscatteringColor(FMath::Lerp(FLinearColor(0.55f, 0.62f, 0.72f), FLinearColor(0.06f, 0.04f, 0.035f), N));
	Fog->SetFogDensity(FMath::Lerp(0.0022f, 0.012f, N));
	Fog->SetFogHeightFalloff(FMath::Lerp(0.05f, 0.12f, N));
	if (Mpc) UKismetMaterialLibrary::SetScalarParameterValue(this, Mpc, TEXT("Night"), N);
}

void AHiggsEnvironment::UpdateLampPool(const TArray<FTransform>& Heads, float N)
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

// ------------------------------------------------------------------------------------------------ game mode

AHiggsGameMode::AHiggsGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	HUDClass = AHiggsHUD::StaticClass();
}

void AHiggsGameMode::BeginPlay()
{
	Super::BeginPlay();
	FString Saved;
	if (FFileHelper::LoadFileToString(Saved, *(FPaths::ProjectSavedDir() / TEXT("HiggsBest.txt")))) Best = FCString::Atof(*Saved);
	// Default = fast profile for the M1 Pro: no Lumen, cascaded shadows, screen-space reflections, 120 fps cap.
	// -HiggsHigh keeps Lumen + virtual shadow maps (about 40 fps).
	if (!FParse::Param(FCommandLine::Get(), TEXT("HiggsHigh")))
		for (const TCHAR* Cmd : {TEXT("r.AntiAliasingMethod 2"), TEXT("r.ScreenPercentage 67"), TEXT("t.MaxFPS 120"), TEXT("r.VSync 0"),
		                         TEXT("r.Lumen.DiffuseIndirect.Allow 0"), TEXT("r.Lumen.Reflections.Allow 0"), TEXT("r.Shadow.Virtual.Enable 0"),
		                         TEXT("r.Shadow.CSM.MaxCascades 2"), TEXT("r.Shadow.DistanceScale 0.6"), TEXT("r.VolumetricCloud 0"),
		                         TEXT("r.SSR.Quality 3"), TEXT("r.MotionBlurQuality 2"),
		                         TEXT("r.TranslucencyLightingVolume.Dim 16"), TEXT("r.TranslucencyLightingVolume.Blur 0"), TEXT("r.LensFlareQuality 0"), TEXT("r.DistanceFieldAO 0"),
		                         TEXT("r.BloomQuality 3"), TEXT("r.TemporalAA.Quality 1")})
			GEngine->Exec(GetWorld(), Cmd);
	else
		for (const TCHAR* Cmd : {TEXT("r.AntiAliasingMethod 2"), TEXT("r.ScreenPercentage 80"), TEXT("t.MaxFPS 60"), TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor 32"), TEXT("r.Lumen.Reflections.DownsampleFactor 2")})
			GEngine->Exec(GetWorld(), Cmd);
	// -HiggsCvars="r.X 1;r.Y 2" for A/B tests
	FString Extra;
	if (FParse::Value(FCommandLine::Get(), TEXT("HiggsCvars="), Extra, false))
	{
		TArray<FString> Parts; Extra.TrimQuotes().ParseIntoArray(Parts, TEXT(";"));
		for (const FString& C : Parts) { GEngine->Exec(GetWorld(), *C.TrimStartAndEnd()); UE_LOG(LogTemp, Display, TEXT("HIGGS CVAR %s"), *C); }
	}
	bShots = FParse::Param(FCommandLine::Get(), TEXT("HiggsShots"));
	SpawnWorld();
	SpawnPlayer();
	if (bShots || FParse::Param(FCommandLine::Get(), TEXT("HiggsAutopilot"))) 
	{
		// -HiggsAutoKmh=230 -HiggsAutoLane=2: test driver speed and lane (lane 2 is the slow lane: it will hit something).
		float AutoKmh = 140.f; int32 AutoLane = 1;
		FParse::Value(FCommandLine::Get(), TEXT("HiggsAutoKmh="), AutoKmh);
		FParse::Value(FCommandLine::Get(), TEXT("HiggsAutoLane="), AutoLane);
		PlayerCar->SetAutopilot(Road, HiggsLanes::Offset(AutoLane), AutoKmh);
	}
}

void AHiggsGameMode::TestShots(float Dt)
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
			UE_LOG(LogTemp, Display, TEXT("HIGGS FPS %.1f game=%.1fms render=%.1fms rhi=%.1fms gpu=%.1fms"), Frames / FpsAcc,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
				FPlatformTime::ToMilliseconds(GRHIThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			FpsAcc = 0.f; Frames = 0;
			static int32 FpsLogs = 0;
			if (++FpsLogs == 3 && FParse::Param(FCommandLine::Get(), TEXT("HiggsProfileGPU"))) GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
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
		UE_LOG(LogTemp, Display, TEXT("HIGGS SHOT %s speed=%.0f score=%.0f near=%d mult=%.1f"), S.Name, PlayerCar->SpeedKmh(), Score, NearMisses, Multiplier);
		++ShotIndex;
	}
}

void AHiggsGameMode::SpawnWorld()
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Road = GetWorld()->SpawnActor<AHiggsRoad>(AHiggsRoad::StaticClass(), FTransform::Identity, P);
	Env = GetWorld()->SpawnActor<AHiggsEnvironment>(AHiggsEnvironment::StaticClass(), FTransform::Identity, P);
	Env->SetNight(Night);
	Traffic = GetWorld()->SpawnActor<AHiggsTraffic>(AHiggsTraffic::StaticClass(), FTransform::Identity, P);
	Traffic->Init(Road, FParse::Param(FCommandLine::Get(), TEXT("HiggsNoTraffic")) ? 0 : 55);
	Traffic->OnNearMiss.AddUObject(this, &AHiggsGameMode::HandleNearMiss);
}

void AHiggsGameMode::SpawnPlayer()
{
	FTransform Start = Road->At(150 * 100.f, HiggsLanes::Offset(1));
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	PlayerCar = GetWorld()->SpawnActor<AHiggsCar>(AHiggsCar::StaticClass(), Start, P);
	PlayerCar->SetRoad(Road);
	PlayerCar->OnCrash.AddUObject(this, &AHiggsGameMode::HandleCrash);
	PlayerCar->SetHeadlights(Night > 0.5f);
	Traffic->ClearAround(Road->DistanceOf(Start.GetLocation()), 120 * 100.f);
	{
		FHitResult Hit;
		const FVector A = Start.GetLocation() + FVector(0, 0, 500), B = Start.GetLocation() - FVector(0, 0, 3000);
		FCollisionQueryParams Q; Q.AddIgnoredActor(PlayerCar);
		const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, A, B, ECC_WorldStatic, Q);
		UE_LOG(LogTemp, Display, TEXT("HIGGS SPAWN at %s trace=%d hit=%s comp=%s z=%.1f"), *Start.GetLocation().ToString(), bHit ? 1 : 0,
			bHit && Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("-"), bHit && Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("-"), bHit ? Hit.ImpactPoint.Z : 0.f);
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->Possess(PlayerCar);
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
	}
}

void AHiggsGameMode::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!PlayerCar) return;
	if (FParse::Param(FCommandLine::Get(), TEXT("HiggsBurnout")))
	{
		// Smoke / skid-mark check: traction-control-off launch, then a handbrake turn at speed.
		static float T = 0.f; T += Dt;
		PlayerCar->SetManualInputs(true);
		PlayerCar->SetInputs(T < 5.2f ? 1.f : 0.f, 0.f, T > 5.2f && T < 5.6f ? 0.6f : 0.f);   // launch with wheelspin, then a handbrake turn at speed
		PlayerCar->SetHandbrake(T > 5.3f ? 1.f : 0.f);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("HiggsDyno")))
	{
		// Scripted performance run: launch to 300, brake to a stop, then a lane change and a hard swerve at 200. Logged at 20 Hz.
		static float T = 0.f, Mark = 0.f, T100 = -1, T200 = -1, T300 = -1, BrakeFrom = 0, BrakeS = 0, VMax = 0, LatMax = 0; static int32 Phase = 0; static float LogT = 0.f;
		static FVector BrakeAt;
		T += Dt; PlayerCar->SetManualInputs(true); if (Phase == 0) PlayerCar->SetAutopilot(Road, HiggsLanes::Offset(1), 0.f);
		const float K = PlayerCar->SpeedKmh();
		VMax = FMath::Max(VMax, K);
		if (Phase == 0) { PlayerCar->SetInputs(0, 0, 9); if (T > 1.5f) { Phase = 1; Mark = T; } }
		else if (Phase == 1)
		{
			PlayerCar->SetInputs(1, 0, 9);
			if (T100 < 0 && K >= 100) T100 = T - Mark;
			if (T200 < 0 && K >= 200) T200 = T - Mark;
			if (T300 < 0 && K >= 300) T300 = T - Mark;
			if (K >= 300 || T - Mark > 45) { Phase = 2; BrakeAt = PlayerCar->GetActorLocation(); BrakeFrom = K; }
		}
		else if (Phase == 2)
		{
			PlayerCar->SetInputs(0, 1, 9);
			if (K < 1.f) { BrakeS = FVector::Dist2D(BrakeAt, PlayerCar->GetActorLocation()) / 100.f; Phase = 3; Mark = T;
				UE_LOG(LogTemp, Display, TEXT("HIGGS DYNO 0-100=%.2fs 0-200=%.2fs 0-300=%.2fs vmax=%.0f brake %.0f-0 in %.0fm"), T100, T200, T300, VMax, BrakeFrom, BrakeS); }
		}
		else if (Phase >= 3)
		{
			// Keyboard-style steering taps at 200 and 280 km/h: 0.2 s tap right, 0.5 s hold left. Reports how far the car moves
			// sideways and whether it ends up straight.
			static const float Speeds[2] = {200.f, 270.f}; static int32 Run = 0; static float Lat0 = 0, LatPeak = 0, AyPeak = 0; static int32 Step = 0;
			const float Target = Speeds[Run];
			const float Cruise = FMath::Clamp((Target - K) * 0.3f + 0.55f, 0.f, 1.f);
			auto Lat = [&]() { const float D = Road->DistanceOf(PlayerCar->GetActorLocation()); const FTransform RT = Road->At(D, 0); return (float)FVector::DotProduct(PlayerCar->GetActorLocation() - RT.GetLocation(), RT.GetRotation().GetRightVector()) / 100.f; };
			const float U = T - Mark;
			if (Phase == 3) { PlayerCar->SetInputs(Cruise, 0, 9); if ((FMath::Abs(K - Target) < 4.f && U > 3.f) || U > 40.f) { Phase = 4; Mark = T; Lat0 = Lat(); LatPeak = 0; Step = 0; } }
			else
			{
				const float Hold = Step == 0 ? 0.25f : 0.5f, Dir = Step == 0 ? 1.f : -1.f;
				PlayerCar->SetInputs(Cruise, 0, U < Hold ? Dir : 0.f);
				LatPeak = FMath::Max(LatPeak, FMath::Abs(Lat() - Lat0));
				if (U > 3.f)
				{
					UE_LOG(LogTemp, Display, TEXT("HIGGS TAP %.0f km/h hold %.1fs: moved %.2f m (peak %.2f m), now %s"), Target, Hold, Lat() - Lat0, LatPeak, *PlayerCar->DebugLine());
					if (++Step > 1) { Step = 0; if (++Run > 1) UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); Phase = 3; Run = FMath::Min(Run, 1); }
					Mark = T; Lat0 = Lat(); LatPeak = 0;
					if (Phase == 3) PlayerCar->SetAutopilot(Road, HiggsLanes::Offset(1), 0.f);
				}
			}
		}
		if ((LogT += Dt) > (Phase == 4 ? 0.05f : 0.5f)) { LogT = 0; UE_LOG(LogTemp, Display, TEXT("HIGGS DYNO p%d t=%.2f %s"), Phase, T, *PlayerCar->DebugLine()); }
	}
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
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
					for (const FOverlapResult& O : Ov) UE_LOG(LogTemp, Display, TEXT("HIGGS OVERLAP %s / %s (%s)"), O.GetActor() ? *O.GetActor()->GetName() : TEXT("-"), O.GetComponent() ? *O.GetComponent()->GetName() : TEXT("-"), O.GetComponent() ? *O.GetComponent()->GetClass()->GetName() : TEXT("-"));
					UE_LOG(LogTemp, Display, TEXT("HIGGS OVERLAP count %d"), Ov.Num());
				}
				UE_LOG(LogTemp, Display, TEXT("HIGGS EARLY t=%.2f loc=%s rot=%s vel=%s"), Early, *PlayerCar->GetActorLocation().ToString(), *PlayerCar->GetActorRotation().ToString(), *PlayerCar->GetVelocity().ToString());
			}
		}
		TestShots(Dt);
		static float Acc = 0.f;
		if ((Acc += Dt) > 0.5f)
		{
			Acc = 0.f;
			UE_LOG(LogTemp, Display, TEXT("HIGGS CAR t=%.1f %s"), ShotClock, *PlayerCar->DebugLine());
		}
	}

	// Day / night toggle (N or gamepad Back) with a short blend.
	if (PC && (PC->WasInputKeyJustPressed(EKeys::N) || PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right)))
	{
		NightTarget = NightTarget > 0.5f ? 0.f : 1.f;
		PlayerCar->SetHeadlights(NightTarget > 0.5f);
	}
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

	// Scoring: speed points scaled by the combo multiplier.
	const float Kmh = PlayerCar->SpeedKmh();
	if (Kmh > 80.f) Score += (Kmh - 80.f) * 0.6f * Multiplier * Dt;
	ComboTime -= Dt;
	if (ComboTime <= 0.f) Multiplier = FMath::Max(1.f, Multiplier - 0.35f * Dt);
	SlowTime = Kmh < 50.f ? SlowTime + Dt : 0.f;
	if (SlowTime > 4.f && Multiplier > 1.f) { Multiplier = 1.f; Popups.Add({TEXT("TOO SLOW · COMBO LOST"), FLinearColor(1, .5f, .2f)}); }

	CrashBanner = FMath::Max(0.f, CrashBanner - Dt);
	for (FHiggsPopup& Pp : Popups) Pp.Age += Dt;
	Popups.RemoveAll([](const FHiggsPopup& Pp) { return Pp.Age > 2.2f; });

	// Fell off the world (e.g. jumped the parapet): put the car back.
	if (PlayerCar->GetActorLocation().Z < -500.f) { EndRun(TEXT("OFF THE ROAD")); ResetCarToRoad(true); }
}

void AHiggsGameMode::HandleNearMiss(float Clear, float RelKmh, FName Type)
{
	const float Closeness = FMath::Clamp(1.1f - Clear, 0.f, 1.1f);
	const int32 Pts = FMath::RoundToInt(120.f * (1.f + RelKmh / 60.f) * (1.f + Closeness * 1.5f) * Multiplier);
	Score += Pts;
	NearMisses++;
	Multiplier = FMath::Min(10.f, Multiplier + (Clear < 0.35f ? 0.75f : 0.5f));
	ComboTime = 6.f;
	const TCHAR* Label = Clear < 0.25f ? TEXT("INSANE") : Clear < 0.6f ? TEXT("CLOSE CALL") : TEXT("NEAR MISS");
	Popups.Add({FString::Printf(TEXT("%s  %s  +%d"), Label, *Type.ToString().ToUpper(), Pts),
		Clear < 0.25f ? FLinearColor(1.f, 0.25f, 0.35f) : FLinearColor(1.f, 0.82f, 0.25f)});
}

void AHiggsGameMode::HandleCrash(AActor* Other, float ImpactKmh)
{
	UE_LOG(LogTemp, Display, TEXT("HIGGS CRASH other=%s impact=%.0f"), Other ? *Other->GetName() : TEXT("none"), ImpactKmh);
	if (ImpactKmh < 0.f)   // R pressed
	{
		EndRun(TEXT("RESET"));
		ResetCarToRoad(true);
		return;
	}
	EndRun(Other && Other->ActorHasTag(TEXT("Traffic")) ? TEXT("CRASHED INTO TRAFFIC") : TEXT("HIT THE WALL"));
}

void AHiggsGameMode::EndRun(const FString& Why)
{
	if (Score > Best) { Best = Score; SaveBest(); }
	if (Score > 0.f || Multiplier > 1.f) { CrashBanner = 2.5f; LastCrashBy = Why; }
	Score = 0.f;
	Multiplier = 1.f;
	ComboTime = 0.f;
	NearMisses = 0;
}

void AHiggsGameMode::ResetCarToRoad(bool bClearTraffic)
{
	const float S = Road->DistanceOf(PlayerCar->GetActorLocation());
	FTransform T = Road->At(S, HiggsLanes::Offset(2));
	PlayerCar->ResetTo(T);
	if (bClearTraffic) Traffic->ClearAround(S, 80 * 100.f);
}

void AHiggsGameMode::SaveBest() const
{
	FFileHelper::SaveStringToFile(FString::SanitizeFloat(Best), *(FPaths::ProjectSavedDir() / TEXT("HiggsBest.txt")));
}

