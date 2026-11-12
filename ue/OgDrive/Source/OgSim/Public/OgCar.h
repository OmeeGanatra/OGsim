#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "OgCar.generated.h"

class USpringArmComponent;
class UCameraComponent;
class USpotLightComponent;
class USkeletalMeshComponent;
class UAudioComponent;
class USoundWave;
class AOgRoad;

/** One tyre's numbers from the mod's tyres.ini. */
struct FOgTyre
{
	float Radius = 0.33f, MuY = 1.3f, MuX = 1.3f, Fz0 = 4000.f, LsExpY = 0.85f, LsExpX = 0.9f, PeakSlipRad = 0.125f, Falloff = 0.87f;
	float B = 14.f, C = 1.4f, Bn = 2.f;   // Pacejka shape, derived from the peak slip angle and the falloff level
	float PeakSlipRatio = 0.09f, Inertia = 1.4f;
};

/** A digital dashboard readout from the mod's digital_instruments.ini. */
struct FOgDash
{
	FString Type;   // GEAR, SPEED or RPM
	FVector Pos = FVector::ZeroVector;
	float SizeCm = 2.f;
	FLinearColor Color = FLinearColor::White;
};

/** One tailpipe that can spit flame (the mod's flames.ini), in car space. */
struct FOgFlame
{
	FVector Pos = FVector::ZeroVector, Dir = FVector(-1, 0, 0);
	float LengthCm = 30.f, WidthCm = 12.f;
};

/** An analog gauge needle from the mod's analog_instruments.ini. */
struct FOgNeedle
{
	FString Type, Part;   // RPM, SPEED, TURBO, FUEL, WATER; mesh name suffix under the car's Parts folder
	FVector Pos = FVector::ZeroVector, Axis = FVector(1, 0, 0);
	float DegPerUnit = 0.f, Min = 0.f, Max = 1.f, Rest = 0.f;
};

/**
 * Everything the driving model needs, loaded at start from SourceArt/Cars/<id>/<id>_spec.json, which
 * SourceArt/tools/ac_car_spec.py writes from the Assetto Corsa mod's data folder (car.ini, suspensions.ini,
 * drivetrain.ini, engine.ini + power.lut, brakes.ini, tyres.ini, aero.ini). No per-car numbers live in code.
 */
struct FOgCarSpec
{
	FString Id, DisplayName;
	float MassKg = 1600.f, YawInertia = 3500.f, WheelbaseM = 2.8f, FrontWeight = 0.5f, TrackF = 1.6f, TrackR = 1.6f, CgHeightM = 0.5f;
	float FrontRollShare = 0.55f, SpringF = 70000.f, SpringR = 65000.f, DampF = 6000.f, DampR = 5000.f;
	float SteerMaxRad = 0.52f, IdleRPM = 900.f, MaxRPM = 7000.f, PeakTorqueNm = 500.f, CoastTorqueNm = 80.f;
	float TurboSpoolS = 0.3f, TurboFallS = 1.0f, BoostGamma = 1.f, BoostBar = 0.f;
	TArray<FVector2f> Torque, OffBoost;   // rpm -> fraction of peak, with full boost / without boost
	TArray<float> Gears;
	float FinalDrive = 3.2f, ShiftUpS = 0.1f, ShiftDnS = 0.15f, DiffPower = 0.5f, DiffCoast = 0.3f, DiffPreloadNm = 30.f, EngineInertia = 0.15f, DriveFront = 0.f;
	float BrakeTorqueNm = 6000.f, BrakeFront = 0.65f, HandbrakeTorqueNm = 2000.f;
	FOgTyre TyreF, TyreR;
	float DragK = 0.45f, LiftK = 0.f;
	FVector WheelPos[4];          // cm, car space, FL FR RL RR
	float WheelVisRadiusCm = 35.f;
	float WheelRoll[4] = {0, 0, 0, 0};
	bool bTurbo = false;
	// Cockpit: steering wheel hub and column axis (car space, cm), steering wheel lock, dashboard readouts.
	bool bSteer = false; FVector SteerPos = FVector::ZeroVector, SteerAxis = FVector(1, 0, 0); float SteerLockDeg = 450.f;
	TArray<struct FOgDash> Dash;
	TArray<FOgNeedle> Needles;
	bool bEye = false; FVector Eye = FVector::ZeroVector;   // driver's eye point from the mod
	TArray<FOgFlame> Flames;
};

/** What the HUD and dashboard show. */
struct FOgTelemetry
{
	float Rpm = 0, MaxRpm = 7000, Kmh = 0, Throttle = 0, Brake = 0, Ax = 0, Ay = 0, Boost = 0;
	int32 Gear = 1;
	bool bTc = false, bAbs = false, bHand = false, bLights = false, bLimiter = false, bTcOn = true, bTurbo = false;
};

/** How much of the damage model is switched on. */
enum class EOgDamageMode : uint8 { Off, Cosmetic, Realistic };

/** One crumple in the bodywork, in car space (cm): where, how wide, which way it was pushed and how deep. */
struct FOgDent
{
	FVector Pos = FVector::ZeroVector, Dir = FVector(1, 0, 0);
	float Radius = 0.f, Depth = 0.f;
};

/** Everything that can be wrong with the car. Wheels are FL FR RL RR. */
struct FOgDamage
{
	float Tyre[4] = {1, 1, 1, 1};     // pressure, 1 = full, 0 = on the rim
	float Leak[4] = {0, 0, 0, 0};     // pressure lost per second
	float Toe[4] = {0, 0, 0, 0};      // rad the wheel now points away from straight (bent track rod / arm)
	float Camber[4] = {0, 0, 0, 0};   // degrees knocked out of true
	float Bent[4] = {0, 0, 0, 0};     // 0..1 buckled rim: vibration and drag
	float Susp[4] = {0, 0, 0, 0};     // 0..1 collapsed spring / damper
	float Engine = 1.f;               // 1 healthy .. 0 dead
	float Coolant = 1.f, RadLeak = 0.f, TempC = 90.f;
	float Body = 0.f;                 // extra aerodynamic drag from bent panels, as a fraction
	float Glass = 0.f;                // 0..1 shattered
	bool bHeadL = true, bHeadR = true, bTailL = true, bTailR = true;
	TArray<FOgDent> Dents;
	bool Any() const
	{
		for (int32 i = 0; i < 4; ++i) if (Tyre[i] < 0.97f || FMath::Abs(Toe[i]) > 0.001f || FMath::Abs(Camber[i]) > 0.1f || Bent[i] > 0.02f || Susp[i] > 0.02f) return true;
		return Engine < 0.99f || Coolant < 0.99f || Body > 0.005f || Glass > 0.01f || !bHeadL || !bHeadR || !bTailL || !bTailR || Dents.Num() > 0;
	}
};

/** One puff of tyre smoke. */
struct FOgPuff
{
	float Age = 99.f, Life = 1.f, Size = 60.f, Alpha = 0.3f;
	FVector Loc = FVector::ZeroVector, Vel = FVector::ZeroVector;
};

/** One engine recording and the engine speed it was made at. */
struct FOgLoop
{
	float Rpm = 0.f;
	UAudioComponent* Snd = nullptr;   // owned by AOgCar::AllSnd
};

/**
 * The player's car: a two-track (four-wheel) planar vehicle model. Each wheel carries its own load (static weight,
 * longitudinal and lateral transfer split by the car's roll stiffness, aero), its own slip angle and a load-sensitive
 * Pacejka tyre on a friction circle. Rear-drive torque goes through a limited-slip differential; the engine has turbo
 * lag and a rev limiter; ABS and traction control work per wheel. Walls and traffic hits are resolved by the model in
 * road coordinates.
 */
UCLASS()
class OGSIM_API AOgCar : public APawn
{
	GENERATED_BODY()

public:
	AOgCar();

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;

	USkeletalMeshComponent* GetMesh() const { return Mesh; }
	void SetRoad(AOgRoad* InRoad) { Road = InRoad; }
	float SpeedKmh() const { return Vx * 3.6f; }
	int32 Gear() const { return bReverse ? -1 : GearNum; }
	float RpmFraction() const { return Rpm / Spec.MaxRPM; }
	FVector WorldVel() const;   // cm/s
	void SetHeadlights(bool bOn);
	void ResetTo(const FTransform& T);
	/** After a crash: back on the road, already rolling at Kmh, flashing and untouchable for GhostSeconds. */
	void Recover(const FTransform& T, float Kmh, float GhostSeconds);
	bool IsGhost() const { return GhostT > 0.f; }
	// ---- damage and conditions
	const FOgDamage& Damage() const { return Dmg; }
	void SetDamageMode(EOgDamageMode M) { DamageMode = M; if (M == EOgDamageMode::Off) Repair(); }
	/** Back to factory condition. */
	void Repair();
	/** Messages about new damage ("PUNCTURE · FRONT LEFT"), for the game to show; taken once. */
	TArray<FString> TakeDamageEvents() { TArray<FString> Out = MoveTemp(DamageEvents); DamageEvents.Reset(); return Out; }
	/** Road surface and air from the weather: tyre grip multiplier, world wind (m/s), wetness 0..1 (spray). */
	void SetConditions(float Grip, const FVector2D& WindMs, float Wet) { SurfaceGrip = Grip; Wind = WindMs; SurfaceWet = Wet; }
	/** Test hook: a hit from a direction in the car's own frame (x forward, y right) costing DeltaV m/s. */
	void TestHit(const FVector2D& LocalDir, float DeltaV) { ApplyHit(LocalDir, DeltaV); }
	void SetPaint(const FLinearColor& C);
	FName CameraName() const;
	/** One line for the HUD: which driving aids are on. */
	FString AidsLine() const;
	const FString& DisplayName() const { return Spec.DisplayName; }
	void SetManualInputs(bool bOn) { bManual = bOn; }
	void SetInputs(float Throttle, float Brake, float SteerIn) { ManualT = Throttle; ManualB = Brake; ManualS = SteerIn; }
	void SetHandbrake(float V) { ManualHand = V; }
	void SetCameraMode(int32 Mode) { CamMode = Mode % 7; ApplyCamera(); }   // 4 = side showcase, 5 = drone (screenshots only), 6 = menu orbit
	void SetAutopilot(AOgRoad* InRoad, float LateralM, float Kmh) { Road = InRoad; bAuto = true; AutoLateral = LateralM; AutoKmh = Kmh; }
	/** Collision with another vehicle (mass kg, world velocity cm/s, world position). Returns its velocity after the hit. */
	FVector Impact(float OtherMassKg, const FVector& OtherVel, const FVector& OtherPos, AActor* Other, const FVector2D& OtherFwd = FVector2D::ZeroVector, const FVector& OtherSizeM = FVector::ZeroVector);
	FString DebugLine() const;
	FOgTelemetry Telemetry() const;
	bool IsCockpit() const { return CamMode == 2; }
	float LateralM() const { return DbgLat; }
	float RoadRelRad() const { return RoadRel; }
	float SteerState() const { return Steer; }                       // where the steering wheel is, -1..1 of the available lock
	float SteerLimitNow() const { return SteerLimit(FMath::Abs(Vx)); }   // that lock in radians at the present speed
	float SlideNow() const { return Slide; }
	float RoomLeft() const { return RoomL; }
	float RoomRight() const { return RoomR; }
	/** Aligning torque at the front wheels, Nm (+ = pulling the wheel to the right). What a force-feedback wheel should feel. */
	float SteerTorqueNm() const { return SteerTorque; }
	/** True while the last driving input came from a gamepad (the HUD shows pad buttons instead of keys). */
	bool UsingPad() const { return bPad; }
	const FOgCarSpec& GetSpec() const { return Spec; }

	/** Which car to load (a folder name under SourceArt/Cars). Set before BeginPlay; empty = -OgCar= or the default. */
	FString CarId;
	/** Menu / loader: the car stands still in neutral with the handbrake on; the throttle only revs the engine. */
	void SetFrozen(bool bOn);
	bool IsFrozen() const { return bFrozen; }
	/** Reads a car's spec file. Used by the car itself and by the menu to list what each car is. */
	static bool ReadSpec(const FString& Id, FOgCarSpec& Out);
	/** Every car that has both a spec file and an imported model. */
	static TArray<FString> InstalledCars();

	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnCrash, AActor* /*Other*/, float /*ImpactKmh*/);
	FOnCrash OnCrash;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Arm;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> ChaseCam;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> CockpitCam;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> BumperCam;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USpotLightComponent> HeadL;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USpotLightComponent> HeadR;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> WheelVis;
	UPROPERTY() TArray<TObjectPtr<UAudioComponent>> AllSnd;       // keeps the audio components alive
	UPROPERTY() TObjectPtr<UAudioComponent> TyreSnd;
	UPROPERTY() TObjectPtr<UAudioComponent> WindSnd;
	UPROPERTY() TObjectPtr<UAudioComponent> TurboSnd;
	UPROPERTY() TObjectPtr<UAudioComponent> WhineSnd;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> PopWaves;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> BovWaves;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> ShiftWaves;
	UPROPERTY() TObjectPtr<UAudioComponent> HornSnd;
	UPROPERTY() TObjectPtr<USoundWave> CrashWave;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> HeavyHits;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> LightHits;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> WallHits;
	UPROPERTY() TObjectPtr<UAudioComponent> ScrapeSnd;
	// Separately moving / lit parts of the car model, when the mod has them.
	UPROPERTY() TObjectPtr<UStaticMeshComponent> SteerVis;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> BrakeVis;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> HeadVis;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> NeedleVis;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FlameVis;
	UPROPERTY() TArray<TObjectPtr<class UMaterialInstanceDynamic>> FlameMids;
	UPROPERTY() TArray<TObjectPtr<class UMaterialInstanceDynamic>> BrakeMids;
	UPROPERTY() TArray<TObjectPtr<class UMaterialInstanceDynamic>> HeadMids;
	UPROPERTY() TArray<TObjectPtr<class UTextRenderComponent>> DashText;
	// Tyre smoke (pooled camera-facing puffs) and skid marks (instanced strips left on the road).
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Puffs;
	UPROPERTY() TArray<TObjectPtr<class UMaterialInstanceDynamic>> PuffMids;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> Skids;

private:
	void ApplyHit(const FVector2D& LocalDir, float DeltaVMs, const FVector2D& LocalDrag = FVector2D::ZeroVector, float HeightM = 0.58f);
	void PushDamageToMaterials();
	void TickDamage(float Dt);
	void LoadSound();
	void LoadLights();
	void ReadInputs(float Dt);
	void Step(float Dt);
	void ResolveRoad(float Dt);
	void UpdateVisuals(float Dt);
	void UpdateAudio(float Dt);
	float Curve(const TArray<FVector2f>& Pts, float X) const;
	void TyreForce(const FOgTyre& T, float Load, float Kappa, float Alpha, float& Fx, float& Fy) const;
	float SteerLimit(float Speed) const;
	void CycleCamera();
	void ApplyCamera();
	void RequestReset();
	void ToggleTC() { bTC = !bTC; }
	void ToggleGearbox() { bAutoBox = !bAutoBox; }
	void ShiftUp() { if (!bAutoBox) WantShift = 1; }
	void ShiftDown() { if (!bAutoBox) WantShift = -1; }
	void NextVoice();
	void ToggleLights() { SetHeadlights(!bLights); }
	void BuildParts();
	void UpdateFx(float Dt);
	void EmitPuff(const FVector& At, float Strength, const FLinearColor& Color = FLinearColor(1, 1, 1, 1), float Rise = 1.f);

	FOgCarSpec Spec;
	UPROPERTY() TObjectPtr<AOgRoad> Road;

	// ---- dynamic state (SI units, car frame: x forward, y right, yaw positive to the right)
	FVector Pos = FVector::ZeroVector;   // world, cm (Z follows the road)
	float Heading = 0.f;
	float Vx = 0.f, Vy = 0.f, YawRate = 0.f;
	float Steer = 0.f, SteerCmd = 0.f;   // front-wheel travel (direct steering) and the smoothed sideways command (lane steering)
	float RoomL = 5.f, RoomR = 5.f, GhostT = 0.f, EscAct = 0.f, LaneTrim = 0.f, SinceSteer = 0.f, LatVelF = 0.f, ScrapeAmt = 0.f, Rumble = 0.f, SteerTorque = 0.f, TurboSpin = 0.f, OnBoostTime = 0.f, HoldTime = 0.f, HoldSign = 0.f, SteerHold = 0.f, JointAcc = 0.f, JointKick = 0.f;
	bool bSupercharger = false;
	TArray<FString> ExtraPaint, NotPaint;
	FOgDamage Dmg;
	EOgDamageMode DamageMode = EOgDamageMode::Realistic;
	TArray<FString> DamageEvents;
	UPROPERTY() TArray<TObjectPtr<class UMaterialInstanceDynamic>> BodyMids;
	float SurfaceGrip = 1.f, SurfaceWet = 0.f, MisfireT = 0.f, MisfireCut = 0.f, SteamAcc = 0.f, SprayAcc = 0.f;
	FVector2D Wind = FVector2D::ZeroVector;
	bool bDeadSaid = false;
	TArray<FVector> FlameBase, FlamePos, FlameDir;
	float FlameT = 0.f, FlameSize = 1.f, FlameBlue = 0.f;
	FDynamicForceFeedbackHandle RumbleBig = 0, RumbleSmall = 0;
	int32 GearNum = 1, WantShift = 0;
	float Rpm = 900.f, ShiftT = 0.f, Boost = 0.f, LimiterCut = 0.f;
	float AxF = 0.f, AyF = 0.f;
	float Fz[4] = {4000, 4000, 4000, 4000};
	float Omega[4] = {0, 0, 0, 0};       // wheel spin, rad/s
	float AbsCut[4] = {0, 0, 0, 0}, TcCut = 0.f, WheelSlip[4] = {0, 0, 0, 0}, WheelAngle[4] = {0, 0, 0, 0};
	float Slide = 0.f, Spin = 0.f, Lock = 0.f, LastDelta = 0.f;
	float Grade = 0.f, RoadRel = 0.f, YawRelRate = 0.f, RoadCurv = 0.f, RelTarget = 0.f, AutoDelta = 0.f;
	bool bReverse = false, bDirect = false;

	// ---- inputs and aids
	float InThrottle = 0.f, InBrake = 0.f, InHand = 0.f, InSteerRaw = 0.f, LoadSm = 0.f;
	bool bAnalog = false, bKeys = true, bPad = false;
	bool bManual = false; float ManualT = 0.f, ManualB = 0.f, ManualS = 0.f;
	bool bAuto = false; float AutoLateral = 0.f, AutoKmh = 0.f;
	bool bTC = true, bSteerAssist = true, bAutoBox = true, bFrozen = false;

	// ---- visuals / audio bookkeeping
	float WheelSpin[2] = {0, 0};
	float BodyPitch = 0.f, BodyRoll = 0.f, PitchVel = 0.f, RollVel = 0.f, ShiftKick = 0.f, ShakeT = 0.f;
	int32 CamMode = 0;
	TArray<TArray<FOgLoop>> OnVoices;   // alternative on-throttle recording sets (V cycles them)
	TArray<FOgLoop> OffLoops;
	int32 Voice = 0;
	float AudioLoad = 0.f, PrevThrottle = 0.f, PopTimer = 0.f, BovCooldown = 0.f;
	int32 PopsLeft = 0;
	float LastCrashTime = -10.f, DbgLat = 0.f, LastScrape = -10.f;
	bool bLights = false, bHorn = false;
	float ManualHand = 0.f;
	float LookYaw = 0.f, LookTarget = 0.f, SteerShown = 0.f, EmitAcc = 0.f, OrbitYaw = 150.f;
	TArray<FString> DashType;
	TArray<FOgPuff> PuffState;
	int32 PuffNext = 0, SkidNext = 0;
	FVector LastSkid[4] = {FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector};
	FVector CockpitEye = FVector(-12.f, -37.f, 113.f);
};
