#include "OgCar.h"
#include "OgRoad.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/AudioComponent.h"
#include "Components/InputComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Sound/SoundWave.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Components/TextRenderComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/PlayerCameraManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/FileManager.h"
#include "Engine/Texture.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "Misc/PackageName.h"

namespace
{
	constexpr float G = 9.81f;
	constexpr float RpmPerRadS = 9.5493f;
	const TCHAR* GDefaultCar = TEXT("bmw_m4_gt3");
	const TCHAR* GWheelKeys[4] = {TEXT("wheel_fl"), TEXT("wheel_fr"), TEXT("wheel_rl"), TEXT("wheel_rr")};
	const TCHAR* GWheelTags[4] = {TEXT("fl"), TEXT("fr"), TEXT("rl"), TEXT("rr")};
	// Left carriageway limits (m, road lateral): outer parapet face and median wall face. Matches AOgRoad::BuildCollision.
	constexpr float WallOuter = -(13.35f - 0.45f), WallMedian = -0.3f;

	FString CarDir(const FString& Id) { return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../SourceArt/Cars") / Id); }

	TSharedPtr<FJsonObject> LoadJson(const FString& File)
	{
		FString Text; TSharedPtr<FJsonObject> Root;
		if (FFileHelper::LoadFileToString(Text, *File)) FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root);
		return Root;
	}
}

AOgCar::AOgCar()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	// Kinematic body: the driving model moves it; loose wrecks still bounce off it.
	Mesh->SetCollisionProfileName(TEXT("Vehicle"));
	Mesh->BodyInstance.bSimulatePhysics = false;
	Mesh->SetGenerateOverlapEvents(false);

	for (int32 i = 0; i < 4; ++i)
	{
		UStaticMeshComponent* W = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Wheel_%s"), GWheelTags[i]));
		W->SetupAttachment(Mesh);
		W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		W->SetCastShadow(true);
		WheelVis.Add(W);
	}

	Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
	Arm->SetupAttachment(Mesh);
	Arm->SetRelativeLocation(FVector(0, 0, 95));
	Arm->SetRelativeRotation(FRotator(-7, 0, 0));
	Arm->TargetArmLength = 570.f;
	Arm->SocketOffset = FVector(0, 0, 60);
	Arm->bDoCollisionTest = false;
	Arm->bEnableCameraLag = true;
	Arm->CameraLagSpeed = 7.f;            // the car pulls away from the camera under power and comes back under braking
	Arm->CameraLagMaxDistance = 160.f;
	Arm->bEnableCameraRotationLag = true;
	Arm->CameraRotationLagSpeed = 11.f;    // the nose leads the camera into a lane change
	Arm->bInheritRoll = false;
	Arm->bInheritPitch = false;

	ChaseCam = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCam"));
	ChaseCam->SetupAttachment(Arm);
	ChaseCam->SetFieldOfView(76.f);

	CockpitCam = CreateDefaultSubobject<UCameraComponent>(TEXT("CockpitCam"));
	CockpitCam->SetupAttachment(Mesh);
	CockpitCam->SetRelativeLocation(FVector(-12.f, -37.f, 113.f));
	CockpitCam->SetFieldOfView(70.f);
	CockpitCam->SetAutoActivate(false);

	BumperCam = CreateDefaultSubobject<UCameraComponent>(TEXT("BumperCam"));
	BumperCam->SetupAttachment(Mesh);
	BumperCam->SetRelativeLocation(FVector(232, 0, 60));
	BumperCam->SetFieldOfView(85.f);
	BumperCam->SetAutoActivate(false);

	auto MakeHead = [&](const TCHAR* Name, float Y)
	{
		USpotLightComponent* L = CreateDefaultSubobject<USpotLightComponent>(Name);
		L->SetupAttachment(Mesh);
		L->SetRelativeLocation(FVector(230, Y, 68));
		L->SetRelativeRotation(FRotator(-3, 0, 0));
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(9000.f);
		L->SetAttenuationRadius(9000.f);
		L->SetInnerConeAngle(14.f);
		L->SetOuterConeAngle(30.f);
		L->SetLightColor(FLinearColor(1.f, 0.95f, 0.88f));
		L->SetCastShadows(false);
		L->SetVisibility(false);
		return L;
	};
	HeadL = MakeHead(TEXT("HeadL"), -62.f);
	HeadR = MakeHead(TEXT("HeadR"), 62.f);
}

bool AOgCar::ReadSpec(const FString& Id, FOgCarSpec& Spec)
{
	const TSharedPtr<FJsonObject> J = LoadJson(CarDir(Id) / (Id + TEXT("_spec.json")));
	if (!J.IsValid()) { UE_LOG(LogTemp, Error, TEXT("OG no spec for car %s (run SourceArt/tools/ac_car_spec.py)"), *Id); return false; }
	FOgCarSpec& S = Spec;
	auto N = [&](const TCHAR* K, float D) { double V = D; J->TryGetNumberField(K, V); return (float)V; };
	S.Id = Id; S.DisplayName = J->GetStringField(TEXT("name")).ToUpper();
	S.MassKg = N(TEXT("mass_kg"), 1600); S.YawInertia = N(TEXT("yaw_inertia"), 3500); S.WheelbaseM = N(TEXT("wheelbase_m"), 2.8f);
	S.FrontWeight = N(TEXT("front_weight"), 0.5f); S.TrackF = N(TEXT("track_f_m"), 1.6f); S.TrackR = N(TEXT("track_r_m"), 1.6f); S.CgHeightM = N(TEXT("cg_height_m"), 0.5f);
	S.FrontRollShare = N(TEXT("front_roll_share"), 0.55f); S.SpringF = N(TEXT("spring_f"), 70000); S.SpringR = N(TEXT("spring_r"), 65000);
	S.DampF = N(TEXT("damp_f"), 6000); S.DampR = N(TEXT("damp_r"), 5000);
	S.SteerMaxRad = N(TEXT("steer_max_rad"), 0.52f); S.IdleRPM = N(TEXT("idle_rpm"), 900); S.MaxRPM = N(TEXT("limiter_rpm"), 7000);
	S.PeakTorqueNm = N(TEXT("peak_torque_nm"), 500); S.CoastTorqueNm = N(TEXT("coast_torque_nm"), 80);
	S.TurboSpoolS = N(TEXT("turbo_spool_s"), 0.3f); S.TurboFallS = N(TEXT("turbo_fall_s"), 1.f);
	S.BoostGamma = FMath::Clamp(N(TEXT("boost_gamma"), 1.f), 0.5f, 3.f); S.BoostBar = N(TEXT("boost_bar"), 0.f);
	S.FinalDrive = N(TEXT("final_drive"), 3.2f); S.ShiftUpS = N(TEXT("shift_up_s"), 0.1f); S.ShiftDnS = N(TEXT("shift_dn_s"), 0.15f);
	S.DiffPower = N(TEXT("diff_power"), 0.5f); S.DiffCoast = N(TEXT("diff_coast"), 0.3f); S.DiffPreloadNm = N(TEXT("diff_preload_nm"), 30.f);
	S.EngineInertia = N(TEXT("engine_inertia"), 0.15f);
	{ FString Drv; J->TryGetStringField(TEXT("drive"), Drv); S.DriveFront = Drv.StartsWith(TEXT("AWD")) ? 0.38f : Drv == TEXT("FWD") ? 1.f : 0.f; }
	S.BrakeTorqueNm = N(TEXT("brake_torque_nm"), 6000); S.BrakeFront = N(TEXT("brake_front"), 0.65f); S.HandbrakeTorqueNm = N(TEXT("handbrake_torque_nm"), 2000);
	S.DragK = N(TEXT("drag_k"), 0.45f); S.LiftK = N(TEXT("lift_k"), 0.f);
	auto Pts = [&](const TCHAR* K, TArray<FVector2f>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A;
		if (J->TryGetArrayField(K, A)) for (const TSharedPtr<FJsonValue>& V : *A) { const auto& P = V->AsArray(); Out.Add(FVector2f(P[0]->AsNumber(), P[1]->AsNumber())); }
	};
	Pts(TEXT("torque"), S.Torque); Pts(TEXT("offboost"), S.OffBoost);
	for (int32 i = 0; i < S.Torque.Num() && i < S.OffBoost.Num(); ++i) if (S.Torque[i].Y > S.OffBoost[i].Y + 0.02f) S.bTurbo = true;
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("gears"))) S.Gears.Add(V->AsNumber());
	auto Tyre = [&](const TCHAR* K, FOgTyre& T)
	{
		const TSharedPtr<FJsonObject> O = J->GetObjectField(K);
		auto F = [&](const TCHAR* Key, float D) { double V = D; O->TryGetNumberField(Key, V); return (float)V; };
		T.Radius = F(TEXT("radius_m"), 0.33f); T.MuY = F(TEXT("mu_y"), 1.3f); T.MuX = F(TEXT("mu_x"), 1.3f); T.Fz0 = F(TEXT("fz0"), 4000);
		T.LsExpY = F(TEXT("ls_exp_y"), 0.85f); T.LsExpX = F(TEXT("ls_exp_x"), 0.9f); T.PeakSlipRad = FMath::DegreesToRadians(F(TEXT("peak_slip_deg"), 7.5f)); T.Falloff = F(TEXT("falloff"), 0.87f);
		// Pacejka: sin(C atan(B a)). C sets how far grip falls once sliding (-> FALLOFF_LEVEL); B puts the peak at FRICTION_LIMIT_ANGLE.
		T.C = (PI - FMath::Asin(FMath::Clamp(T.Falloff, 0.5f, 0.999f))) / HALF_PI;
		T.B = FMath::Tan(HALF_PI / T.C) / T.PeakSlipRad;
		T.Bn = FMath::Tan(HALF_PI / T.C);                       // same curve against normalised slip (peak at 1)
		T.Inertia = F(TEXT("inertia"), 1.4f); T.PeakSlipRatio = F(TEXT("peak_slip_ratio"), 0.09f);
	};
	Tyre(TEXT("tyre_f"), S.TyreF); Tyre(TEXT("tyre_r"), S.TyreR);
	const TSharedPtr<FJsonObject> Wh = J->GetObjectField(TEXT("wheels"));
	for (int32 i = 0; i < 4; ++i)
	{
		const TSharedPtr<FJsonObject> W = Wh->GetObjectField(GWheelKeys[i]);
		const auto& P = W->GetArrayField(TEXT("pos_m"));
		S.WheelPos[i] = FVector(P[0]->AsNumber(), -P[1]->AsNumber(), P[2]->AsNumber()) * 100.f;   // exporter: +Y is the car's left
		S.WheelRoll[i] = -(float)W->GetNumberField(TEXT("roll_deg"));
		S.WheelVisRadiusCm = W->GetNumberField(TEXT("radius_m")) * 100.f;
	}
	S.SteerLockDeg = N(TEXT("steer_lock_deg"), 450.f);
	const TSharedPtr<FJsonObject>* St;
	if (J->TryGetObjectField(TEXT("steer"), St))
	{
		const auto& P = (*St)->GetArrayField(TEXT("pos_cm")); const auto& Ax = (*St)->GetArrayField(TEXT("axis"));
		S.bSteer = true;
		S.SteerPos = FVector(P[0]->AsNumber(), -P[1]->AsNumber(), P[2]->AsNumber());
		S.SteerAxis = FVector(Ax[0]->AsNumber(), -Ax[1]->AsNumber(), Ax[2]->AsNumber()).GetSafeNormal();
	}
	const TArray<TSharedPtr<FJsonValue>>* Ins;
	if (J->TryGetArrayField(TEXT("instruments"), Ins))
		for (const TSharedPtr<FJsonValue>& V : *Ins)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			const auto& P = O->GetArrayField(TEXT("pos_cm")); const auto& C = O->GetArrayField(TEXT("color"));
			FOgDash D; D.Type = O->GetStringField(TEXT("type"));
			D.Pos = FVector(P[0]->AsNumber(), -P[1]->AsNumber(), P[2]->AsNumber());
			D.SizeCm = O->GetNumberField(TEXT("size_cm")); D.Color = FLinearColor(C[0]->AsNumber(), C[1]->AsNumber(), C[2]->AsNumber());
			S.Dash.Add(D);
		}
	{
		// Driver's eye point and tailpipe flames, from the mod's car.ini and flames.ini.
		const TArray<TSharedPtr<FJsonValue>>* Ev;
		if (J->TryGetArrayField(TEXT("driver_eye_cm"), Ev) && Ev->Num() >= 3) { S.bEye = true; S.Eye = FVector((*Ev)[0]->AsNumber(), -(*Ev)[1]->AsNumber(), (*Ev)[2]->AsNumber()); }
		const TArray<TSharedPtr<FJsonValue>>* Fl;
		if (J->TryGetArrayField(TEXT("flames"), Fl))
			for (const TSharedPtr<FJsonValue>& V : *Fl)
			{
				const TSharedPtr<FJsonObject> O = V->AsObject();
				const auto& P = O->GetArrayField(TEXT("pos_cm")); const auto& Dd = O->GetArrayField(TEXT("dir"));
				FOgFlame F; F.Pos = FVector(P[0]->AsNumber(), -P[1]->AsNumber(), P[2]->AsNumber());
				F.Dir = FVector(Dd[0]->AsNumber(), -Dd[1]->AsNumber(), Dd[2]->AsNumber()).GetSafeNormal();
				F.LengthCm = FMath::Clamp((float)O->GetNumberField(TEXT("length_cm")), 18.f, 90.f); F.WidthCm = FMath::Clamp((float)O->GetNumberField(TEXT("width_cm")), 8.f, 26.f);
				S.Flames.Add(F);
			}
	}
	const TArray<TSharedPtr<FJsonValue>>* Nd;
	if (J->TryGetArrayField(TEXT("needles"), Nd))
		for (const TSharedPtr<FJsonValue>& V : *Nd)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			const auto& P = O->GetArrayField(TEXT("pos_cm")); const auto& Ax = O->GetArrayField(TEXT("axis"));
			FOgNeedle Ne; Ne.Type = O->GetStringField(TEXT("type")); Ne.Part = O->GetStringField(TEXT("part"));
			Ne.Pos = FVector(P[0]->AsNumber(), -P[1]->AsNumber(), P[2]->AsNumber());
			Ne.Axis = FVector(Ax[0]->AsNumber(), -Ax[1]->AsNumber(), Ax[2]->AsNumber()).GetSafeNormal();
			auto F = [&](const TCHAR* K, double D) { O->TryGetNumberField(K, D); return (float)D; };
			Ne.DegPerUnit = F(TEXT("deg_per_unit"), 0.); Ne.Min = F(TEXT("min"), 0.); Ne.Max = F(TEXT("max"), 1e9); Ne.Rest = F(TEXT("rest_value"), 0.);
			bool bStatic = false; O->TryGetBoolField(TEXT("static"), bStatic); if (bStatic) Ne.DegPerUnit = 0.f;
			S.Needles.Add(Ne);
		}
	UE_LOG(LogTemp, Display, TEXT("OG CAR SPEC %s: %.0f kg, %.0f Nm, %d gears, tyre B=%.1f C=%.2f mu=%.2f, turbo=%d"), *S.DisplayName, S.MassKg, S.PeakTorqueNm, S.Gears.Num(), S.TyreF.B, S.TyreF.C, S.TyreF.MuY, S.bTurbo ? 1 : 0);
	return S.Gears.Num() > 0 && S.Torque.Num() > 1;
}

void AOgCar::LoadSound()
{
	// <car>_sound.json lists the recordings: on-throttle sets ("voices"), off-throttle loops, effects. Assets live in the car's Audio folder.
	const TSharedPtr<FJsonObject> J = LoadJson(CarDir(Spec.Id) / (Spec.Id + TEXT("_sound.json")));
	if (!J.IsValid()) { UE_LOG(LogTemp, Warning, TEXT("OG no sound list for %s"), *Spec.Id); return; }
	const FString Base = FString::Printf(TEXT("/Game/Og/Cars/%s/Audio/"), *Spec.Id);
	auto Wave = [&](const FString& Name) { return LoadObject<USoundWave>(nullptr, *(Base + Name + TEXT(".") + Name)); };
	auto Loop = [&](const FString& Name) -> UAudioComponent*
	{
		USoundWave* W = Name.IsEmpty() ? nullptr : Wave(Name);
		if (!W) { if (!Name.IsEmpty()) UE_LOG(LogTemp, Warning, TEXT("OG AUDIO missing %s"), *Name); return nullptr; }
		UAudioComponent* A = NewObject<UAudioComponent>(this);
		A->SetupAttachment(Mesh);
		A->SetSound(W);
		A->bAutoActivate = false;
		A->bAllowSpatialization = false;   // the player's own car: always in the mix
		A->RegisterComponent();
		A->SetVolumeMultiplier(0.001f);
		A->Play();
		AllSnd.Add(A);
		return A;
	};
	auto Loops = [&](const TArray<TSharedPtr<FJsonValue>>& A, TArray<FOgLoop>& Out)
	{
		for (const TSharedPtr<FJsonValue>& V : A)
		{
			FOgLoop L; L.Rpm = V->AsObject()->GetNumberField(TEXT("rpm")); L.Snd = Loop(V->AsObject()->GetStringField(TEXT("asset")));
			if (L.Snd) Out.Add(L);
		}
		Out.Sort([](const FOgLoop& X, const FOgLoop& Y) { return X.Rpm < Y.Rpm; });
	};
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("on"))) { OnVoices.AddDefaulted(); Loops(V->AsArray(), OnVoices.Last()); }
	Loops(J->GetArrayField(TEXT("off")), OffLoops);
	FString Name;
	if (J->TryGetStringField(TEXT("skid"), Name)) TyreSnd = Loop(Name);
	if (J->TryGetStringField(TEXT("wind"), Name)) WindSnd = Loop(Name);
	// Forced induction: one steady whistle loop shared by every car, pitched by the turbo's speed (the per-car
	// recordings are spool-up sweeps, which pump and hiss when looped). A supercharger whines with engine speed instead.
	J->TryGetBoolField(TEXT("supercharger"), bSupercharger);
	if (Spec.bTurbo)
		if (USoundWave* Tw = LoadObject<USoundWave>(nullptr, TEXT("/Game/Og/UI/turbo_loop.turbo_loop"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Tw->bLooping = true;
			TurboSnd = NewObject<UAudioComponent>(this);
			TurboSnd->SetupAttachment(Mesh); TurboSnd->SetSound(Tw); TurboSnd->bAutoActivate = false; TurboSnd->bAllowSpatialization = false;
			TurboSnd->RegisterComponent(); TurboSnd->SetVolumeMultiplier(0.001f); TurboSnd->Play();
			AllSnd.Add(TurboSnd);
		}
	if (J->TryGetStringField(TEXT("whine"), Name)) WhineSnd = Loop(Name);
	if (J->TryGetStringField(TEXT("horn"), Name)) HornSnd = Loop(Name);
	if (J->TryGetStringField(TEXT("crash"), Name)) CrashWave = Wave(Name);
	auto Shots = [&](const TCHAR* K, TArray<TObjectPtr<USoundWave>>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A;
		if (J->TryGetArrayField(K, A)) for (const TSharedPtr<FJsonValue>& V : *A) if (USoundWave* W = Wave(V->AsString())) Out.Add(W);
	};
	Shots(TEXT("pops"), PopWaves); Shots(TEXT("bov"), BovWaves); Shots(TEXT("shift"), ShiftWaves);
	UE_LOG(LogTemp, Display, TEXT("OG AUDIO %d voices (%d loops in the first), %d off loops, %d pops"), OnVoices.Num(), OnVoices.Num() ? OnVoices[0].Num() : 0, OffLoops.Num(), PopWaves.Num());
}

TArray<FString> AOgCar::InstalledCars()
{
	TArray<FString> Out, Dirs;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../SourceArt/Cars"));
	IFileManager::Get().FindFiles(Dirs, *(Root / TEXT("*")), false, true);
	for (const FString& D : Dirs)
		if (FPaths::FileExists(Root / D / (D + TEXT("_spec.json"))) && FPackageName::DoesPackageExist(FString::Printf(TEXT("/Game/Og/Cars/%s/SK_%s"), *D, *D))) Out.Add(D);
	Out.Sort();
	return Out;
}

void AOgCar::SetFrozen(bool bOn)
{
	bFrozen = bOn;
	if (bOn) { Vx = Vy = YawRate = 0.f; AxF = AyF = 0.f; Steer = 0.f; GearNum = 1; for (float& O : Omega) O = 0.f; }
}

void AOgCar::BeginPlay()
{
	Super::BeginPlay();
	Pos = GetActorLocation();
	Heading = FMath::DegreesToRadians(GetActorRotation().Yaw);

	FString Id = CarId;
	if (Id.IsEmpty()) { Id = GDefaultCar; FParse::Value(FCommandLine::Get(), TEXT("OgCar="), Id); }
	if (!ReadSpec(Id, Spec)) return;
	const FString Base = FString::Printf(TEXT("/Game/Og/Cars/%s/"), *Id);
	if (USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%sSK_%s.SK_%s"), *Base, *Id, *Id))) Mesh->SetSkeletalMesh(Body);
	else UE_LOG(LogTemp, Error, TEXT("OG car mesh missing for %s"), *Id);
	for (int32 i = 0; i < 4; ++i)
	{
		if (UStaticMesh* WM = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%sWheels/SM_%s_wheel_%s.SM_%s_wheel_%s"), *Base, *Id, GWheelTags[i], *Id, GWheelTags[i]))) WheelVis[i]->SetStaticMesh(WM);
		WheelVis[i]->SetRelativeLocation(Spec.WheelPos[i]);
	}
	Rpm = Spec.IdleRPM;
	if (FParse::Param(FCommandLine::Get(), TEXT("OgNoTC"))) bTC = false;
	// Mirror glass: the mods map a "MIRROR_PLACEMENT" guide picture there (Assetto Corsa swaps in a live reflection).
	// Shown as-is it reads LEFT / CENTRAL in red and green, so those surfaces become plain polished mirror instead.
	if (UTexture* WhiteTex = LoadObject<UTexture>(nullptr, TEXT("/Game/Og/Materials/Base/T_White.T_White")))
		for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Mi = Mesh->GetMaterial(i);
			UTexture* BaseTex = nullptr;
			if (!Mi || !Mi->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("BaseTex")), BaseTex) || !BaseTex || !BaseTex->GetName().Contains(TEXT("MIRROR_PLACEMENT"), ESearchCase::IgnoreCase)) continue;
			if (UMaterialInstanceDynamic* D = Mesh->CreateDynamicMaterialInstance(i))
			{
				D->SetTextureParameterValue(TEXT("BaseTex"), WhiteTex);
				D->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.66f, 0.7f));
				D->SetScalarParameterValue(TEXT("Metallic"), 1.f); D->SetScalarParameterValue(TEXT("RoughLow"), 0.03f); D->SetScalarParameterValue(TEXT("RoughHigh"), 0.05f);
				D->SetScalarParameterValue(TEXT("Emissive"), 0.f);
			}
		}
	BuildParts();
	LoadSound();
	LoadLights();
	// Impact sounds are shared by every car: heavy and light hits, a first thud against a wall, and a scrape that
	// lasts as long as the contact does.
	auto Ui = [](const FString& N) { return LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Og/UI/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet); };
	for (int32 i = 0; i < 3; ++i) { if (USoundWave* Wv = Ui(FString::Printf(TEXT("crash_heavy_%d"), i))) HeavyHits.Add(Wv); if (USoundWave* Wv = Ui(FString::Printf(TEXT("crash_light_%d"), i))) LightHits.Add(Wv); }
	for (int32 i = 0; i < 2; ++i) if (USoundWave* Wv = Ui(FString::Printf(TEXT("wall_hit_%d"), i))) WallHits.Add(Wv);
	if (USoundWave* Wv = Ui(TEXT("scrape_loop")))
	{
		Wv->bLooping = true;
		ScrapeSnd = NewObject<UAudioComponent>(this);
		ScrapeSnd->SetupAttachment(Mesh); ScrapeSnd->SetSound(Wv); ScrapeSnd->bAutoActivate = false; ScrapeSnd->bAllowSpatialization = false;
		ScrapeSnd->RegisterComponent(); ScrapeSnd->SetVolumeMultiplier(0.001f); ScrapeSnd->Play();
	}
	UE_LOG(LogTemp, Display, TEXT("OG IMPACT SOUNDS heavy=%d light=%d wall=%d scrape=%d, brake lamps=%d head lamps=%d"), HeavyHits.Num(), LightHits.Num(), WallHits.Num(), ScrapeSnd ? 1 : 0, BrakeMids.Num(), HeadMids.Num());
	ApplyCamera();
}

void AOgCar::LoadLights()
{
	// <car>_lights.json names the material slots that are the tail-lamp and headlamp lenses on this model.
	const TSharedPtr<FJsonObject> J = LoadJson(CarDir(Spec.Id) / (Spec.Id + TEXT("_lights.json")));
	auto Slots = [&](const TCHAR* Key, TArray<TObjectPtr<UMaterialInstanceDynamic>>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A;
		if (!J.IsValid() || !J->TryGetArrayField(Key, A)) return;
		for (const TSharedPtr<FJsonValue>& V : *A)
		{
			const int32 Idx = Mesh->GetMaterialIndex(FName(*V->AsString()));
			if (Idx == INDEX_NONE) { UE_LOG(LogTemp, Warning, TEXT("OG LIGHTS %s: no slot %s"), *Spec.Id, *V->AsString()); continue; }
			if (UMaterialInstanceDynamic* D = Mesh->CreateDynamicMaterialInstance(Idx)) Out.Add(D);
		}
	};
	Slots(TEXT("brake"), BrakeMids); Slots(TEXT("head"), HeadMids);
	if (J.IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* A;
		if (J->TryGetArrayField(TEXT("paint"), A)) for (const TSharedPtr<FJsonValue>& V : *A) ExtraPaint.Add(V->AsString().ToLower());
		if (J->TryGetArrayField(TEXT("paint_exclude"), A)) for (const TSharedPtr<FJsonValue>& V : *A) NotPaint.Add(V->AsString().ToLower());
		// Lamp colour: the lens materials are often shared with clear lenses, so the red comes from here, not the texture.
		auto Tint = [&](const TCHAR* Key, const FLinearColor& Def, TArray<TObjectPtr<UMaterialInstanceDynamic>>& Mids)
		{
			FLinearColor C = Def;
			if (J->TryGetArrayField(Key, A) && A->Num() >= 3) C = FLinearColor((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
			for (UMaterialInstanceDynamic* M : Mids) if (M) M->SetVectorParameterValue(TEXT("EmissiveTint"), C);
		};
		Tint(TEXT("brake_tint"), FLinearColor(1.f, 0.05f, 0.03f), BrakeMids);
		Tint(TEXT("head_tint"), FLinearColor(1.f, 0.96f, 0.9f), HeadMids);
	}
	// Headlamp beams start at the nose of this particular car, not at a fixed distance that may be inside the bonnet.
	if (Mesh->GetSkeletalMeshAsset())
	{
		const FBoxSphereBounds Bd = Mesh->GetSkeletalMeshAsset()->GetBounds();
		const float Nose = Bd.Origin.X + Bd.BoxExtent.X + 6.f, Half = FMath::Clamp(Bd.BoxExtent.Y * 0.68f, 45.f, 75.f);
		HeadL->SetRelativeLocation(FVector(Nose, -Half, 66.f)); HeadR->SetRelativeLocation(FVector(Nose, Half, 66.f));
	}
}

void AOgCar::BuildParts()
{
	const FOgCarSpec& S = Spec;
	auto Part = [&](const TCHAR* Tag) -> UStaticMeshComponent*
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Og/Cars/%s/Parts/SM_%s_%s.SM_%s_%s"), *S.Id, *S.Id, Tag, *S.Id, Tag), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!M) return nullptr;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(M);
		C->SetupAttachment(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	};
	auto Mids = [](UStaticMeshComponent* C, TArray<TObjectPtr<UMaterialInstanceDynamic>>& Out)
	{
		if (C) for (int32 i = 0; i < C->GetNumMaterials(); ++i) if (UMaterialInstanceDynamic* M = C->CreateDynamicMaterialInstance(i)) Out.Add(M);
	};
	SteerVis = Part(TEXT("steer"));
	if (SteerVis) SteerVis->SetRelativeLocation(S.SteerPos);
	BrakeVis = Part(TEXT("brake")); Mids(BrakeVis, BrakeMids);
	HeadVis = Part(TEXT("head")); Mids(HeadVis, HeadMids);
	// Analog gauge needles: each is its own small mesh hinged at the dial centre.
	for (const FOgNeedle& Ne : S.Needles)
	{
		UStaticMeshComponent* C = Part(*Ne.Part);
		if (C) C->SetRelativeLocation(Ne.Pos);
		NeedleVis.Add(C);
	}
	// The driver's eyes: where the mod's author put them, moved back and up a little so more of the cabin, the dials
	// and the steering wheel are in the picture. Cars without that data sit behind and above the wheel hub.
	// Height and distance are taken from the steering wheel when the model has one as a separate part (the mods' own
	// eye heights vary by 40 cm between cars and several put the camera in the roof lining); the mod's eye point gives
	// the sideways position, and is the fallback for a car without a separate wheel.
	if (S.bSteer) CockpitEye = FVector(S.SteerPos.X - 64.f, S.bEye ? S.Eye.Y : S.SteerPos.Y, S.SteerPos.Z + 25.f);
	else if (S.bEye) CockpitEye = S.Eye + FVector(-12.f, 0.f, 9.f);

	// Tailpipe flames: two crossed sheets per pipe, shown for an instant on overrun pops, hard upshifts and the limiter.
	{
		UStaticMesh* FlamePlane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		UMaterialInterface* FlameM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Og/Materials/FX/M_Flame.M_Flame"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		TArray<FOgFlame> Pipes = S.Flames;
		if (Pipes.Num() == 0 && Mesh->GetSkeletalMeshAsset())
		{
			const FBoxSphereBounds Bd = Mesh->GetSkeletalMeshAsset()->GetBounds();
			for (float Side : {-1.f, 1.f}) { FOgFlame F; F.Pos = FVector(Bd.Origin.X - Bd.BoxExtent.X + 4.f, Side * 38.f, 30.f); F.Dir = FVector(-1, 0, 0); Pipes.Add(F); }
		}
		if (FlamePlane && FlameM)
			for (const FOgFlame& F : Pipes)
				for (int32 k = 0; k < 2; ++k)
				{
					UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
					C->SetStaticMesh(FlamePlane);
					C->SetupAttachment(Mesh);
					C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					C->SetCastShadow(false);
					// the sheet's X runs along the flame, starting at the pipe; the second sheet is the first turned a quarter about that line
					const FQuat Rot = FRotationMatrix::MakeFromX(F.Dir).ToQuat() * FQuat(FVector(1, 0, 0), k * HALF_PI);
					C->SetRelativeLocationAndRotation(F.Pos + F.Dir * F.LengthCm * 0.5f, Rot);
					C->SetRelativeScale3D(FVector(F.LengthCm / 100.f, F.WidthCm * 2.2f / 100.f, 1.f));
					C->SetVisibility(false);
					C->RegisterComponent();
					FlameVis.Add(C); FlameMids.Add(C->CreateDynamicMaterialInstance(0, FlameM)); if (k == 1 && FlameMids.Last()) FlameMids.Last()->SetScalarParameterValue(TEXT("Round"), 1.f); FlameBase.Add(FVector(F.LengthCm, F.WidthCm, 0)); FlamePos.Add(F.Pos); FlameDir.Add(F.Dir);
				}
	}
	CockpitCam->SetRelativeLocation(CockpitEye);

	// Dashboard readouts at the model's own display positions, turned to face the driver.
	for (const FOgDash& D : S.Dash)
	{
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(Mesh);
		T->SetRelativeLocation(D.Pos + (CockpitEye - D.Pos).GetSafeNormal() * 0.6f);
		T->SetRelativeRotation((CockpitEye - D.Pos).Rotation());
		T->SetHorizontalAlignment(EHTA_Center); T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(FMath::Max(D.SizeCm, 1.f));
		T->SetTextRenderColor(D.Color.ToFColor(true));
		T->SetCastShadow(false);
		T->RegisterComponent();
		DashText.Add(T); DashType.Add(D.Type);
	}

	// Tyre smoke pool and skid-mark strips.
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* SmokeM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Og/Materials/FX/M_Smoke.M_Smoke"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* SkidM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Og/Materials/FX/M_Skid.M_Skid"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Plane && SmokeM)
		for (int32 i = 0; i < 56; ++i)
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetStaticMesh(Plane);
			C->SetUsingAbsoluteLocation(true); C->SetUsingAbsoluteRotation(true); C->SetUsingAbsoluteScale(true);
			C->SetupAttachment(Mesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetVisibility(false);
			C->RegisterComponent();
			PuffMids.Add(C->CreateDynamicMaterialInstance(0, SmokeM));
			Puffs.Add(C);
		}
	PuffState.SetNum(Puffs.Num());
	if (Plane && SkidM)
	{
		Skids = NewObject<UInstancedStaticMeshComponent>(this);
		Skids->SetStaticMesh(Plane);
		Skids->SetMaterial(0, SkidM);
		Skids->SetUsingAbsoluteLocation(true); Skids->SetUsingAbsoluteRotation(true); Skids->SetUsingAbsoluteScale(true);
		Skids->SetupAttachment(Mesh);
		Skids->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Skids->SetCastShadow(false);
		Skids->RegisterComponent();
	}
	UE_LOG(LogTemp, Display, TEXT("OG PARTS steer=%d brake=%d head=%d dash=%d smoke=%d skid=%d"), SteerVis ? 1 : 0, BrakeVis ? 1 : 0, HeadVis ? 1 : 0, DashText.Num(), Puffs.Num(), Skids ? 1 : 0);
}

void AOgCar::EmitPuff(const FVector& At, float Strength, const FLinearColor& Color, float Rise)
{
	if (Puffs.Num() == 0) return;
	static int32 Logged = 0; if (Logged++ < 3) UE_LOG(LogTemp, Display, TEXT("OG PUFF at %s strength %.2f mid=%d"), *At.ToString(), Strength, PuffMids[PuffNext] ? 1 : 0);
	FOgPuff& P = PuffState[PuffNext];
	if (PuffMids[PuffNext]) PuffMids[PuffNext]->SetVectorParameterValue(TEXT("Color"), Color);
	P.Age = 0.f; P.Life = FMath::FRandRange(0.9f, 1.6f) * (Rise > 1.f ? 1.5f : 1.f); P.Size = FMath::FRandRange(45.f, 80.f); P.Alpha = FMath::Clamp(0.16f + 0.3f * Strength, 0.f, 0.5f);
	P.Loc = At + FVector(FMath::FRandRange(-12.f, 12.f), FMath::FRandRange(-12.f, 12.f), 12.f);
	P.Vel = WorldVel() * 0.18f + FVector(FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(50.f, 110.f));
	Puffs[PuffNext]->SetVisibility(true);
	PuffNext = (PuffNext + 1) % Puffs.Num();
}

void AOgCar::UpdateFx(float Dt)
{
	const FOgCarSpec& S = Spec;
	const FQuat Flat(FRotator(0.f, FMath::RadiansToDegrees(Heading), 0.f));
	// Smoke and rubber come off any tyre that is well past its grip peak: wheelspin, locked brakes, a slide.
	EmitAcc += Dt;
	const bool bEmit = EmitAcc > 0.022f;
	if (bEmit) EmitAcc = 0.f;
	const FVector Travel = WorldVel();
	for (int32 i = 0; i < 4; ++i)
	{
		const float Excess = WheelSlip[i] - 1.5f;
		const float Surface = FMath::Abs(Omega[i]) * (i < 2 ? S.TyreF.Radius : S.TyreR.Radius) + Travel.Size() / 100.f;
		if (Excess <= 0.f || Surface < 4.f) { LastSkid[i] = FVector::ZeroVector; continue; }
		const FVector Contact = Pos + Flat.RotateVector(FVector(S.WheelPos[i].X, S.WheelPos[i].Y, 0.f));
		if (bEmit && (i >= 2 || Excess > 1.f)) EmitPuff(Contact, FMath::Clamp(Excess / 3.f, 0.f, 1.f));
		if (Skids && (LastSkid[i].IsZero() || FVector::DistSquared(LastSkid[i], Contact) > 45.f * 45.f))
		{
			const FVector Dir = LastSkid[i].IsZero() ? Flat.GetForwardVector() : (Contact - LastSkid[i]).GetSafeNormal();
			const float Len = LastSkid[i].IsZero() ? 50.f : FVector::Dist(LastSkid[i], Contact);
			const FTransform T(Dir.Rotation(), (LastSkid[i].IsZero() ? Contact : (Contact + LastSkid[i]) * 0.5f) + FVector(0, 0, 0.8f), FVector(Len / 100.f * 1.05f, 0.27f, 1.f));
			if (Skids->GetInstanceCount() < 700) Skids->AddInstance(T, true);
			else { Skids->UpdateInstanceTransform(SkidNext, T, true, true, true); SkidNext = (SkidNext + 1) % 700; }
			LastSkid[i] = Contact;
		}
	}
	// Puffs drift, rise, swell and fade, always facing the camera.
	FVector Cam = Pos + FVector(0, 0, 300);
	if (const APlayerController* PC = Cast<APlayerController>(GetController())) if (PC->PlayerCameraManager) Cam = PC->PlayerCameraManager->GetCameraLocation();
	for (int32 i = 0; i < Puffs.Num(); ++i)
	{
		FOgPuff& P = PuffState[i];
		if (P.Age >= P.Life) { if (Puffs[i]->IsVisible()) Puffs[i]->SetVisibility(false); continue; }
		P.Age += Dt;
		P.Vel *= FMath::Exp(-1.6f * Dt);
		P.Loc += P.Vel * Dt;
		const float K = P.Age / P.Life, Size = P.Size * (1.f + 4.5f * K);
		Puffs[i]->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Cam - P.Loc).ToQuat(), P.Loc, FVector(Size / 100.f)));
		if (PuffMids[i]) PuffMids[i]->SetScalarParameterValue(TEXT("Opacity"), P.Alpha * FMath::Square(1.f - K) * FMath::Min(1.f, K * 8.f));
	}
}

void AOgCar::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	Input->BindKey(EKeys::C, IE_Pressed, this, &AOgCar::CycleCamera);
	Input->BindKey(EKeys::Gamepad_FaceButton_Top, IE_Pressed, this, &AOgCar::CycleCamera);
	Input->BindKey(EKeys::R, IE_Pressed, this, &AOgCar::RequestReset);
	Input->BindKey(EKeys::Gamepad_Special_Left, IE_Pressed, this, &AOgCar::RequestReset);
	Input->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &AOgCar::ShiftUp);
	Input->BindKey(EKeys::Gamepad_FaceButton_Left, IE_Pressed, this, &AOgCar::ShiftDown);
	Input->BindKey(EKeys::Gamepad_DPad_Up, IE_Pressed, this, &AOgCar::ToggleLights);
	Input->BindKey(EKeys::Gamepad_DPad_Left, IE_Pressed, this, &AOgCar::ToggleTC);
	Input->BindKey(EKeys::Gamepad_DPad_Down, IE_Pressed, this, &AOgCar::ToggleGearbox);
	Input->BindKey(EKeys::T, IE_Pressed, this, &AOgCar::ToggleTC);
	Input->BindKey(EKeys::L, IE_Pressed, this, &AOgCar::ToggleLights);
	Input->BindKey(EKeys::G, IE_Pressed, this, &AOgCar::ToggleGearbox);
	Input->BindKey(EKeys::E, IE_Pressed, this, &AOgCar::ShiftUp);
	Input->BindKey(EKeys::Q, IE_Pressed, this, &AOgCar::ShiftDown);
	Input->BindKey(EKeys::Gamepad_RightShoulder, IE_Pressed, this, &AOgCar::ShiftUp);
	Input->BindKey(EKeys::Gamepad_LeftShoulder, IE_Pressed, this, &AOgCar::ShiftDown);
	Input->BindKey(EKeys::V, IE_Pressed, this, &AOgCar::NextVoice);
}

void AOgCar::NextVoice()
{
	if (OnVoices.Num() > 1) Voice = (Voice + 1) % OnVoices.Num();
}

FVector AOgCar::WorldVel() const
{
	const float C = FMath::Cos(Heading), S = FMath::Sin(Heading);
	return FVector(C * Vx - S * Vy, S * Vx + C * Vy, 0.f) * 100.f;
}

float AOgCar::Curve(const TArray<FVector2f>& Pts, float X) const
{
	if (Pts.Num() == 0) return 0.f;
	if (X <= Pts[0].X) return Pts[0].Y;
	for (int32 i = 1; i < Pts.Num(); ++i)
		if (X <= Pts[i].X) return FMath::Lerp(Pts[i - 1].Y, Pts[i].Y, (X - Pts[i - 1].X) / FMath::Max(1.f, Pts[i].X - Pts[i - 1].X));
	return Pts.Last().Y;
}

// How far the front wheels turn at full input. A real steering wheel has one fixed lock, and a driver simply turns it
// less the faster the car goes; a key or a stick cannot do that (a key is all or nothing), so full input is scaled with
// speed the way racing sims do for keyboards and pads: everything the tyres have when parking, and at motorway speed the
// lock that gives a firm, deliberate lane change (about 0.45 g) rather than a spin. The car still goes exactly where
// its front wheels point; nothing follows the road for the driver.
float AOgCar::SteerLimit(float Speed) const
{
	const FOgTyre& T = Spec.TyreF;
	const float V2 = FMath::Max(Speed * Speed, 9.f);
	const float Grip = T.MuY * SurfaceGrip * (G + Spec.LiftK * Speed * Speed / Spec.MassKg);
	// Sideways acceleration that full input asks for: all of the grip when manoeuvring, 0.6 g by 60 km/h, 0.42 g at
	// 110 km/h and 0.34 g from 200 km/h up (a brisk motorway lane change is about 0.3 g).
	const float Fast = FMath::Lerp(0.62f, 0.5f, FMath::SmoothStep(16.f, 31.f, Speed)) - 0.06f * FMath::SmoothStep(31.f, 70.f, Speed);
	// That is the first part of a key press: a tap or a short hold is a measured lane change. Keeping the key down
	// keeps winding lock on, up to nearly all the grip, so a held key takes a fast bend or an emergency swerve.
	// A stick or a wheel has the whole range at once, in proportion to how far it is moved.
	// A key press goes straight to a firm turn (well over half the tyres' grip) and winds on a little more while held.
	// Above 200 km/h both come down a little: at 280 the same share of the grip is a much more violent move.
	const float VeryFast = FMath::SmoothStep(55.f, 85.f, Speed);
	const float Hard = Grip * FMath::Lerp(0.74f, 0.58f, VeryFast);
	const float Reach = bKeys ? FMath::Lerp(FMath::Max(Fast * G, Grip * FMath::Lerp(0.6f, 0.46f, VeryFast)), Hard, SteerHold) : Hard;
	const float Ask = FMath::Min(Grip * 0.95f, FMath::Lerp(Grip * 0.95f, Reach, FMath::SmoothStep(5.f, 17.f, Speed)));
	// Steer angle for that: the geometric part plus the front tyres' own slip at that load.
	// In a steady turn front and rear tyres both run at a slip angle and the two nearly cancel in the steering; what is
	// left is the car's small understeer margin. (Well below the limit a tyre makes its force at a fraction of its peak slip.)
	const float Use = FMath::Clamp(Ask / FMath::Max(Grip, 1.f), 0.f, 1.f);
	const float SlipAt = T.PeakSlipRad * (Use < 0.7f ? Use / (T.C * T.Bn) * 0.35f : FMath::Lerp(0.09f, 0.8f, (Use - 0.7f) / 0.3f));
	return FMath::Min(Spec.SteerMaxRad, Spec.WheelbaseM * Ask / V2 + SlipAt);
}

void AOgCar::ReadInputs(float Dt)
{
	float T = 0.f, B = 0.f, St = 0.f, Hand = 0.f;
	bAnalog = false; bDirect = false;
	if (bManual && ManualS < 5.f) { T = ManualT; B = ManualB; St = ManualS; Hand = ManualHand; bAnalog = true; bKeys = true; }
	else if ((bAuto || bManual) && Road)
	{
		// Test driver: pure pursuit on the lane centre ahead, P-control on speed.
		const float S = Road->DistanceOf(Pos);
		const float Look = 1800.f + FMath::Abs(Vx) * 100.f * 0.55f;
		const FVector Target = Road->At(S + Look, AutoLateral).GetLocation();
		const FVector Local = FTransform(FRotator(0, FMath::RadiansToDegrees(Heading), 0), Pos).InverseTransformPosition(Target);
		const float Alpha = FMath::Atan2(Local.Y, Local.X);
		AutoDelta = FMath::Clamp(FMath::Atan(2.f * Spec.WheelbaseM * FMath::Sin(Alpha) / (Look / 100.f)), -Spec.SteerMaxRad, Spec.SteerMaxRad);
		bDirect = true;
		const float Err = AutoKmh - SpeedKmh();
		T = FMath::Clamp(Err * 0.08f, 0.f, 1.f);
		B = FMath::Clamp(-Err * 0.05f, 0.f, 1.f);
		bAnalog = true;
		if (bManual) { T = ManualT; B = ManualB; }   // scripted pedals, lane-keeping steering (steer input >= 5)
	}
	else if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		// Keyboard, or any pad the system presents as a standard gamepad (Xbox and PlayStation controllers both do on
		// macOS). Whichever was touched last is in charge. Pad: left stick steers, RT/R2 throttle, LT/L2 brake,
		// A/Cross handbrake, right stick looks around (click it to look behind).
		auto Down = [PC](const FKey& K) { return PC->IsInputKeyDown(K) ? 1.f : 0.f; };
		auto Dead = [](float V, float Zone) { const float A = FMath::Abs(V); return A <= Zone ? 0.f : FMath::Sign(V) * (A - Zone) / (1.f - Zone); };
		const float PadT = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis), PadB = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis);
		const float PadS = Dead(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX), 0.12f), PadLook = Dead(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX), 0.35f);
		const float KeyT = FMath::Max(Down(EKeys::W), Down(EKeys::Up)), KeyB = FMath::Max(Down(EKeys::S), Down(EKeys::Down));
		const float KeyS = FMath::Clamp((Down(EKeys::D) + Down(EKeys::Right)) - (Down(EKeys::A) + Down(EKeys::Left)), -1.f, 1.f);
		const bool bPadNow = FMath::Abs(PadS) > 0.f || PadT > 0.03f || PadB > 0.03f || PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom);
		if (bPadNow) bPad = true; else if (KeyT + KeyB + FMath::Abs(KeyS) > 0.f) bPad = false;
		bAnalog = bPad;
		if (bPad) { T = PadT; B = PadB; St = FMath::Sign(PadS) * FMath::Pow(FMath::Abs(PadS), 1.5f); }
		else { T = KeyT; B = KeyB; St = KeyS; }
		Hand = FMath::Max(Down(EKeys::SpaceBar), Down(EKeys::Gamepad_FaceButton_Bottom));
		if (bFrozen) T = FMath::Max(PadT, Down(EKeys::W));   // menu: arrows move the selection, W / right trigger revs
		bHorn = PC->IsInputKeyDown(EKeys::H) || PC->IsInputKeyDown(EKeys::Gamepad_LeftThumbstick);
		// Look around: hold 1 (left), 3 (right), 2 (behind), or the right stick.
		LookTarget = (PC->IsInputKeyDown(EKeys::Two) || PC->IsInputKeyDown(EKeys::Gamepad_RightThumbstick)) ? 180.f : PC->IsInputKeyDown(EKeys::One) ? -90.f : PC->IsInputKeyDown(EKeys::Three) ? 90.f : PadLook * 100.f;

		// Pad rumble: impacts, the wall, ABS chatter and a sliding rear, so the hands know before the eyes do.
		Rumble = FMath::Max(0.f, Rumble - Dt * 2.5f);
		const bool bAbsNow = FMath::Max(FMath::Max(AbsCut[0], AbsCut[1]), FMath::Max(AbsCut[2], AbsCut[3])) > 0.05f;
		const float Big = bPad && !bFrozen ? FMath::Clamp(FMath::Max(Rumble, ScrapeAmt * 0.5f), 0.f, 1.f) : 0.f;
		const float Small = bPad && !bFrozen ? FMath::Clamp(FMath::Max(bAbsNow ? 0.3f : 0.f, Slide * 0.45f), 0.f, 1.f) : 0.f;
		if (Big > 0.02f || (RumbleBig != 0)) RumbleBig = PC->PlayDynamicForceFeedback(Big, 0.25f, true, false, true, false, (RumbleBig != 0) ? EDynamicForceFeedbackAction::Update : EDynamicForceFeedbackAction::Start, RumbleBig);
		if (Small > 0.02f || (RumbleSmall != 0)) RumbleSmall = PC->PlayDynamicForceFeedback(Small, 0.25f, false, true, false, true, (RumbleSmall != 0) ? EDynamicForceFeedbackAction::Update : EDynamicForceFeedbackAction::Start, RumbleSmall);
	}

	if (bFrozen) { B = 0.f; St = 0.f; Hand = 1.f; LookTarget = 0.f; }
	if (!bManual || ManualS >= 5.f) bKeys = !bAnalog;
	// Keys ramp like pedal travel; pads and scripts pass straight through.
	if (bAnalog) { InThrottle = T; InBrake = B; }
	else
	{
		InThrottle = FMath::Clamp(InThrottle + (T > 0.5f ? 7.f : -9.f) * Dt, 0.f, 1.f);
		InBrake = FMath::Clamp(InBrake + (B > 0.5f ? 9.f : -12.f) * Dt, 0.f, 1.f);
	}
	InHand = Hand;
	// The steering wheel. Keys: it turns at a hand's pace (quicker in town, calmer on the motorway), faster when
	// reversing the direction, and returns to centre by itself when let go, as a real wheel does through its caster.
	// A stick or a real wheel is followed directly.
	const float Kmh0 = FMath::Abs(SpeedKmh());
	const float In = FMath::GetMappedRangeValueClamped(FVector2f(60.f, 250.f), FVector2f(6.f, 4.5f), Kmh0);
	const float Back = FMath::GetMappedRangeValueClamped(FVector2f(60.f, 250.f), FVector2f(7.f, 5.5f), Kmh0);
	const float Rate = !bKeys ? 14.f : (FMath::Abs(St) < 0.01f ? Back : St * Steer < 0.f ? Back + In : In);
	Steer += FMath::Clamp(St - Steer, -Rate * Dt, Rate * Dt);
	InSteerRaw = St;
	// How long the key has been held the same way: 0 for the first third of a second, 1 after about a second.
	HoldTime = (bKeys && FMath::Abs(St) > 0.5f && St * HoldSign > 0.f) ? HoldTime + Dt : 0.f;
	HoldSign = FMath::Abs(St) > 0.5f ? FMath::Sign(St) : 0.f;
	const float HoldWant = FMath::SmoothStep(0.35f, 1.5f, HoldTime);
	SteerHold += FMath::Clamp(HoldWant - SteerHold, -4.f * Dt, 4.f * Dt);
}

// Tyre: combined-slip Pacejka. Longitudinal slip ratio and slip angle are each normalised by the slip where that
// direction peaks, combined into one slip magnitude, run through one curve, and the force is shared out along the slip
// direction. Grip scales with load to the power LS_EXP (a loaded tyre grips less per newton).
void AOgCar::TyreForce(const FOgTyre& T, float Load, float Kappa, float Alpha, float& Fx, float& Fy) const
{
	const float Sx = Kappa / T.PeakSlipRatio, Sy = FMath::Tan(Alpha) / FMath::Tan(T.PeakSlipRad);
	const float Sl = FMath::Sqrt(Sx * Sx + Sy * Sy);
	if (Sl < 1e-5f) { Fx = Fy = 0.f; return; }
	const float Shape = FMath::Sin(T.C * FMath::Atan(T.Bn * Sl));
	Fx = T.MuX * FMath::Pow(Load / T.Fz0, T.LsExpX - 1.f) * Load * Shape * Sx / Sl;
	Fy = -T.MuY * FMath::Pow(Load / T.Fz0, T.LsExpY - 1.f) * Load * Shape * Sy / Sl;
}

void AOgCar::Step(float Dt)
{
	const FOgCarSpec& S = Spec;
	if (bFrozen)
	{
		// Neutral: the engine revs freely against its own inertia, the car does not move.
		const float Want = S.IdleRPM + InThrottle * (S.MaxRPM * 0.93f - S.IdleRPM);
		Rpm += (Want - Rpm) * FMath::Min(1.f, Dt * (Want > Rpm ? 5.5f : 2.6f));
		Boost += ((InThrottle > 0.05f ? InThrottle * 0.5f : 0.f) - Boost) * FMath::Min(1.f, Dt * 3.f);
		Vx = Vy = YawRate = 0.f; AxF = AyF = 0.f; LastDelta = 0.f; Slide = Spin = Lock = 0.f;
		for (int32 i = 0; i < 4; ++i) { Omega[i] = 0.f; WheelSlip[i] = 0.f; }
		return;
	}
	float Thr = InThrottle * (1.f - 0.7f * EscAct), Brk = InBrake;
	// Brake pedal at a standstill selects reverse; throttle while rolling backwards brakes first.
	if (Brk > 0.1f && Thr < 0.05f && Vx < 0.8f) { bReverse = true; Thr = Brk; Brk = 0.f; }
	else
	{
		bReverse = false;
		if (Vx < -0.5f && Thr > 0.f) { Brk = 1.f; Thr = 0.f; }
	}

	const float Speed = FMath::Sqrt(Vx * Vx + Vy * Vy);
	const float W = S.MassKg * G, L = S.WheelbaseM;
	const float A = L * (1.f - S.FrontWeight), B = L * S.FrontWeight;   // CG to front / rear axle

	// ---- steering: the input turns the front wheels. That is all. (Keys get a slightly progressive response so the
	// first part of the travel is fine control.) The test driver steers the same wheels through AutoDelta.
	float Delta = Steer * SteerLimit(Speed);
	if (bDirect) Delta = AutoDelta;
	RoadRel += (YawRate - RoadCurv * Vx) * Dt;
	LastDelta = Delta;
	const float Cd = FMath::Cos(Delta), Sd = FMath::Sin(Delta);

	// ---- wheel loads: static weight, longitudinal transfer, lateral transfer split front/rear by roll stiffness, aero.
	const float DLong = S.MassKg * AxF * S.CgHeightM / L;
	const float LatF = S.MassKg * AyF * S.CgHeightM / S.TrackF * S.FrontRollShare;
	const float LatR = S.MassKg * AyF * S.CgHeightM / S.TrackR * (1.f - S.FrontRollShare);
	const float Down = S.LiftK * Vx * Vx;
	const float StatF = W * B / L * 0.5f + Down * 0.45f * 0.5f - DLong * 0.5f, StatR = W * A / L * 0.5f + Down * 0.55f * 0.5f + DLong * 0.5f;
	Fz[0] = FMath::Max(60.f, StatF + LatF); Fz[1] = FMath::Max(60.f, StatF - LatF);   // turning right loads the left wheels
	Fz[2] = FMath::Max(60.f, StatR + LatR); Fz[3] = FMath::Max(60.f, StatR - LatR);

	// ---- gearbox
	const int32 NGears = S.Gears.Num();
	ShiftT = FMath::Max(0.f, ShiftT - Dt);
	float Ratio = S.Gears[GearNum - 1] * S.FinalDrive;
	const float AxleOmega = 0.5f * (Omega[2] + Omega[3]);
	const float AxleRpm = FMath::Abs(AxleOmega) * RpmPerRadS;
	const float RoadRpm = FMath::Abs(Vx) / S.TyreR.Radius * RpmPerRadS;   // what the engine would turn without wheelspin
	LoadSm = Thr > LoadSm ? FMath::Min(Thr, LoadSm + 6.f * Dt) : FMath::Max(Thr, LoadSm - 0.5f * Dt);   // lifts are forgotten slowly: no gear hunting
	if (!bReverse && ShiftT <= 0.f)
	{
		int32 Ng = GearNum;
		if (bAutoBox)
		{
			// Automatic: the shift point follows the throttle (short-shifts when cruising, kicks down when floored).
			const float Up = FMath::Lerp(S.MaxRPM * 0.4f, S.MaxRPM - 200.f, LoadSm);
			if (RoadRpm * Ratio > Up && GearNum < NGears) ++Ng;
			else if (GearNum > 1)
			{
				const float Lower = RoadRpm * S.Gears[GearNum - 2] * S.FinalDrive;
				if (Lower < Up * 0.78f && Lower < S.MaxRPM - 700.f) --Ng;
			}
		}
		else
		{
			if (WantShift > 0 && GearNum < NGears) ++Ng;
			else if (WantShift < 0 && GearNum > 1 && RoadRpm * S.Gears[GearNum - 2] * S.FinalDrive < S.MaxRPM + 300.f) --Ng;
		}
		WantShift = 0;
		if (Ng != GearNum)
		{
			const bool bUp = Ng > GearNum;
			if (bUp && Thr > 0.6f && Rpm > S.MaxRPM * 0.7f) { ShiftKick = 1.f; if (ShiftWaves.Num()) UGameplayStatics::PlaySound2D(this, ShiftWaves[FMath::RandHelper(ShiftWaves.Num())], 0.5f, FMath::FRandRange(0.92f, 1.08f)); }
			GearNum = Ng; ShiftT = bUp ? S.ShiftUpS : S.ShiftDnS;
			Ratio = S.Gears[GearNum - 1] * S.FinalDrive;
		}
	}

	// ---- engine: its speed comes from the driven wheels (so wheelspin revs it), with clutch slip off the line.
	float NewRpm = AxleRpm * Ratio;
	const bool bLaunch = GearNum == 1 && Thr > 0.05f && !bReverse && NewRpm < S.MaxRPM * (0.36f + Thr * 0.3f);
	if (bLaunch) NewRpm = S.MaxRPM * (0.36f + Thr * 0.3f);
	NewRpm = FMath::Clamp(NewRpm, S.IdleRPM, S.MaxRPM + 300.f);
	{
		// Turbo lag from engine.ini LAG_UP / LAG_DN; spools faster the harder the engine is working.
		// Assetto Corsa's turbo: the boost asked for is throttle^GAMMA, reached through the mod's own lag (the rpm part is
		// already in the torque curve). Lifting dumps it quickly through the blow-off valve.
		const float Target = Thr > 0.05f ? FMath::Pow(Thr, S.BoostGamma) : 0.f;
		const float Tau = Target > Boost ? FMath::Min(S.TurboSpoolS, 1.2f) : S.TurboFallS * 0.25f;
		Boost += (Target - Boost) * (1.f - FMath::Exp(-Dt / FMath::Max(Tau, 0.01f)));
	}
	LimiterCut = FMath::Max(0.f, LimiterCut - Dt);
	if (AxleRpm * Ratio >= S.MaxRPM) LimiterCut = 0.05f;   // hard cut: the limiter stutters

	// Traction control (electronics.ini slip limit): trims engine torque while a driven wheel is past its slip limit.
	const float RearRef = FMath::Max(FMath::Abs(Vx), 2.5f);
	const float KDrive = FMath::Max(Omega[2], Omega[3]) * S.TyreR.Radius / RearRef - FMath::Abs(Vx) / RearRef;
	// A tyre spinning at its best slip for traction has almost nothing left to hold the car sideways, so the limit
	// comes down as soon as the car is cornering or the rear starts to move: straight-line launches get the full
	// slip, a powered lane change keeps the rear planted.
	const float RearSide = FMath::Abs(FMath::Atan2(Vy - B * YawRate, FMath::Max(FMath::Abs(Vx), 3.f))) / S.TyreR.PeakSlipRad;
	const float SideUse = FMath::Clamp(FMath::Max(FMath::Abs(AyF) / (0.45f * G), RearSide * 2.5f), 0.f, 1.f);
	const float TcLimit = S.TyreR.PeakSlipRatio * FMath::Lerp(0.9f, 0.3f, SideUse);
	if (bTC && KDrive > TcLimit) TcCut = FMath::Min(0.97f, TcCut + 30.f * Dt * (KDrive / TcLimit - 1.f + 0.3f));
	else TcCut = FMath::Max(0.f, TcCut - 5.f * Dt);

	float EngTorque = 0.f;   // at the crank, Nm
	if (bReverse) { EngTorque = Vx > -12.f ? -Thr * S.PeakTorqueNm * 0.5f : 0.f; NewRpm = S.IdleRPM + Thr * 2500.f; }
	else if (ShiftT <= 0.f)
	{
		const float Off = Curve(S.OffBoost, NewRpm), Full = Curve(S.Torque, NewRpm);
		// A hurt engine makes less power, misfires, and fades as it overheats.
		const float Heat = Dmg.TempC < 112.f ? 1.f : FMath::Lerp(1.f, 0.3f, FMath::Clamp((Dmg.TempC - 112.f) / 24.f, 0.f, 1.f));
		const float EngK = FMath::Lerp(0.f, 1.f, FMath::Clamp(Dmg.Engine * 1.05f, 0.f, 1.f)) * Heat * (1.f - MisfireCut);
		const float Drive = LimiterCut > 0.f ? 0.f : S.PeakTorqueNm * (Off + (Full - Off) * Boost) * Thr * (1.f - TcCut) * EngK;
		const float EngBrake = AxleOmega > 2.f ? S.CoastTorqueNm * (NewRpm / S.MaxRPM) : 0.f;   // engine.ini COAST_REF
		EngTorque = Drive - (1.f - Thr) * EngBrake;
	}
	const bool bCoupled = ShiftT <= 0.f;
	const float GearR = bReverse ? S.Gears[0] * S.FinalDrive : Ratio;
	const float AxleTorque = EngTorque * GearR * 0.94f;   // through gearbox and final drive, to the differential

	// Limited-slip differential (drivetrain.ini POWER / COAST / PRELOAD): resists a speed difference between the rear
	// wheels with up to lock x input torque + preload.
	const float LockMax = (EngTorque >= 0.f ? S.DiffPower : S.DiffCoast) * FMath::Abs(AxleTorque) * 0.5f + S.DiffPreloadNm;
	const float DiffT = FMath::Clamp(500.f * (Omega[3] - Omega[2]), -LockMax, LockMax);   // + speeds up the left wheel

	// ---- each wheel: slip from its own spin and the ground speed under it, tyre force, then its spin is integrated.
	// Brakes: never weaker than it takes to bring the front tyres to their limit with the weight thrown forward
	// (several of the mods are under-braked for the speeds driven here); ABS trims the rest.
	const float BrakeNeed = 1.25f * S.TyreF.MuX * (0.72f * W * 0.5f) * S.TyreF.Radius / FMath::Max(S.BrakeFront, 0.4f);
	const float BrakeMax = FMath::Max(S.BrakeTorqueNm, BrakeNeed);
	const float BrakeF = Brk * BrakeMax * S.BrakeFront;
	float FX = 0.f, FY = 0.f, Mz = 0.f, SlipMax = 0.f, RackF = 0.f;
	Spin = 0.f; Lock = 0.f;
	for (int32 i = 0; i < 4; ++i)
	{
		const bool bFront = i < 2;
		const FOgTyre& T = bFront ? S.TyreF : S.TyreR;
		const float X = bFront ? A : -B, Y = (i % 2 == 0 ? -0.5f : 0.5f) * (bFront ? S.TrackF : S.TrackR);
		const float Vxi = Vx - YawRate * Y, Vyi = Vy + YawRate * X;
		// A wheel knocked out of line points its own way: the steering angle plus whatever the hit bent into it.
		const float WheelSteer = (bFront ? Delta : 0.f) + Dmg.Toe[i];
		const float C = Dmg.Toe[i] == 0.f ? (bFront ? Cd : 1.f) : FMath::Cos(WheelSteer), Sn = Dmg.Toe[i] == 0.f ? (bFront ? Sd : 0.f) : FMath::Sin(WheelSteer);
		const float Vxw = Vxi * C + Vyi * Sn, Vyw = -Vxi * Sn + Vyi * C;
		const float Ref = FMath::Max(FMath::Abs(Vxw), 2.5f);
		const float Kappa = (Omega[i] * T.Radius - Vxw) / Ref;
		const float Alpha = FMath::Atan2(Vyw, FMath::Max(FMath::Abs(Vxw), 3.f));
		float Fxw, Fyw, Fx2, Fy2;
		TyreForce(T, Fz[i], Kappa, Alpha, Fxw, Fyw);
		// Grip left in this tyre: the surface (rain, snow), its pressure (a flat squirms on its sidewall), camber knocked
		// out of true, and a collapsed corner that no longer holds it square to the road.
		const float GripK = SurfaceGrip * FMath::Lerp(0.42f, 1.f, Dmg.Tyre[i]) * (1.f - 0.035f * FMath::Min(FMath::Abs(Dmg.Camber[i]), 8.f)) * (1.f - 0.18f * Dmg.Susp[i]);
		Fxw *= GripK; Fyw *= GripK;
		TyreForce(T, Fz[i], Kappa + 0.004f, Alpha, Fx2, Fy2);
		const float Stiff = FMath::Max(0.f, (Fx2 - Fxw) / 0.004f);   // dFx/dslip, for a stable (implicit) spin update
		if (Brk > 0.05f && Fxw < 0.f) Fxw *= 1.1f;   // warm brakes, loaded tyres: a little extra bite in a straight stop
		if (bFront) { RackF += -Fyw * (0.03f + 0.012f * FMath::Abs(Fyw) / FMath::Max(Fz[i], 500.f)); }   // self-aligning torque at the kingpin (pneumatic trail shrinks towards the limit)

		// ABS (electronics.ini): releases a wheel's brake while it is past the slip limit. The handbrake bypasses it.
		const float KLim = T.PeakSlipRatio * (bFront ? 1.1f : 0.45f);   // rear held well short of its peak (brake-force distribution): it keeps steering the car straight
		if (Brk > 0.02f && Kappa < -KLim && FMath::Abs(Vxw) > 2.f) AbsCut[i] = FMath::Min(0.95f, AbsCut[i] + 40.f * Dt * (-Kappa / KLim - 1.f + 0.3f));
		else AbsCut[i] = FMath::Max(0.f, AbsCut[i] - 9.f * Dt);
		float BrakeT = (bFront ? BrakeF : Brk * BrakeMax * (1.f - S.BrakeFront)) * (1.f - AbsCut[i]);
		if (!bFront && InHand > 0.5f) BrakeT += FMath::Max(S.HandbrakeTorqueNm, 2500.f);

		// Spin: I dw/dt = drive - tyre reaction - brake - rolling. Driven wheels also carry the engine's inertia through the gears.
		float Inertia = T.Inertia, Drive = 0.f;
		if (!bFront)
		{
			if (bCoupled) Inertia += S.EngineInertia * GearR * GearR * 0.25f;
			Drive = AxleTorque * (1.f - S.DriveFront) * 0.5f + (i == 2 ? DiffT : -DiffT);
		}
		else if (S.DriveFront > 0.f) Drive = AxleTorque * S.DriveFront * 0.5f;   // all-wheel drive: the front axle takes its share
		const float RollK = 0.012f + 0.22f * (1.f - Dmg.Tyre[i]) + 0.04f * Dmg.Bent[i];   // a flat or buckled wheel drags
		const float Free = Drive - Fxw * T.Radius - FMath::Sign(Omega[i]) * RollK * Fz[i] * T.Radius;
		float NewOmega = Omega[i] + Dt * Free / (Inertia + Dt * Stiff * T.Radius * T.Radius / Ref);
		// Brakes oppose rotation and can stop the wheel but never reverse it.
		const float BrakeDv = Dt * BrakeT / (Inertia + Dt * Stiff * T.Radius * T.Radius / Ref);
		if (FMath::Abs(NewOmega) <= BrakeDv) NewOmega = 0.f; else NewOmega -= FMath::Sign(NewOmega) * BrakeDv;
		Omega[i] = NewOmega;

		const float Fxc = Fxw * C - Fyw * Sn, Fyc = Fxw * Sn + Fyw * C;
		FX += Fxc; FY += Fyc; Mz += X * Fyc - Y * Fxc;
		SlipMax = FMath::Max(SlipMax, FMath::Abs(Alpha) / T.PeakSlipRad);
		if (!bFront) Spin = FMath::Max(Spin, FMath::Clamp((Kappa - T.PeakSlipRatio) / 0.5f, 0.f, 1.f));
		Lock = FMath::Max(Lock, FMath::Abs(Vxw) > 3.f ? FMath::Clamp((-Kappa - 0.3f) / 0.5f, 0.f, 1.f) : 0.f);
		WheelSlip[i] = FMath::Max(FMath::Abs(Kappa) / T.PeakSlipRatio, FMath::Abs(Alpha) / T.PeakSlipRad);
	}
	Rpm += (NewRpm - Rpm) * FMath::Min(1.f, Dt * 30.f);
	SteerTorque += (RackF - SteerTorque) * FMath::Min(1.f, Dt * 60.f);   // Nm at the road wheels; a wheel's force feedback divides this by its steering ratio

	const float Drag = S.DragK * (1.f + Dmg.Body) * Vx * FMath::Abs(Vx);
	// Wind: a side gust pushes on the body (more on the tail, so it also turns the car a little).
	{
		const float Ch0 = FMath::Cos(Heading), Sh0 = FMath::Sin(Heading);
		const float Wy = -Sh0 * Wind.X + Ch0 * Wind.Y;
		const float Fw = 1.25f * Wy * FMath::Abs(Wy) * (1.f + FMath::Abs(Vx) / 60.f);
		FY += Fw; Mz -= Fw * 0.25f;
	}
	const float Ax = (FX - Drag) / S.MassKg - G * Grade;
	const float Ay = FY / S.MassKg;
	// Stability control (with traction control, T), the way a road car's works: it knows how fast the car should be
	// turning for the steering angle and speed, compares that with how fast it is turning, and brakes single wheels
	// to close the gap. It only acts when the two disagree clearly or the rear tyres are sliding, and its pull is
	// proportional, so it settles the car instead of flicking it the other way. Off with the handbrake.
	{
		const float Vf = FMath::Max(Vx, 3.f);
		const float GripNow = S.TyreR.MuY * SurfaceGrip * G;
		float Want = Vf * Delta / (L * (1.f + FMath::Square(Vf / 30.f)));
		Want = FMath::Clamp(Want, -0.85f * GripNow / Vf, 0.85f * GripNow / Vf);
		const float Err = Want - YawRate;
		const float AlphaR = FMath::Atan2(Vy - B * YawRate, FMath::Max(FMath::Abs(Vx), 3.f));
		const float Sliding = FMath::Clamp((FMath::Abs(AlphaR) - S.TyreR.PeakSlipRad * 0.6f) / 0.04f, 0.f, 1.f);
		static const bool bNoEsc = FParse::Param(FCommandLine::Get(), TEXT("OgNoESC"));
		const float Act = (bTC && !bNoEsc && InHand < 0.5f && Vx > 8.f) ? FMath::Max(Sliding, FMath::SmoothStep(0.05f, 0.16f, FMath::Abs(Err))) : 0.f;
		EscAct += (Act - EscAct) * FMath::Min(1.f, Dt * (Act > EscAct ? 40.f : 6.f));
		const float MzMax = 0.55f * W * S.TrackF * 0.5f;
		Mz += FMath::Clamp(Err * S.YawInertia * 7.f, -MzMax, MzMax) * EscAct;
	}
	const float RDot = Mz / S.YawInertia;

	const float Vx0 = Vx;
	Vx += (Ax + Vy * YawRate) * Dt;
	Vy += (Ay - Vx0 * YawRate) * Dt;
	YawRate += RDot * Dt;
	if (Thr < 0.02f && Speed < 0.6f && !bReverse) { Vx *= 0.9f; Vy *= 0.9f; YawRate *= 0.9f; }   // come to rest

	// Load transfer follows the body's motion on its springs, not the instant force.
	const float K = FMath::Min(1.f, Dt * 9.f);
	AxF += (Ax - AxF) * K;
	AyF += (Ay - AyF) * K;

	Heading += YawRate * Dt;
	const float Ch = FMath::Cos(Heading), Sh = FMath::Sin(Heading);
	Pos.X += (Ch * Vx - Sh * Vy) * Dt * 100.f;
	Pos.Y += (Sh * Vx + Ch * Vy) * Dt * 100.f;
	Slide = FMath::Clamp((SlipMax - 1.0f) / 1.6f, 0.f, 1.f) * FMath::Min(1.f, Speed / 8.f);
}

void AOgCar::ResolveRoad(float Dt)
{
	if (!Road) return;
	const float D = Road->DistanceOf(Pos);
	const FTransform T = Road->At(D, 0);
	const FVector Fwd = T.GetRotation().GetForwardVector();
	const FVector2D F2 = FVector2D(Fwd).GetSafeNormal(), R2(-F2.Y, F2.X);
	const float Lat = FVector2D::DotProduct(FVector2D(Pos - T.GetLocation()), R2) / 100.f;
	const FVector2D CarF(FMath::Cos(Heading), FMath::Sin(Heading)), CarR(-CarF.Y, CarF.X);
	const float CosRel = FVector2D::DotProduct(CarF, F2), SinRel = FVector2D::DotProduct(CarF, R2);
	Grade = Fwd.Z * CosRel;
	{
		// Heading relative to the road and how fast it is changing (road curvature removed), for the steering assist.
		const FVector Fwd2 = Road->At(D + 500.f, 0).GetRotation().GetForwardVector();
		RoadCurv = FMath::Asin(FMath::Clamp(FVector2D::CrossProduct(F2, FVector2D(Fwd2).GetSafeNormal()), -1.f, 1.f)) / 5.f;   // rad per m
		RoadRel = FMath::Asin(FMath::Clamp(SinRel, -1.f, 1.f));
		YawRelRate = YawRate - RoadCurv * Vx;
	}

	// Barriers: scrape and deflect, never a dead stop. A square hit still costs most of the speed.
	const float HalfW = 0.98f + FMath::Abs(SinRel) * 1.6f;
	const float Lmin = WallOuter + HalfW, Lmax = WallMedian - HalfW;
	RoomL = Lat - Lmin; RoomR = Lmax - Lat;
	if (Dt > 1e-4f) { LatVelF += ((Lat - DbgLat) / Dt - LatVelF) * FMath::Min(1.f, Dt * 10.f); if (FMath::Abs(Lat - DbgLat) > 2.f) LatVelF = 0.f; }
	if (Lat < Lmin || Lat > Lmax)
	{
		const float Side = Lat > Lmax ? 1.f : -1.f;
		const FVector2D N = R2 * Side;
		FVector2D Wv = CarF * Vx + CarR * Vy;
		const float Vn = FVector2D::DotProduct(Wv, N);
		if (Vn > 0.f)
		{
			Wv -= N * (1.3f * Vn);
			Wv *= FMath::Max(0.68f, 1.f - Vn * 0.022f);
			Vx = FVector2D::DotProduct(Wv, CarF);
			Vy = FVector2D::DotProduct(Wv, CarR);
			YawRate = YawRate * 0.4f - SinRel * 2.2f;   // the wall straightens the car out
			Heading -= RoadRel * 0.35f;
			for (int32 i = 0; i < 4; ++i) Omega[i] = Vx / (i < 2 ? Spec.TyreF.Radius : Spec.TyreR.Radius);
			ShiftKick = FMath::Max(ShiftKick, FMath::Min(1.f, Vn * 0.15f));
			const float Now = GetWorld()->GetTimeSeconds();
			ScrapeAmt = FMath::Max(ScrapeAmt, FMath::Clamp(FMath::Abs(Vx) / 40.f, 0.25f, 1.f));
			if (Vn > 1.5f && Now - LastScrape > 1.2f)
			{
				// The first touch is a thud; staying on the wall is the scrape loop, not the thud again and again.
				LastScrape = Now;
				if (WallHits.Num()) UGameplayStatics::PlaySound2D(this, WallHits[FMath::RandHelper(WallHits.Num())], FMath::Clamp(Vn / 10.f, 0.3f, 1.f), FMath::FRandRange(0.94f, 1.04f));
				for (int32 k = 0; k < 3; ++k) EmitPuff(Pos + FVector(R2.X, R2.Y, 0.f) * Side * 90.f, 0.6f);
				Rumble = FMath::Max(Rumble, FMath::Clamp(Vn / 8.f, 0.3f, 1.f));
			}
			else if (Vn > 0.2f) LastScrape = FMath::Max(LastScrape, Now - 1.0f);
			if (Vn > 0.6f)
			{
				// Which part of the car meets the wall: the leading corner when it arrives at an angle, somewhere along
				// the flank when it is running parallel. The wall drags backwards along the body.
				const float HalfLen = Spec.WheelbaseM * 0.5f + 0.95f, HalfWid = Spec.TrackF * 0.5f + 0.14f;
				const float Nose = FMath::Clamp(SinRel * Side / 0.12f, -1.f, 1.f);
				const float Along = FMath::Abs(Nose) > 0.35f ? Nose * HalfLen * 0.85f : FMath::FRandRange(-0.75f, 0.75f) * HalfLen;
				ApplyHit(FVector2D(Along, FVector2D::DotProduct(N, CarR) > 0.f ? HalfWid : -HalfWid), Vn * 1.25f, FVector2D(-1.f, 0.f) * FMath::Abs(Vx) - FVector2D(0.f, FVector2D::DotProduct(N, CarR)) * Vn, 0.5f);
			}
			if (Vn > 3.3f && Now - LastCrashTime > 1.5f) { LastCrashTime = Now; OnCrash.Broadcast(nullptr, Vn * 3.6f); }
		}
		const float Over = Lat > Lmax ? Lat - Lmax : Lat - Lmin;
		Pos -= FVector(R2.X, R2.Y, 0.f) * Over * 100.f;
	}
	Pos.Z = T.GetLocation().Z;
	DbgLat = Lat;
}

FVector AOgCar::Impact(float OtherMassKg, const FVector& OtherVel, const FVector& OtherPos, AActor* Other, const FVector2D& OtherFwd, const FVector& OtherSizeM)
{
	// Where the two bodies actually touch: the nearest point of the other vehicle's outline to this car. The blow
	// acts along the line to that point (the flank of a truck pushes sideways, its tail pushes back), as a mostly
	// plastic impulse with both real masses.
	const FVector2D CarF(FMath::Cos(Heading), FMath::Sin(Heading)), CarR(-CarF.Y, CarF.X);
	const FVector2D C2 = FVector2D(OtherPos - Pos) / 100.f;
	FVector2D N = C2.GetSafeNormal();
	if (!OtherFwd.IsNearlyZero() && OtherSizeM.X > 0.f)
	{
		const FVector2D Of = OtherFwd.GetSafeNormal(), Or(-Of.Y, Of.X);
		const float Lx = FMath::Clamp(FVector2D::DotProduct(-C2, Of), -OtherSizeM.X * 0.5f, OtherSizeM.X * 0.5f), Ly = FMath::Clamp(FVector2D::DotProduct(-C2, Or), -OtherSizeM.Y * 0.5f, OtherSizeM.Y * 0.5f);
		const FVector2D Q = C2 + Of * Lx + Or * Ly;
		if (Q.SizeSquared() > 0.04f) N = Q.GetSafeNormal();
	}
	if (N.IsNearlyZero()) N = CarF;
	FVector2D V1 = CarF * Vx + CarR * Vy;
	FVector2D V2 = FVector2D(OtherVel) / 100.f;
	const float Closing = FVector2D::DotProduct(V1 - V2, N);
	if (Closing <= 0.f) return OtherVel;
	const float J = 1.25f * Closing / (1.f / Spec.MassKg + 1.f / OtherMassKg);
	{
		// What the bodywork sees: where the blow landed, how much speed it cost, which way the other surface was moving
		// across this car (a square hit pushes in, a glancing one drags along), and how high the other vehicle stands.
		const FVector2D Rel = V2 - V1;
		ApplyHit(FVector2D(FVector2D::DotProduct(N, CarF), FVector2D::DotProduct(N, CarR)), J / Spec.MassKg,
			FVector2D(FVector2D::DotProduct(Rel, CarF), FVector2D::DotProduct(Rel, CarR)), OtherSizeM.Z > 0.f ? FMath::Clamp(OtherSizeM.Z * 0.36f, 0.4f, 0.95f) : 0.58f);
	}
	V1 -= N * (J / Spec.MassKg);
	V2 += N * (J / OtherMassKg);
	Vx = FVector2D::DotProduct(V1, CarF);
	Vy = FVector2D::DotProduct(V1, CarR);
	// An off-centre hit spins the car.
	const float Off = FVector2D::DotProduct(N, CarR);
	YawRate += FMath::Clamp(-Off * Closing * 0.09f, -2.2f, 2.2f) * FMath::Sign(FVector2D::DotProduct(N, CarF));
	ShiftKick = 1.f;
	for (int32 i = 0; i < 4; ++i) Omega[i] = Vx / (i < 2 ? Spec.TyreF.Radius : Spec.TyreR.Radius);
	const float Now = GetWorld()->GetTimeSeconds();
	{
		const TArray<TObjectPtr<USoundWave>>& Set = (Closing > 14.f && HeavyHits.Num()) ? HeavyHits : LightHits.Num() ? LightHits : HeavyHits;
		if (Set.Num()) UGameplayStatics::PlaySound2D(this, Set[FMath::RandHelper(Set.Num())], FMath::Clamp(0.45f + Closing / 40.f, 0.45f, 1.f), FMath::FRandRange(0.96f, 1.03f));
		else if (CrashWave) UGameplayStatics::PlaySound2D(this, CrashWave, FMath::Clamp(Closing / 25.f, 0.25f, 1.f), 1.f);
		Rumble = 1.f;
	}
	for (int32 i = 0; i < 8; ++i) EmitPuff(FVector(OtherPos.X, OtherPos.Y, Pos.Z) * 0.5f + Pos * 0.5f, 1.f);
	if (Now - LastCrashTime > 0.5f) { LastCrashTime = Now; OnCrash.Broadcast(Other, Closing * 3.6f); }
	return FVector(V2.X, V2.Y, 0.f) * 100.f;
}

void AOgCar::UpdateVisuals(float Dt)
{
	const FOgCarSpec& S = Spec;
	// Body on its springs: roll and pitch angles from the real spring rates, as a damped spring so it settles like a car.
	const float L = S.WheelbaseM, A = L * (1.f - S.FrontWeight), B = L * S.FrontWeight;
	const float RollK = (S.SpringF * S.TrackF * S.TrackF + S.SpringR * S.TrackR * S.TrackR) * 0.5f * 1.25f;   // + anti-roll bars
	const float PitchK = 2.f * (S.SpringF * A * A + S.SpringR * B * B);
	const float RoadPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Grade, -1.f, 1.f)));
	ShiftKick = FMath::Max(0.f, ShiftKick - Dt * 7.f);
	// A flat tyre or a collapsed corner drops that corner of the body.
	float Drop[4];
	for (int32 i = 0; i < 4; ++i) Drop[i] = (1.f - Dmg.Tyre[i]) * 5.5f + Dmg.Susp[i] * 7.f;   // cm
	const float SagRoll = FMath::RadiansToDegrees(FMath::Atan(((Drop[1] + Drop[3]) - (Drop[0] + Drop[2])) * 0.5f / (S.TrackF * 100.f)));
	const float SagPitch = FMath::RadiansToDegrees(FMath::Atan(((Drop[2] + Drop[3]) - (Drop[0] + Drop[1])) * 0.5f / (S.WheelbaseM * 100.f)));
	const float TargetRoll = FMath::Clamp(FMath::RadiansToDegrees(-S.MassKg * AyF * S.CgHeightM / RollK) * 1.3f, -4.f, 4.f) + SagRoll;
	const float TargetPitch = FMath::Clamp(FMath::RadiansToDegrees(S.MassKg * AxF * S.CgHeightM / PitchK) * 1.6f + ShiftKick * 0.3f, -2.5f, 2.5f) + SagPitch;
	const float Wn = 2.f * PI * 2.2f, Zeta = 0.85f;   // well damped: the body settles, it does not bob
	RollVel += (Wn * Wn * (TargetRoll - BodyRoll) - 2.f * Zeta * Wn * RollVel) * Dt; BodyRoll += RollVel * Dt;
	PitchVel += (Wn * Wn * (TargetPitch - BodyPitch) - 2.f * Zeta * Wn * PitchVel) * Dt; BodyPitch += PitchVel * Dt;
	SetActorLocationAndRotation(Pos, FRotator(RoadPitch + BodyPitch, FMath::RadiansToDegrees(Heading), BodyRoll), false, nullptr, ETeleportType::None);

	// Just recovered from a crash: the car flashes while traffic cannot touch it.
	if (GhostT > 0.f || !Mesh->IsVisible())
	{
		GhostT = FMath::Max(0.f, GhostT - Dt);
		const bool bShow = GhostT <= 0.f || FMath::Fmod(GhostT, 0.18f) < 0.11f;
		Mesh->SetVisibility(bShow);
		for (UStaticMeshComponent* Wv : WheelVis) Wv->SetVisibility(bShow);
		for (UStaticMeshComponent* Pv : {SteerVis.Get(), BrakeVis.Get(), HeadVis.Get()}) if (Pv) Pv->SetVisibility(bShow);
		for (UStaticMeshComponent* Pv : NeedleVis) if (Pv) Pv->SetVisibility(bShow);
	}

	// Wheels: each one sits exactly on the road under its hub (world space), whatever the body is doing above it,
	// and turns at its own speed from the model (so wheelspin and locked brakes show).
	const FTransform Body = GetActorTransform();
	const FQuat Flat(FRotator(RoadPitch, FMath::RadiansToDegrees(Heading), 0.f));   // road plane, no body roll or pitch
	for (int32 i = 0; i < 4; ++i)
	{
		// Shown spin is capped: beyond about 6 turns a second a real wheel is a blur, and drawing the true angle each
		// frame makes the spokes strobe and appear to wobble.
		const float Shown = FMath::Clamp(Omega[i], -38.f, 38.f);
		WheelAngle[i] = FMath::Fmod(WheelAngle[i] + FMath::RadiansToDegrees(Shown) * Dt, 360.f);
		const FVector Hub = FVector(S.WheelPos[i].X, S.WheelPos[i].Y, 0.f);
		FVector World = Pos + Flat.RotateVector(Hub);
		World += Flat.GetUpVector() * (S.WheelVisRadiusCm - (1.f - Dmg.Tyre[i]) * 4.5f);   // a flat sits on its rim
		// steer (about up) * camber (about the car's long axis) * spin (about the wheel's own axle)
		// steer + bent toe (about up) * camber, knocked-out camber and the wobble of a buckled rim * spin
		const float Wobble = Dmg.Bent[i] * 3.5f * FMath::Sin(FMath::DegreesToRadians(WheelAngle[i]));
		const FQuat Local = FQuat(FRotator(0.f, (i < 2 ? FMath::RadiansToDegrees(LastDelta) : 0.f) + FMath::RadiansToDegrees(Dmg.Toe[i]), 0.f)) * FQuat(FRotator(0.f, 0.f, S.WheelRoll[i] + Dmg.Camber[i] * (i % 2 == 0 ? 1.f : -1.f) + Wobble)) * FQuat(FRotator(-WheelAngle[i], 0.f, 0.f));
		WheelVis[i]->SetWorldLocationAndRotation(World, Flat * Local);
	}

	// Steering wheel turns with the front wheels (through the car's real steering ratio).
	if (SteerVis)
	{
		const float Target = FMath::Clamp(LastDelta / FMath::Max(S.SteerMaxRad, 0.01f), -1.f, 1.f) * S.SteerLockDeg;
		SteerShown = FMath::FInterpTo(SteerShown, Target, Dt, 14.f);
		SteerVis->SetRelativeRotation(FQuat(S.SteerAxis, FMath::DegreesToRadians(-SteerShown)));
	}
	// Brake lights on the pedal (dim tail lights with the headlights); headlight lenses glow when switched on.
	const float BrakeGlow = (InBrake > 0.03f && !bReverse) ? 45.f : bLights ? 5.f : 0.2f;
	const float TailK = (Dmg.bTailL ? 0.5f : 0.f) + (Dmg.bTailR ? 0.5f : 0.f);
	for (UMaterialInstanceDynamic* M : BrakeMids) if (M) M->SetScalarParameterValue(TEXT("Emissive"), BrakeGlow * TailK);
	// Headlamp lenses glow from outside only: on some models the lens material also covers faces that show from the driver's seat.
	for (UMaterialInstanceDynamic* M : HeadMids) if (M) M->SetScalarParameterValue(TEXT("Emissive"), bLights && CamMode != 2 ? 14.f * ((Dmg.bHeadL ? 0.5f : 0.f) + (Dmg.bHeadR ? 0.5f : 0.f)) : 0.3f);
	if (bLights) { HeadL->SetVisibility(Dmg.bHeadL); HeadR->SetVisibility(Dmg.bHeadR); }
	for (int32 i = 0; i < DashText.Num(); ++i)
	{
		const FString& Ty = DashType[i];
		DashText[i]->SetText(FText::FromString(Ty == TEXT("GEAR") ? (bReverse ? FString(TEXT("R")) : FString::FromInt(GearNum)) : Ty == TEXT("SPEED") ? FString::FromInt(FMath::RoundToInt(FMath::Abs(SpeedKmh()))) : FString::FromInt(FMath::RoundToInt(Rpm / 10.f) * 10)));
	}
	for (int32 i = 0; i < NeedleVis.Num() && i < S.Needles.Num(); ++i)
	{
		if (!NeedleVis[i]) continue;
		const FOgNeedle& Ne = S.Needles[i];
		const float Raw = Ne.Type == TEXT("RPM") ? Rpm : Ne.Type == TEXT("SPEED") ? FMath::Abs(SpeedKmh()) : Ne.Type == TEXT("TURBO") ? Boost * Ne.Max : Ne.Type == TEXT("FUEL") ? Ne.Min + 0.7f * (Ne.Max - Ne.Min) : Ne.Type == TEXT("WATER") ? 90.f : Ne.Type == TEXT("OIL") ? 95.f : Ne.Rest;
		const float Val = FMath::Clamp(Raw, Ne.Min, Ne.Max);
		NeedleVis[i]->SetRelativeRotation(FQuat(Ne.Axis, FMath::DegreesToRadians((Val - Ne.Rest) * Ne.DegPerUnit)));
	}
	// Look left / right / behind.
	LookYaw = FMath::FInterpTo(LookYaw, LookTarget, Dt, 11.f);
	if (CamMode == 6) { OrbitYaw = FMath::Fmod(OrbitYaw + 11.f * Dt, 360.f); Arm->SetRelativeRotation(FRotator(-9.f, OrbitYaw, 0.f)); }
	else if (CamMode <= 1) Arm->SetRelativeRotation(FRotator(-7.f, LookYaw, 0.f));
	else if (CamMode == 2) CockpitCam->SetRelativeRotation(FRotator(-3.f, FMath::Clamp(LookYaw, -150.f, 150.f), 0.f));
	else if (CamMode == 3) BumperCam->SetRelativeRotation(FRotator(0.f, LookYaw, 0.f));
	UpdateFx(Dt);

	// Camera: field of view opens with speed, and the picture gets busy above 200 km/h.
	const float Kmh = FMath::Abs(SpeedKmh());
	// Speed has to be seen. The view opens wide as the car goes faster (the road rushes past the edges of the picture),
	// the chase camera drops towards the road and lets the car pull ahead, and above ~160 km/h the picture picks up a
	// fine tremble from the road, with a thump over each deck joint.
	const float Fast01 = FMath::SmoothStep(120.f, 300.f, Kmh);
	if (CamMode != 6) ChaseCam->SetFieldOfView(Kmh < 200.f ? FMath::GetMappedRangeValueClamped(FVector2f(50.f, 200.f), FVector2f(70.f, 92.f), Kmh) : FMath::GetMappedRangeValueClamped(FVector2f(200.f, 320.f), FVector2f(92.f, 108.f), Kmh));
	if (CamMode <= 1) { Arm->TargetArmLength = (CamMode == 1 ? 820.f : 570.f) + 60.f * Fast01; Arm->CameraLagMaxDistance = 160.f + 90.f * Fast01; }
	{
		const float JointM = 20.f, Travel = FMath::Abs(Vx) * Dt;
		JointAcc += Travel;
		if (JointAcc > JointM) { JointAcc = FMath::Fmod(JointAcc, JointM); if (Kmh > 60.f) JointKick = 1.f; }
		JointKick = FMath::Max(0.f, JointKick - Dt * 14.f);
	}
	BumperCam->SetFieldOfView(FMath::GetMappedRangeValueClamped(FVector2f(60.f, 300.f), FVector2f(84.f, 110.f), Kmh));
	CockpitCam->SetFieldOfView(FMath::GetMappedRangeValueClamped(FVector2f(60.f, 300.f), FVector2f(78.f, 96.f), Kmh));
	ShakeT += Dt;
	const float Buckle = FMath::Max(FMath::Max(Dmg.Bent[0], Dmg.Bent[1]), FMath::Max(Dmg.Bent[2], Dmg.Bent[3])) + 0.6f * FMath::Max(FMath::Max(1.f - Dmg.Tyre[0], 1.f - Dmg.Tyre[1]), FMath::Max(1.f - Dmg.Tyre[2], 1.f - Dmg.Tyre[3]));
	const float Amp = ShiftKick * 0.8f + FMath::Min(Buckle, 1.2f) * FMath::Clamp(Kmh / 120.f, 0.f, 1.5f) * 0.9f;   // a nudge on gear changes and impacts only: no constant speed shake
	const float Buzz = FMath::SmoothStep(160.f, 320.f, Kmh) * 0.55f;   // cm: felt more than seen
	const float BuzzY = (FMath::Sin(ShakeT * 67.f) + FMath::Sin(ShakeT * 113.f + 0.7f)) * 0.5f * Buzz, BuzzZ = (FMath::Sin(ShakeT * 79.f + 2.1f) + FMath::Sin(ShakeT * 131.f)) * 0.5f * Buzz - JointKick * (0.5f + 1.2f * Fast01);
	if (CamMode <= 1) Arm->SocketOffset = FVector(0, FMath::Sin(ShakeT * 41.f) * Amp * 0.6f + BuzzY, (CamMode == 1 ? 120.f : 60.f) - 22.f * Fast01 + FMath::Sin(ShakeT * 53.f + 1.3f) * Amp + BuzzZ);
	else if (CamMode == 3) BumperCam->SetRelativeLocation(FVector(232, BuzzY, 60 + BuzzZ));
	else if (CamMode == 2) CockpitCam->SetRelativeLocation(CockpitEye + FVector(-AxF * 0.6f, AyF * 0.5f + BuzzY * 0.6f, FMath::Sin(ShakeT * 47.f) * Amp * 0.25f + BuzzZ * 0.6f));   // head moves with the g-forces
}

void AOgCar::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Spec.Gears.Num() == 0) return;
	Dt = FMath::Min(Dt, 0.05f);
	ReadInputs(Dt);
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.001f), 1, 50);   // 1000 Hz (Assetto Corsa runs 333 Hz): wheel spin is a fast, stiff motion
	for (int32 i = 0; i < Sub; ++i) Step(Dt / Sub);
	ResolveRoad(Dt);
	TickDamage(Dt);
	UpdateVisuals(Dt);
	UpdateAudio(Dt);
}

void AOgCar::UpdateAudio(float Dt)
{
	const float Thr = bReverse ? 0.3f : InThrottle;
	const float BoostK = Spec.bTurbo ? 0.5f + 0.5f * Boost : 1.f;
	const float Load = FMath::Clamp(ShiftT > 0.f || LimiterCut > 0.f ? 0.f : Thr * BoostK, 0.f, 1.f);
	AudioLoad = FMath::FInterpTo(AudioLoad, Load, Dt, Load > AudioLoad ? 14.f : 9.f);

	// Crossfade the two recordings either side of the current rpm, each pitched to match it exactly.
	auto Layer = [&](TArray<FOgLoop>& Loops, float Gain)
	{
		const int32 N = Loops.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const float C = Loops[i].Rpm, Lo = i > 0 ? Loops[i - 1].Rpm : -1.f, Hi = i + 1 < N ? Loops[i + 1].Rpm : -1.f;
			float Wt;
			if (Rpm <= C) Wt = Lo < 0 ? 1.f : FMath::Clamp((Rpm - Lo) / (C - Lo), 0.f, 1.f);
			else Wt = Hi < 0 ? 1.f : FMath::Clamp((Hi - Rpm) / (Hi - C), 0.f, 1.f);
			Wt = FMath::Sin(Wt * HALF_PI);   // equal-power
			Loops[i].Snd->SetVolumeMultiplier(FMath::Max(0.001f, Wt * Gain));
			Loops[i].Snd->SetPitchMultiplier(FMath::Clamp(Rpm / C, 0.5f, 2.f));
		}
	};
	const float OffLo = OffLoops.Num() ? OffLoops[0].Rpm : 1e9f;
	const float OffZone = OffLoops.Num() ? FMath::SmoothStep(OffLo * 0.75f, OffLo, Rpm) : 0.f;   // overrun recordings take over off-throttle once in their range
	for (int32 v = 0; v < OnVoices.Num(); ++v)
		Layer(OnVoices[v], v == Voice ? FMath::Lerp(0.34f + 0.66f * AudioLoad, AudioLoad, OffZone) * 0.95f : 0.f);
	Layer(OffLoops, OffZone * (1.f - AudioLoad) * 0.85f);

	if (TurboSnd)
	{
		// The whistle follows the turbo's shaft speed, which trails the boost a little on the way up and hangs on the way down.
		const float SpinTarget = bSupercharger ? FMath::Clamp(Rpm / Spec.MaxRPM, 0.f, 1.f) : Boost;
		TurboSpin += (SpinTarget - TurboSpin) * FMath::Min(1.f, Dt * (SpinTarget > TurboSpin ? 7.f : 2.2f));
		const float Level = bSupercharger ? (0.03f + 0.09f * AudioLoad) * FMath::SmoothStep(0.15f, 0.5f, TurboSpin) : 0.11f * FMath::Pow(TurboSpin, 1.6f);
		TurboSnd->SetVolumeMultiplier(FMath::Max(0.001f, Level));
		TurboSnd->SetPitchMultiplier(bSupercharger ? 0.45f + 0.75f * TurboSpin : 0.5f + 0.72f * TurboSpin);
	}

	// Straight-cut gearbox whine: pitch follows road speed in the current gear, louder under load.
	if (WhineSnd)
	{
		const float Gb = FMath::Clamp(Rpm / Spec.MaxRPM, 0.f, 1.2f);
		WhineSnd->SetVolumeMultiplier(FMath::Max(0.001f, FMath::Min(1.f, FMath::Abs(SpeedKmh()) / 60.f) * (0.18f + 0.3f * AudioLoad)));
		WhineSnd->SetPitchMultiplier(0.55f + 0.95f * Gb);
	}

	// Blow-off when lifting off boost; pops and burbles on the overrun from high rpm.
	BovCooldown -= Dt;
	OnBoostTime = Thr > 0.7f ? OnBoostTime + Dt : (Thr < 0.2f ? OnBoostTime : 0.f);
	if (PrevThrottle > 0.5f && Thr < 0.2f)
	{
		// The blow-off valve only speaks after a real pull on boost: not on every dab of the throttle.
		if (Spec.bTurbo && !bSupercharger && Boost > 0.7f && OnBoostTime > 0.7f && BovCooldown <= 0.f && BovWaves.Num()) { UGameplayStatics::PlaySound2D(this, BovWaves[FMath::RandHelper(BovWaves.Num())], 0.28f * Boost, FMath::FRandRange(0.97f, 1.05f)); BovCooldown = 1.6f; }
		OnBoostTime = 0.f;
		if (Rpm > Spec.MaxRPM * 0.6f) { PopsLeft = FMath::RandRange(2, 4); PopTimer = 0.12f; }
	}
	if (Thr > 0.3f) PopsLeft = 0;
	if (PopsLeft > 0 && (PopTimer -= Dt) <= 0.f && PopWaves.Num())
	{
		UGameplayStatics::PlaySound2D(this, PopWaves[FMath::RandHelper(PopWaves.Num())], FMath::FRandRange(0.3f, 0.55f), FMath::FRandRange(0.9f, 1.1f));
		FlameT = FMath::FRandRange(0.07f, 0.13f); FlameSize = FMath::FRandRange(0.7f, 1.25f); FlameBlue = 0.f;   // unburnt fuel lighting in the pipe
		--PopsLeft; PopTimer = FMath::FRandRange(0.08f, 0.3f);
	}
	// Flames without a pop sample: a hard upshift (the ignition cut dumps fuel) and sitting on the limiter.
	if (ShiftKick > 0.9f && FlameT <= 0.f) { FlameT = 0.12f; FlameSize = 1.f; FlameBlue = Spec.bTurbo ? 0.6f : 0.2f; }
	if (LimiterCut > 0.f && FlameT <= 0.f && FMath::FRand() < 0.5f) { FlameT = 0.06f; FlameSize = 0.6f; FlameBlue = 0.3f; }
	{ static const bool bAlways = FParse::Param(FCommandLine::Get(), TEXT("OgFlames")); if (bAlways && FlameT <= 0.f) { FlameT = 0.1f; FlameSize = 1.f; FlameBlue = 0.f; } }   // test: flames held on
	FlameT = FMath::Max(0.f, FlameT - Dt);
	for (int32 i = 0; i < FlameVis.Num(); ++i)
	{
		const bool bOn = FlameT > 0.f && !bFrozen && Dmg.Engine > 0.2f;
		if (FlameVis[i]->IsVisible() != bOn) FlameVis[i]->SetVisibility(bOn);
		if (!bOn) continue;
		const float Len = FlameBase[i].X * FlameSize * FMath::FRandRange(0.8f, 1.2f), Wid = FlameBase[i].Y * 2.2f * FMath::Sqrt(FlameSize);
		// Each pipe has a tongue of flame turned about its own length to face the camera, and a round glow that always
		// faces the camera, which is what a flame looks like from straight behind.
		FVector Cam = GetActorLocation() - GetActorForwardVector() * 600.f + FVector(0, 0, 200);
		if (const APlayerController* Pc = Cast<APlayerController>(GetController())) if (Pc->PlayerCameraManager) Cam = Pc->PlayerCameraManager->GetCameraLocation();
		const FTransform Body = Mesh->GetComponentTransform();
		const FVector Axis = Body.TransformVectorNoScale(FlameDir[i]);
		if (i % 2 == 0)
		{
			const FVector At = Body.TransformPosition(FlamePos[i] + FlameDir[i] * Len * 0.5f);
			const FVector Side = FVector::CrossProduct(Axis, (Cam - At).GetSafeNormal()).GetSafeNormal();
			FlameVis[i]->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromXY(Axis, Side.IsNearlyZero() ? Body.GetUnitAxis(EAxis::Y) : Side).ToQuat());
			FlameVis[i]->SetWorldScale3D(FVector(Len / 100.f, Wid / 100.f, 1.f));
		}
		else
		{
			const FVector At = Body.TransformPosition(FlamePos[i] + FlameDir[i] * Len * 0.3f);
			FlameVis[i]->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromZ(Cam - At).ToQuat());
			FlameVis[i]->SetWorldScale3D(FVector(Wid * 0.75f / 100.f, Wid * 0.75f / 100.f, 1.f));
		}
		if (FlameMids[i])
		{
			FlameMids[i]->SetScalarParameterValue(TEXT("Seed"), FMath::FRand());
			FlameMids[i]->SetScalarParameterValue(TEXT("Opacity"), FMath::Clamp(FlameT / 0.05f, 0.f, 1.f));
			FlameMids[i]->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(FLinearColor(1.f, 0.42f, 0.08f), FLinearColor(0.25f, 0.5f, 1.f), FlameBlue));
		}
	}
	PrevThrottle = Thr;

	if (HornSnd) HornSnd->SetVolumeMultiplier(bHorn ? 0.8f : 0.001f);
	ScrapeAmt = FMath::Max(0.f, ScrapeAmt - Dt * 5.f);
	if (ScrapeSnd) { ScrapeSnd->SetVolumeMultiplier(FMath::Max(0.001f, FMath::Min(ScrapeAmt, 1.f) * 0.8f)); ScrapeSnd->SetPitchMultiplier(0.85f + 0.3f * FMath::Clamp(FMath::Abs(Vx) / 70.f, 0.f, 1.f)); }
	const float Kmh = FMath::Abs(SpeedKmh());
	if (TyreSnd)
	{
		const float Worst = FMath::Max(FMath::Max(WheelSlip[0], WheelSlip[1]), FMath::Max(WheelSlip[2], WheelSlip[3]));
		const float Skid = FMath::Clamp((Worst - 1.05f) / 1.2f, 0.f, 1.f) * (Kmh > 8.f || Spin > 0.2f ? 1.f : 0.f);   // tyres sing once past their peak slip
		TyreSnd->SetVolumeMultiplier(FMath::Max(0.001f, FMath::FInterpTo(TyreSnd->VolumeMultiplier, Skid * 0.55f, Dt, 10.f)));
		TyreSnd->SetPitchMultiplier(0.9f + 0.2f * Slide);
	}
	if (WindSnd) { const float K = FMath::Clamp(Kmh / 300.f, 0.f, 1.2f); WindSnd->SetVolumeMultiplier(FMath::Max(0.001f, FMath::Pow(K, 1.6f) * 1.05f)); WindSnd->SetPitchMultiplier(0.75f + 0.65f * K); }
}

void AOgCar::SetHeadlights(bool bOn)
{
	bLights = bOn;
	HeadL->SetVisibility(bOn);
	HeadR->SetVisibility(bOn);
}

void AOgCar::ResetTo(const FTransform& T)
{
	Pos = T.GetLocation();
	Heading = FMath::DegreesToRadians(T.Rotator().Yaw);
	Vx = Vy = YawRate = 0.f; AxF = AyF = 0.f; Steer = 0.f; GearNum = 1; Rpm = Spec.IdleRPM; Boost = 0.f; EscAct = 0.f; GhostT = 0.f; LaneTrim = 0.f; LatVelF = 0.f; DbgLat = 0.f;
	for (int32 i = 0; i < 4; ++i) { Omega[i] = 0.f; AbsCut[i] = 0.f; }
	TcCut = 0.f;
	SetActorLocationAndRotation(Pos, FRotator(0, T.Rotator().Yaw, 0), false, nullptr, ETeleportType::TeleportPhysics);
}

void AOgCar::Recover(const FTransform& T, float Kmh, float GhostSeconds)
{
	ResetTo(T);
	Vx = Kmh / 3.6f;
	for (int32 i = 0; i < 4; ++i) Omega[i] = Vx / (i < 2 ? Spec.TyreF.Radius : Spec.TyreR.Radius);
	const float RoadRpm = Vx / Spec.TyreR.Radius * RpmPerRadS;
	while (GearNum < Spec.Gears.Num() && RoadRpm * Spec.Gears[GearNum - 1] * Spec.FinalDrive > Spec.MaxRPM * 0.72f) ++GearNum;
	Rpm = FMath::Clamp(RoadRpm * Spec.Gears[GearNum - 1] * Spec.FinalDrive, Spec.IdleRPM, Spec.MaxRPM);
	Boost = 0.6f; LoadSm = 0.8f;
	GhostT = GhostSeconds;
}

void AOgCar::SetPaint(const FLinearColor& C)
{
	// Every body-paint material on the model takes the colour as a tint over the mod's own paint texture.
	for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
	{
		UMaterialInterface* M = Mesh->GetMaterial(i);
		if (!M) continue;
		// The slot name is the mod's own material name ("<car>__carpaint_#2E77C1FF"); asset names lose characters like '#'.
		FString N = (Mesh->GetMaterialSlotNames().IsValidIndex(i) ? Mesh->GetMaterialSlotNames()[i].ToString() : M->GetName()).ToLower();
		{ FString Tail; if (N.Split(TEXT("__"), nullptr, &Tail, ESearchCase::CaseSensitive, ESearchDir::FromStart)) N = Tail; }
		const bool bPaint = (N.Contains(TEXT("paint")) || N.Contains(TEXT("chassis")) || N == TEXT("body") || N.StartsWith(TEXT("body_")) || N.Contains(TEXT("carrosserie")))
			&& !N.Contains(TEXT("glass")) && !N.Contains(TEXT("metal")) && !N.Contains(TEXT("interior")) && !N.StartsWith(TEXT("int_")) && !N.Contains(TEXT("black"));
		const FString Slot = Mesh->GetMaterialSlotNames().IsValidIndex(i) ? Mesh->GetMaterialSlotNames()[i].ToString().ToLower() : FString();
		if (NotPaint.Contains(Slot) || NotPaint.Contains(M->GetName().ToLower()) || NotPaint.Contains(M->GetName().ToLower().Replace(TEXT("mi_"), TEXT("")))) continue;
		if (!bPaint && !ExtraPaint.Contains(N) && !ExtraPaint.Contains(Mesh->GetMaterialSlotNames().IsValidIndex(i) ? Mesh->GetMaterialSlotNames()[i].ToString().ToLower() : FString())) continue;
		if (UMaterialInstanceDynamic* D = Mesh->CreateDynamicMaterialInstance(i)) { D->SetVectorParameterValue(TEXT("Tint"), C); UE_LOG(LogTemp, Display, TEXT("OG PAINT %s"), *N); }
	}
}

// ---------------------------------------------------------------------------------------------- damage

void AOgCar::Repair()
{
	Dmg = FOgDamage();
	MisfireCut = 0.f; bDeadSaid = false;
	DamageEvents.Reset();
	PushDamageToMaterials();
}

// A hit, described the way the car feels it: which way the obstacle lies (car frame, x forward, y right) and how much
// speed the car lost to it. What breaks depends on where the hit lands: the nearest wheels are knocked out of line
// and may puncture, a hit on the nose can hole the radiator and hurt the engine, lamps and glass break, panels crumple.
void AOgCar::ApplyHit(const FVector2D& LocalDir, float DeltaVMs, const FVector2D& LocalDrag, float HeightM)
{
	if (DamageMode == EOgDamageMode::Off || GhostT > 0.f) return;
	// Severity is the speed the car lost in the blow: 11 m/s (40 km/h) gone in an instant is a heavy crash, twice that
	// writes the car off. A touch at parking speed is a scuff.
	const float Sev = FMath::Clamp(DeltaVMs / 11.f, 0.f, 2.f);
	FVector2D D = LocalDir.GetSafeNormal();
	if (Sev < 0.03f || D.IsNearlyZero()) return;
	const float HL = Spec.WheelbaseM * 0.5f + 0.95f, HW = Spec.TrackF * 0.5f + 0.14f;
	const float K = FMath::Min(HL / FMath::Max(FMath::Abs(D.X), 1e-3f), HW / FMath::Max(FMath::Abs(D.Y), 1e-3f));
	const FVector2D P = D * K;   // where on the body it landed (m)
	static const TCHAR* Corner[4] = {TEXT("FRONT LEFT"), TEXT("FRONT RIGHT"), TEXT("REAR LEFT"), TEXT("REAR RIGHT")};

	// Bodywork: merge into a dent already there, or start a new one (the eight deepest are kept).
	{
		// Size follows the blow: a scuff is a hand's width and millimetres deep, a heavy crash folds half a metre of
		// the car in. The metal moves the way it was pushed: inwards for a square hit, dragged along for a glancing one.
		FOgDent Nd; Nd.Pos = FVector(P.X * 100.f, P.Y * 100.f, HeightM * 100.f);
		const FVector2D Drag = LocalDrag.GetSafeNormal();
		Nd.Dir = (FVector(-D.X, -D.Y, 0.f) * 0.65f + FVector(Drag.X, Drag.Y, 0.f) * 0.35f).GetSafeNormal();
		Nd.Radius = 14.f + 78.f * FMath::Pow(FMath::Min(Sev, 1.4f), 0.8f);
		if (Drag.SizeSquared() > 0.5f && FMath::Abs(FVector2D::DotProduct(Drag, D)) < 0.5f) Nd.Radius = FMath::Max(Nd.Radius, 52.f);   // a glancing contact leaves a long, shallow mark
		Nd.Depth = FMath::Min(30.f * FMath::Pow(Sev, 1.5f), 46.f);
		bool bMerged = false;
		for (FOgDent& E : Dmg.Dents)
			if (FVector::Dist(E.Pos, Nd.Pos) < FMath::Max(18.f, 0.5f * FMath::Min(E.Radius, Nd.Radius))) { E.Depth = FMath::Min(FMath::Sqrt(E.Depth * E.Depth + Nd.Depth * Nd.Depth), 46.f); E.Radius = FMath::Max(E.Radius, Nd.Radius); E.Dir = (E.Dir + Nd.Dir).GetSafeNormal(); bMerged = true; break; }
		if (!bMerged)
		{
			if (Dmg.Dents.Num() >= 8) { int32 Min = 0; for (int32 i = 1; i < Dmg.Dents.Num(); ++i) if (Dmg.Dents[i].Depth < Dmg.Dents[Min].Depth) Min = i; if (Dmg.Dents[Min].Depth < Nd.Depth) Dmg.Dents[Min] = Nd; }
			else Dmg.Dents.Add(Nd);
		}
	}
	Dmg.Body = FMath::Min(Dmg.Body + 0.07f * Sev * Sev, 0.6f);
	const bool bFrontHit = P.X > HL * 0.45f, bRearHit = P.X < -HL * 0.45f;
	if (Sev > 0.3f)
	{
		const bool bMid = FMath::Abs(P.Y) < HW * 0.4f, bRight = P.Y > 0.f;
		if (bFrontHit) { if (bMid ? Sev > 0.75f : !bRight) Dmg.bHeadL = false; if (bMid ? Sev > 0.75f : bRight) Dmg.bHeadR = false; }
		if (bRearHit) { if (bMid ? Sev > 0.75f : !bRight) Dmg.bTailL = false; if (bMid ? Sev > 0.75f : bRight) Dmg.bTailR = false; }
	}
	if (Sev > 1.f) Dmg.Glass = FMath::Min(1.f, FMath::Max(Dmg.Glass, (Sev - 0.9f) * 0.7f));   // only a very heavy crash cracks glass away from the impact

	if (DamageMode == EOgDamageMode::Realistic)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector2D Wp((i < 2 ? 0.5f : -0.5f) * Spec.WheelbaseM, (i % 2 == 0 ? -0.5f : 0.5f) * (i < 2 ? Spec.TrackF : Spec.TrackR));
			const float E = Sev * FMath::Clamp(1.f - FVector2D::Distance(P, Wp) / 1.7f, 0.f, 1.f);
			if (E < 0.12f) continue;
			const bool bWasTrue = FMath::Abs(Dmg.Toe[i]) < 0.004f && Dmg.Bent[i] < 0.1f;
			Dmg.Toe[i] = FMath::Clamp(Dmg.Toe[i] + FMath::FRandRange(-1.f, 1.f) * 0.022f * E, -0.07f, 0.07f);
			Dmg.Camber[i] = FMath::Clamp(Dmg.Camber[i] + (FMath::FRand() < 0.7f ? -1.f : 1.f) * 2.6f * E, -7.f, 7.f);
			Dmg.Bent[i] = FMath::Min(1.f, Dmg.Bent[i] + 0.5f * E);
			if (E > 0.45f) { const float Was = Dmg.Susp[i]; Dmg.Susp[i] = FMath::Min(1.f, Dmg.Susp[i] + 0.7f * (E - 0.4f)); if (Was < 0.3f && Dmg.Susp[i] >= 0.3f) DamageEvents.Add(FString::Printf(TEXT("SUSPENSION · %s"), Corner[i])); }
			if (bWasTrue && (FMath::Abs(Dmg.Toe[i]) >= 0.004f || Dmg.Bent[i] >= 0.1f)) DamageEvents.Add(FString::Printf(TEXT("ALIGNMENT · %s"), Corner[i]));
			if (E > 0.3f && Dmg.Leak[i] <= 0.f && FMath::FRand() < (E - 0.2f) * 0.9f)
			{
				const bool bBlow = E > 0.9f;
				Dmg.Leak[i] = bBlow ? 6.f : 0.04f + 0.25f * E;   // a blowout is gone in a fraction of a second, a cut tyre takes several
				DamageEvents.Add(FString::Printf(TEXT("%s · %s"), bBlow ? TEXT("BLOWOUT") : TEXT("PUNCTURE"), Corner[i]));
			}
		}
		if (bFrontHit && Sev > 0.3f)
		{
			const float Centre = 1.f - 0.5f * FMath::Abs(P.Y) / HW;
			const bool bWasDry = Dmg.RadLeak <= 0.f;
			Dmg.RadLeak = FMath::Min(1.f, Dmg.RadLeak + 0.55f * (Sev - 0.2f) * Centre);
			if (bWasDry && Dmg.RadLeak > 0.f) DamageEvents.Add(TEXT("RADIATOR LEAKING"));
			if (Sev > 0.55f) { const float Was = Dmg.Engine; Dmg.Engine = FMath::Max(0.1f, Dmg.Engine - 0.24f * Sev * Sev * Centre); if (Was > 0.7f && Dmg.Engine <= 0.7f) DamageEvents.Add(TEXT("ENGINE DAMAGED")); }
		}
	}
	Rumble = FMath::Max(Rumble, FMath::Min(1.f, Sev));
	if (Sev > 0.2f) UE_LOG(LogTemp, Display, TEXT("OG DAMAGE hit sev %.2f at (%.2f, %.2f) m: tyres %.2f/%.2f/%.2f/%.2f toe %.3f/%.3f/%.3f/%.3f engine %.2f radleak %.2f body %.2f dents %d"), Sev, P.X, P.Y,
		Dmg.Tyre[0], Dmg.Tyre[1], Dmg.Tyre[2], Dmg.Tyre[3], Dmg.Toe[0], Dmg.Toe[1], Dmg.Toe[2], Dmg.Toe[3], Dmg.Engine, Dmg.RadLeak, Dmg.Body, Dmg.Dents.Num());
	PushDamageToMaterials();
}

void AOgCar::PushDamageToMaterials()
{
	// Every material on the body (and the separate lamp parts) gets the dent list, so panels, glass and trim crumple together.
	if (BodyMids.Num() == 0)
	{
		if (Dmg.Dents.Num() == 0 && Dmg.Glass <= 0.f) return;
		for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i) if (UMaterialInstanceDynamic* D = Mesh->CreateDynamicMaterialInstance(i)) BodyMids.Add(D);
		for (UStaticMeshComponent* Pv : {BrakeVis.Get(), HeadVis.Get()}) if (Pv) for (int32 i = 0; i < Pv->GetNumMaterials(); ++i) if (UMaterialInstanceDynamic* D = Pv->CreateDynamicMaterialInstance(i)) BodyMids.Add(D);
	}
	for (UMaterialInstanceDynamic* M : BodyMids)
	{
		if (!M) continue;
		for (int32 k = 0; k < 8; ++k)
		{
			const bool bOn = Dmg.Dents.IsValidIndex(k);
			const FOgDent Dn = bOn ? Dmg.Dents[k] : FOgDent();
			M->SetVectorParameterValue(*FString::Printf(TEXT("Dent%d"), k), FLinearColor(Dn.Pos.X, Dn.Pos.Y, Dn.Pos.Z, Dn.Radius));
			M->SetVectorParameterValue(*FString::Printf(TEXT("DentDir%d"), k), FLinearColor(Dn.Dir.X, Dn.Dir.Y, Dn.Dir.Z, Dn.Depth));
		}
		M->SetScalarParameterValue(TEXT("Shatter"), Dmg.Glass);   // glass near a dent crazes fully on its own; the rest only cracks
	}
}

void AOgCar::TickDamage(float Dt)
{
	if (DamageMode != EOgDamageMode::Realistic || bFrozen) { MisfireCut = 0.f; }
	else
	{
		for (int32 i = 0; i < 4; ++i) if (Dmg.Leak[i] > 0.f) Dmg.Tyre[i] = FMath::Max(0.f, Dmg.Tyre[i] - Dmg.Leak[i] * Dt);
		// Cooling: a holed radiator loses its coolant; with less of it the engine runs hotter the harder it works.
		Dmg.Coolant = FMath::Max(0.f, Dmg.Coolant - Dmg.RadLeak * 0.022f * Dt);
		const float Load = FMath::Clamp(InThrottle * Rpm / Spec.MaxRPM, 0.f, 1.f);
		const float Airflow = FMath::Clamp(FMath::Abs(Vx) / 45.f, 0.15f, 1.f);
		const float Want = 90.f + (1.f - Dmg.Coolant) * (38.f + 95.f * Load) * (1.25f - 0.25f * Airflow);
		Dmg.TempC += (Want - Dmg.TempC) * FMath::Min(1.f, Dt / (Want > Dmg.TempC ? 9.f : 16.f));
		if (Dmg.TempC > 138.f && Dmg.Engine > 0.12f) { Dmg.Engine = 0.12f; DamageEvents.Add(TEXT("ENGINE OVERHEATED")); }
		// Misfire: a damaged engine drops cylinders in bursts, more often the worse it is.
		MisfireT -= Dt;
		if (MisfireT <= 0.f)
		{
			const float Bad = FMath::Clamp((0.72f - Dmg.Engine) / 0.6f, 0.f, 1.f);
			const bool bCut = MisfireCut <= 0.f && FMath::FRand() < Bad * 0.8f;
			MisfireCut = bCut ? FMath::FRandRange(0.5f, 1.f) : 0.f;
			MisfireT = bCut ? FMath::FRandRange(0.05f, 0.18f) : FMath::FRandRange(0.08f, 0.5f);
		}
		if (Dmg.Engine <= 0.13f && !bDeadSaid) { bDeadSaid = true; DamageEvents.Add(TEXT("ENGINE GONE · R TO REPAIR")); }
	}
	// Steam from a boiling radiator, dark smoke from a hurt engine, both from under the bonnet.
	SteamAcc += Dt;
	const float Steam = FMath::Clamp((Dmg.TempC - 100.f) / 25.f, 0.f, 1.f) + (Dmg.RadLeak > 0.f && Dmg.Coolant > 0.05f ? 0.25f : 0.f);
	const float Oil = FMath::Clamp((0.6f - Dmg.Engine) / 0.5f, 0.f, 1.f);
	if ((Steam > 0.f || Oil > 0.f) && SteamAcc > FMath::Lerp(0.22f, 0.05f, FMath::Min(1.f, Steam + Oil)))
	{
		SteamAcc = 0.f;
		const FQuat Flat(FRotator(0.f, FMath::RadiansToDegrees(Heading), 0.f));
		const FVector Nose = Pos + Flat.RotateVector(FVector(Spec.WheelbaseM * 50.f + 30.f, FMath::FRandRange(-40.f, 40.f), 85.f));
		if (Steam > 0.f) EmitPuff(Nose, 0.5f + 0.5f * Steam, FLinearColor(0.92f, 0.94f, 0.96f, 1.f), 2.f);
		if (Oil > 0.f && FMath::FRand() < 0.4f + 0.6f * Oil) EmitPuff(Nose, 0.6f + 0.4f * Oil, FLinearColor(0.035f, 0.033f, 0.03f, 1.f), 2.f);
	}
	// Spray off the tyres on a wet road.
	SprayAcc += Dt;
	if (SurfaceWet > 0.25f && FMath::Abs(Vx) > 12.f && SprayAcc > FMath::Lerp(0.09f, 0.035f, FMath::Clamp(FMath::Abs(Vx) / 70.f, 0.f, 1.f)))
	{
		SprayAcc = 0.f;
		const FQuat Flat(FRotator(0.f, FMath::RadiansToDegrees(Heading), 0.f));
		const int32 i = 2 + FMath::RandHelper(2);
		EmitPuff(Pos + Flat.RotateVector(FVector(Spec.WheelPos[i].X - 60.f, Spec.WheelPos[i].Y, 20.f)), SurfaceWet * FMath::Clamp(FMath::Abs(Vx) / 50.f, 0.3f, 1.f), FLinearColor(0.75f, 0.78f, 0.82f, 1.f), 1.f);
	}
}

void AOgCar::RequestReset()
{
	if (bFrozen) return;
	// The game mode owns the road, so it decides where "back on the road" is. ImpactKmh < 0 means "reset request".
	OnCrash.Broadcast(nullptr, -1.f);
}

void AOgCar::CycleCamera()
{
	if (bFrozen) return;
	CamMode = (CamMode + 1) % 4;
	ApplyCamera();
}

void AOgCar::ApplyCamera()
{
	CockpitCam->SetActive(CamMode == 2);
	BumperCam->SetActive(CamMode == 3);
	ChaseCam->SetActive(CamMode <= 1 || CamMode >= 4);
	if (CamMode == 6) ChaseCam->SetFieldOfView(62.f);
	Arm->TargetArmLength = CamMode == 1 ? 820.f : CamMode == 4 ? 400.f : CamMode == 5 ? 3200.f : CamMode == 6 ? 640.f : 570.f;
	Arm->SocketOffset = FVector(0, 0, CamMode == 1 ? 120.f : CamMode == 4 ? 0.f : CamMode == 5 ? 400.f : CamMode == 6 ? 30.f : 60.f);
	Arm->SetRelativeLocation(FVector(CamMode == 4 ? -60.f : 0.f, 0, CamMode == 4 ? 42.f : 95.f));   // side view sits at wheel height, on the rear axle
	Arm->SetRelativeRotation(CamMode == 4 ? FRotator(-3, 90, 0) : CamMode == 5 ? FRotator(-14, 0, 0) : FRotator(-7, 0, 0));
	Arm->bEnableCameraRotationLag = CamMode != 4 && CamMode != 6;
	Arm->bEnableCameraLag = CamMode != 6;
	Arm->bInheritYaw = true;
}

FName AOgCar::CameraName() const
{
	static const FName Names[7] = {TEXT("CHASE"), TEXT("CHASE FAR"), TEXT("COCKPIT"), TEXT("BUMPER"), TEXT("SIDE"), TEXT("DRONE"), TEXT("SHOWCASE")};
	return Names[CamMode];
}

FString AOgCar::AidsLine() const
{
	return FString::Printf(TEXT("T traction + stability %s · G gearbox %s%s"), bTC ? TEXT("ON") : TEXT("OFF"),
		bAutoBox ? TEXT("AUTO") : TEXT("MANUAL (Q/E)"), OnVoices.Num() > 1 ? *FString::Printf(TEXT(" · V engine sound %d/%d"), Voice + 1, OnVoices.Num()) : TEXT(""));
}

FOgTelemetry AOgCar::Telemetry() const
{
	FOgTelemetry T;
	T.Rpm = Rpm; T.MaxRpm = Spec.MaxRPM; T.Kmh = FMath::Abs(SpeedKmh()); T.Throttle = InThrottle; T.Brake = InBrake; T.Ax = AxF / G; T.Ay = AyF / G; T.Boost = Boost;
	T.Gear = Gear(); T.bTc = TcCut > 0.05f; T.bAbs = FMath::Max(FMath::Max(AbsCut[0], AbsCut[1]), FMath::Max(AbsCut[2], AbsCut[3])) > 0.05f;
	T.bHand = InHand > 0.5f; T.bLights = bLights; T.bLimiter = LimiterCut > 0.f; T.bTcOn = bTC; T.bTurbo = Spec.bTurbo;
	return T;
}

FString AOgCar::DebugLine() const
{
	return FString::Printf(TEXT("kmh=%.1f gear=%d rpm=%.0f thr=%.2f brk=%.2f steer=%.2f ax=%.2fg ay=%.2fg yaw=%.1fdeg/s boost=%.2f slide=%.2f spin=%.2f lat=%.2f rel=%.3f vy=%.2f fz=%.0f/%.0f/%.0f/%.0f w=%.0f/%.0f/%.0f/%.0f tc=%.2f"),
		SpeedKmh(), Gear(), Rpm, InThrottle, InBrake, Steer, AxF / G, AyF / G, FMath::RadiansToDegrees(YawRate), Boost, Slide, Spin, DbgLat, RoadRel, Vy, Fz[0], Fz[1], Fz[2], Fz[3], Omega[0], Omega[1], Omega[2], Omega[3], TcCut);
}
