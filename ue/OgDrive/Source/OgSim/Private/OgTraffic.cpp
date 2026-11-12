#include "OgTraffic.h"
#include "OgRoad.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Pawn.h"
#include "OgCar.h"
#include "Misc/CommandLine.h"

namespace
{
	constexpr float M = 100.f;
	constexpr float Kmh = 100.f / 3.6f;   // km/h -> cm/s
	constexpr float PlayerHalfL = 2.45f, PlayerHalfW = 0.95f;
	constexpr int32 DensityCount[3] = {28, 42, 56};
	inline uint8 Bit(int32 Lane) { return (uint8)(1 << (Lane % 3)); }
	inline float Smoother(float T) { T = FMath::Clamp(T, 0.f, 1.f); return T * T * T * (T * (T * 6.f - 15.f) + 10.f); }
}

const TArray<FOgTrafficType>& AOgTraffic::Types()
{
	// Length and height are each model's own (the mesh origin is its box centre, so the height puts the wheels on the
	// road); width is the body without mirrors, which is what counts for contact and near misses. Lamp = half the
	// distance between the tail lamps and their height above the road. Models: SourceArt/tools/traffic_from_cars.py
	// (Car*: the converted cars cut down to a shell) and traffic_models.py (everything else).
	auto C = [](float R, float G, float B) { return FLinearColor(R, G, B); };
	const FLinearColor White = C(.86f, .86f, .85f), Silver = C(.55f, .56f, .58f), Grey = C(.2f, .21f, .22f), Black = C(.02f, .02f, .022f);
	const FLinearColor Red = C(.45f, .03f, .03f), Blue = C(.04f, .1f, .32f), Brown = C(.22f, .13f, .08f), Ochre = C(.7f, .32f, .03f);
	static const TArray<FOgTrafficType> T = {
		// name          length width height        km/h       share  slow  accel  paints                          lamps
		{TEXT("Hatchback"), {3.88f, 1.72f, 1.52f}, {65, 100}, 0.12f, false, 1.7f, {White, Silver, Red, Grey}, {0.57f, 0.77f}},
		{TEXT("Sedan"), {4.28f, 1.73f, 1.49f}, {75, 110}, 0.08f, false, 1.9f, {White, Silver, Grey, Brown}, {0.57f, 0.70f}},
		{TEXT("Taxi"), {4.03f, 1.68f, 1.50f}, {55, 85}, 0.06f, false, 1.4f, {Black, Black, Black, Black}, {0.55f, 0.70f}},
		{TEXT("MUV"), {4.74f, 1.83f, 1.82f}, {75, 110}, 0.07f, false, 1.7f, {White, Silver, Grey, White}, {0.60f, 0.86f}},
		{TEXT("CarHatchM"), {4.41f, 1.77f, 1.44f}, {85, 125}, 0.06f, false, 2.2f, {White, Blue, Grey, Red}, {0.66f, 0.92f}},
		{TEXT("CarSedanF"), {4.90f, 1.89f, 1.46f}, {85, 125}, 0.06f, false, 2.2f, {Black, Silver, Grey, White}, {0.68f, 0.88f}},
		{TEXT("CarCoupeA"), {4.47f, 1.78f, 1.36f}, {85, 125}, 0.03f, false, 2.3f, {Silver, Blue, Black, Red}, {0.62f, 0.86f}},
		{TEXT("CarCoupeB"), {4.70f, 1.80f, 1.37f}, {85, 125}, 0.02f, false, 2.3f, {White, Grey, Black, Blue}, {0.64f, 0.88f}},
		{TEXT("CarSuvA"), {4.72f, 1.87f, 1.76f}, {80, 120}, 0.06f, false, 1.9f, {Black, Silver, White, Brown}, {0.72f, 1.05f}},
		{TEXT("CarSuvB"), {4.93f, 1.99f, 1.62f}, {80, 120}, 0.05f, false, 2.0f, {White, Black, Grey, Blue}, {0.72f, 1.05f}},
		{TEXT("Pickup"), {4.39f, 1.60f, 1.85f}, {50, 75}, 0.05f, true, 1.1f, {White, White, Blue, Red}, {0.59f, 0.78f}},
		{TEXT("Tempo"), {5.69f, 1.98f, 2.73f}, {60, 85}, 0.04f, true, 1.1f, {White, White, Silver, C(.75f, .7f, .5f)}, {0.79f, 1.10f}},
		{TEXT("Truck"), {8.83f, 2.50f, 3.02f}, {45, 65}, 0.06f, true, 0.7f, {Ochre, Brown, Blue, C(.6f, .08f, .05f)}, {1.03f, 0.96f}},
		{TEXT("Container"), {8.23f, 2.50f, 3.46f}, {48, 68}, 0.04f, true, 0.7f, {White, C(.1f, .2f, .45f), Silver, C(.5f, .08f, .05f)}, {1.03f, 0.96f}},
		{TEXT("Tanker"), {9.03f, 2.50f, 3.27f}, {45, 62}, 0.03f, true, 0.6f, {White, Silver, Ochre, White}, {1.03f, 0.96f}},
		{TEXT("Bus"), {11.26f, 2.55f, 3.15f}, {55, 72}, 0.05f, true, 0.8f, {Red, Red, C(.75f, .75f, .72f), Blue}, {0.99f, 1.20f}},
		{TEXT("Auto"), {2.71f, 1.36f, 1.83f}, {38, 52}, 0.05f, true, 0.9f, {Black, Black, Black, Black}, {0.46f, 0.70f}},
		{TEXT("Bike"), {1.93f, 0.78f, 1.78f}, {60, 95}, 0.07f, false, 2.2f, {Black, Red, Blue, Silver}, {0.03f, 0.86f}},
	};
	return T;
}

AOgTraffic::AOgTraffic()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Tags.Add(TEXT("Traffic"));
}

float AOgTraffic::Wrap(float D) const
{
	const float L = Road->Length();
	return FMath::Fmod(FMath::Fmod(D, L) + L, L);
}

float AOgTraffic::Rel(float S, float PlayerS) const
{
	const float L = Road->Length();
	return Wrap(S - PlayerS + L * 0.5f) - L * 0.5f;
}

// Progress along the car's own direction of travel, measured from the player (cm).
float AOgTraffic::Prog(const FOgTrafficCar& C, float PlayerS) const
{
	return OgLanes::Forward(C.Lane) ? Rel(C.S, PlayerS) : -Rel(C.S, PlayerS);
}

void AOgTraffic::Init(AOgRoad* InRoad, int32 PerDirection)
{
	Road = InRoad;
	PerDir = PerDirection;
	bGhost = bGhostFlag = FParse::Param(FCommandLine::Get(), TEXT("OgGhost"));   // test runs: the player passes through traffic
	Rng.Initialize(1307);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Og/Materials/M_TrafficPaint.M_TrafficPaint"));
	if (!Paint) Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	const int32 N = PerDirection * 2;
	Cars.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		FOgTrafficCar& C = Cars[i];
		// Weighted type pick.
		float X = Rng.FRand(), Acc = 0;
		for (int32 t = 0; t < Types().Num(); ++t) { Acc += Types()[t].Weight; if (X <= Acc) { C.Type = t; break; } }
		const FOgTrafficType& T = Types()[C.Type];

		// A real model if one has been imported for this type, else a sized box.
		UStaticMesh* Model = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Og/Traffic/SM_%s.SM_%s"), *T.Name.ToString(), *T.Name.ToString()));
		auto* Mc = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Traffic_%03d"), i));
		Mc->SetStaticMesh(Model ? Model : Cube);
		Mc->SetMobility(EComponentMobility::Movable);
		Mc->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Mc->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Mc->SetSimulatePhysics(false);
		Mc->SetupAttachment(RootComponent);
		Mc->RegisterComponent();
		if (Model) { const FLinearColor Pc = T.Colors[Rng.RandHelper(4)]; Mc->SetCustomPrimitiveDataVector4(0, FVector4(Pc.R, Pc.G, Pc.B, 1.f)); }   // each vehicle its own paint
		if (!Model)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Paint, Mc);
			Mid->SetVectorParameterValue(TEXT("Color"), T.Colors[Rng.RandHelper(4)]);
			Mc->SetMaterial(0, Mid);
			Mc->SetRelativeScale3D(T.Size);   // cube is 1 m
		}
		Meshes.Add(Mc);
		C.Mesh = Mc;
		C.Lane = i < PerDirection ? Rng.RandRange(0, 2) : Rng.RandRange(3, 5);
		C.Bob = Rng.FRandRange(0.f, 6.28f);
		PickDriver(C);
	}

	// Brake lights and indicators: two small glowing blocks per vehicle each, drawn as two instanced meshes.
	auto Lamps = [&](const TCHAR* Name, const TCHAR* Mat) -> UInstancedStaticMeshComponent*
	{
		UMaterialInterface* Mi = LoadObject<UMaterialInterface>(nullptr, Mat, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mi || !Cube) return nullptr;
		auto* I = NewObject<UInstancedStaticMeshComponent>(this, Name);
		I->SetStaticMesh(Cube);
		I->SetMaterial(0, Mi);
		I->SetMobility(EComponentMobility::Movable);
		I->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		I->SetCastShadow(false);
		I->SetupAttachment(RootComponent);
		I->RegisterComponent();
		for (int32 k = 0; k < N * 2; ++k) I->AddInstance(FTransform(FQuat::Identity, FVector(0, 0, -100000.f), FVector(0.001f)), true);
		return I;
	};
	BrakeLamps = Lamps(TEXT("BrakeLamps"), TEXT("/Game/Og/Materials/FX/M_LampRed.M_LampRed"));
	Blinkers = Lamps(TEXT("Blinkers"), TEXT("/Game/Og/Materials/FX/M_LampAmber.M_LampAmber"));
	UE_LOG(LogTemp, Display, TEXT("OG TRAFFIC %d vehicles, brake lamps=%d indicators=%d"), N, BrakeLamps ? 1 : 0, Blinkers ? 1 : 0);
	Populate(0.f);
}

// Lane, cruising speed and temperament for a vehicle (re)entering the road.
void AOgTraffic::PickDriver(FOgTrafficCar& C)
{
	const FOgTrafficType& T = Types()[C.Type];
	const int32 Base = OgLanes::Forward(C.Lane) ? 0 : 3;
	// Slow vehicles keep left; the rest favour the middle and slow lanes, with fewer in the fast lane.
	const float X = Rng.FRand();
	const int32 K = T.bSlow ? (X < 0.85f ? 2 : 1) : (X < 0.24f ? 0 : X < 0.64f ? 1 : 2);
	C.Lane = Base + K;
	C.FromLane = C.WantLane = -1; C.LcT = -1.f; C.Signal = 0.f;
	C.Lateral = OgLanes::Offset(C.Lane); C.LatVel = 0.f;
	C.V0 = Rng.FRandRange(T.Kmh.X, T.Kmh.Y) * (K == 0 ? 1.14f : K == 1 ? 1.f : 0.9f) * Kmh;
	C.V = C.V0; C.Acc = 0.f;
	C.Headway = Rng.FRandRange(0.9f, 1.6f);
	C.LcDur = Rng.FRandRange(2.1f, 3.0f);
	C.NextThink = Time + Rng.FRandRange(1.f, 4.f);
	C.bPassed = false; C.PrevAhead = 0.f; C.bHold = false; C.bBrake = false;
	C.LaneMask = Bit(C.Lane);
}

// Tries to put C at distance S along the loop: its lane must be clear there and it must not complete a wall of
// vehicles across the player's three lanes.
bool AOgTraffic::PlaceFree(FOgTrafficCar& C, float PlayerS, float S) const
{
	const bool bFwd = OgLanes::Forward(C.Lane);
	uint8 Mask = Bit(C.Lane);
	for (const FOgTrafficCar& O : Cars)
	{
		if (&O == &C || !O.bActive || O.bWaiting || O.S < -1e11f || OgLanes::Forward(O.Lane) != bFwd) continue;   // S < -1e11: not placed yet
		const float D = FMath::Abs(Rel(O.S, S));
		if (O.Lane == C.Lane && D < 38 * M) return false;
		if (bFwd && D < 90 * M) Mask |= O.LaneMask;
	}
	if (Mask == 7) return false;
	C.S = S;
	return true;
}

void AOgTraffic::Respawn(FOgTrafficCar& C, float PlayerS, float PlayerV)
{
	if (C.bWreck) { C.Mesh->SetSimulatePhysics(false); C.Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic")); C.bWreck = false; }
	PickDriver(C);
	// Normally re-enter far ahead (same-direction traffic is overtaken, oncoming traffic drives toward the player).
	// When the player is slower than the traffic, some of it comes up from behind instead.
	const bool bBehind = OgLanes::Forward(C.Lane) && PlayerV < C.V0 * 0.8f && Rng.FRand() < 0.6f;
	for (int32 Try = 0; Try < 12; ++Try)
	{
		const float At = bBehind ? -Rng.FRandRange(280, 460) * M : Rng.FRandRange(900, 1800) * M;
		if (PlaceFree(C, PlayerS, Wrap(PlayerS + At))) { C.bWaiting = false; return; }
	}
	// Nowhere free just now: wait off the road and try again next frame rather than squeeze in and block it.
	C.bWaiting = true; C.LaneMask = 0;
	C.Mesh->SetWorldLocation(FVector(0, 0, -50000.f), false, nullptr, ETeleportType::TeleportPhysics);
}

void AOgTraffic::SetDensity(int32 Level)
{
	const int32 Want = FMath::Min(PerDir, DensityCount[FMath::Clamp(Level, 0, 2)]);
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		FOgTrafficCar& C = Cars[i];
		const bool bOn = (i % PerDir) < Want;
		if (bOn == C.bActive) continue;
		C.bWaiting = false;
		if (C.bWreck) { C.Mesh->SetSimulatePhysics(false); C.Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic")); C.bWreck = false; }
		C.bActive = bOn;
		C.Mesh->SetVisibility(bOn);
		C.Mesh->SetCollisionEnabled(bOn ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (!bOn) C.Mesh->SetWorldLocation(FVector(0, 0, -50000.f), false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void AOgTraffic::Populate(float PlayerS)
{
	for (FOgTrafficCar& C : Cars) { if (C.bWreck) { C.Mesh->SetSimulatePhysics(false); C.Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic")); C.bWreck = false; } C.S = -1e12f; }
	for (FOgTrafficCar& C : Cars)
	{
		if (!C.bActive) continue;
		PickDriver(C);
		bool bDone = false;
		for (int32 Try = 0; Try < 30 && !bDone; ++Try)
		{
			const float At = Rng.FRandRange(-420, 1750) * M;
			if (FMath::Abs(At) < 160 * M) continue;   // nothing right on top of the player
			bDone = PlaceFree(C, PlayerS, Wrap(PlayerS + At));
		}
		C.bWaiting = !bDone;
		if (bDone) Place(C, 0.f); else { C.S = 0.f; C.LaneMask = 0; C.Mesh->SetWorldLocation(FVector(0, 0, -50000.f), false, nullptr, ETeleportType::TeleportPhysics); }
	}
}

void AOgTraffic::ClearAround(float PlayerS, float R)
{
	for (FOgTrafficCar& C : Cars)
		if (C.bActive && !C.bWaiting && FMath::Abs(Rel(C.S, PlayerS)) < R) { Respawn(C, PlayerS, 1e6f); if (!C.bWaiting) Place(C, 0.f); }
}

void AOgTraffic::Place(FOgTrafficCar& C, float Dt)
{
	const FOgTrafficType& T = Types()[C.Type];
	const bool bFwd = OgLanes::Forward(C.Lane);
	FTransform X = Road->At(C.S, C.Lateral, bFwd);
	// The body points where it is going (a few degrees across the lanes during a change), dips under braking, squats
	// under power and leans a little as it moves over.
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(C.LatVel * M, FMath::Max(C.V, 400.f))) * (bFwd ? 1.f : -1.f);
	if (Dt > 0.f)
	{
		C.Pitch = FMath::FInterpTo(C.Pitch, FMath::Clamp(C.Acc / M * 0.42f, -2.6f, 1.4f), Dt, 5.f);
		C.Roll = FMath::FInterpTo(C.Roll, FMath::Clamp(-C.LatVel * 1.6f * (bFwd ? 1.f : -1.f), -2.5f, 2.5f), Dt, 4.f);
	}
	const float Bob = FMath::Sin(Time * 7.3f + C.Bob) * FMath::Min(1.f, C.V / 1500.f) * 0.7f;
	X.SetRotation(X.GetRotation() * FQuat(FRotator(C.Pitch, Yaw, C.Roll)));
	X.AddToTranslation(FVector(0, 0, T.Size.Z * 0.5f * M + 2.f + Bob));
	X.SetScale3D(C.Mesh->GetRelativeScale3D());
	C.Mesh->SetWorldTransform(X, false, nullptr, ETeleportType::None);
}

void AOgTraffic::MakeWreck(FOgTrafficCar& C, const FVector& Vel, float SpinSide)
{
	const FOgTrafficType& T = Types()[C.Type];
	const float Mass = T.Size.X * T.Size.Y * T.Size.Z * 110.f;
	C.bWreck = true; C.WreckTime = Time; C.LastHit = Time;
	C.FromLane = C.WantLane = -1; C.LcT = -1.f; C.Signal = 0.f; C.bHold = false; C.bBrake = true;
	// A wreck is a free body with its real weight. It collides with the road, the walls and other wrecks, but NOT with
	// the player's car or with moving traffic: those are moved by the driving and traffic models, not by the physics
	// engine, and a body shoved by something that cannot be pushed back gets thrown into the sky. Every hit between
	// them goes through the momentum exchange in AOgCar::Impact instead, with both masses.
	C.Mesh->SetCollisionObjectType(ECC_PhysicsBody);
	C.Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	C.Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	C.Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	C.Mesh->SetSimulatePhysics(true);
	C.Mesh->SetMassOverrideInKg(NAME_None, Mass, true);
	C.Mesh->SetLinearDamping(0.35f);
	C.Mesh->SetAngularDamping(1.4f);
	if (FBodyInstance* Bi = C.Mesh->GetBodyInstance()) { Bi->SetMaxDepenetrationVelocity(150.f); Bi->COMNudge = FVector(0, 0, -T.Size.Z * 22.f); Bi->UpdateMassProperties(); }   // heavy and low: it slides and turns, it does not tumble
	const float Light = FMath::Clamp(1200.f / Mass, 0.12f, 1.f);   // a hatchback spins away, a bus barely notices
	C.Mesh->SetPhysicsLinearVelocity(FVector(Vel.X, Vel.Y, 0.f));
	C.Mesh->SetPhysicsAngularVelocityInDegrees(FVector(0.f, 0.f, SpinSide * Rng.FRandRange(25, 90)) * Light);
}

void AOgTraffic::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Road || Cars.Num() == 0) return;
	Dt = FMath::Min(Dt, 0.05f);
	Time += Dt;

	APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	const FVector PL = P ? P->GetActorLocation() : FVector::ZeroVector;
	const float PS = P ? Road->DistanceOf(PL) : 0.f;
	const FTransform PRoad = Road->At(PS, 0);
	const FVector PRight = PRoad.GetRotation().GetRightVector();
	const float PLat = FVector::DotProduct(PL - PRoad.GetLocation(), PRight) / M;
	AOgCar* PCar = Cast<AOgCar>(P);
	const float PFwdSpeed = PCar ? FVector::DotProduct(PCar->WorldVel(), PRoad.GetRotation().GetForwardVector()) : 0.f;
	int32 PLane = -1;
	for (int32 l = 0; l < 6; ++l) if (FMath::Abs(PLat - OgLanes::Offset(l)) < OgLanes::LaneWidth * 0.6f) PLane = l;

	// The open lane is guaranteed this much clear road between groups of vehicles: about one second of closing speed,
	// which is a lane change with margin. Sized for at least 220 km/h so the road is already arranged when the player arrives.
	Window = FMath::Clamp((FMath::Max(PFwdSpeed, 220.f * Kmh) - 80.f * Kmh) * 1.05f, 42 * M, 85 * M);

	// ---- where everything is: progress from the player, and which lanes each vehicle blocks.
	TArray<float> Pr; Pr.SetNumUninitialized(Cars.Num());
	TArray<int32> Fwd;   // the player's carriageway, front first
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		FOgTrafficCar& C = Cars[i];
		if (C.bActive && C.bWaiting) Respawn(C, PS, PFwdSpeed);
		if (!C.bActive || C.bWaiting) { Pr[i] = 1e12f; C.LaneMask = 0; continue; }
		if (C.bWreck)
		{
			// A wreck lies wherever the physics engine left it: work out its place on the road and what it blocks.
			const FVector Loc = C.Mesh->GetComponentLocation();
			C.S = Road->DistanceOf(Loc);
			const FTransform RT = Road->At(C.S, 0);
			C.Lateral = FVector::DotProduct(Loc - RT.GetLocation(), RT.GetRotation().GetRightVector()) / M;
			C.V = 0.f; C.LaneMask = 0;
			const int32 Base = C.Lateral < 0.f ? 0 : 3;
			for (int32 k = 0; k < 3; ++k) if (FMath::Abs(C.Lateral - OgLanes::Offset(Base + k)) < 2.6f) C.LaneMask |= Bit(k);
			C.Lane = Base + FMath::Clamp(FMath::RoundToInt((FMath::Abs(C.Lateral) - OgLanes::InnerEdge) / OgLanes::LaneWidth - 0.5f), 0, 2);
		}
		else C.LaneMask = Bit(C.Lane) | (C.FromLane >= 0 ? Bit(C.FromLane) : 0);
		Pr[i] = Prog(C, PS);
		if (OgLanes::Forward(C.Lane)) Fwd.Add(i);
		C.bHold = false;
	}
	Fwd.Sort([&](int32 A, int32 B) { return Pr[A] > Pr[B]; });

	// ---- no walls. Walk the player's carriageway from the front. Vehicles closer together than the window form a
	// group; a group may block two lanes but never all three. The vehicle that would complete the wall hangs back
	// until it is a full window behind the group, and then starts a group of its own. A vehicle catching a group up
	// is told early enough to lose its extra speed comfortably before it gets there.
	{
		uint8 Mask = 0; int32 Prev = -1;
		for (int32 i : Fwd)
		{
			FOgTrafficCar& C = Cars[i];
			if (Prev >= 0)
			{
				const float Dv = FMath::Max(0.f, C.V - Cars[Prev].V);
				const float Reach = Window * 1.1f + Dv * Dv / (2.f * 180.f) + Dv * 0.6f;
				if (Pr[Prev] - Pr[i] < Reach)
				{
					if ((Mask | C.LaneMask) == 7 && !C.bWreck)
					{
						// It leaves this group and leads the next one, so whatever is behind it lines up against it in turn.
						C.bHold = true; C.HoldProg = Pr[Prev]; C.HoldV = Cars[Prev].V;
						Mask = C.LaneMask; Prev = i;
						continue;
					}
					Mask |= C.LaneMask; Prev = i;
					continue;
				}
			}
			Mask = C.LaneMask; Prev = i;
		}
		// Measure what the player actually faces in the next 700 m: a run of vehicles, each within 60 % of the window
		// of the next, that between them block every lane. (Reported by test runs; nothing in the game depends on it.)
		WorstWall = 0.f; Mask = 0; Prev = -1;
		for (int32 i : Fwd)
		{
			if (Pr[i] > 700 * M || Pr[i] < 10 * M) continue;
			if (Prev >= 0 && Pr[Prev] - Pr[i] < Window * 0.6f) { Mask |= Cars[i].LaneMask; if (Mask == 7) WorstWall = FMath::Max(WorstWall, Window - (Pr[Prev] - Pr[i])); }
			else Mask = Cars[i].LaneMask;
			Prev = i;
		}
	}

	// Nearest vehicle ahead in a lane (centre-to-centre distance, cm), the player included.
	auto Leader = [&](int32 Lane, float MyProg, int32 Self, float& LeaderV, float& LeaderLen)
	{
		const bool bFwd = OgLanes::Forward(Lane);
		float Best = 1e9f; LeaderV = 0.f; LeaderLen = 4.f;
		for (int32 j = 0; j < Cars.Num(); ++j)
		{
			const FOgTrafficCar& O = Cars[j];
			if (j == Self || !O.bActive || OgLanes::Forward(O.Lane) != bFwd || !(O.LaneMask & Bit(Lane))) continue;
			const float D = Pr[j] - MyProg;
			if (D > 0.f && D < Best) { Best = D; LeaderV = O.V; LeaderLen = Types()[O.Type].Size.X; }
		}
		if (PLane == Lane && -MyProg > 0.f && -MyProg < Best) { Best = -MyProg; LeaderV = FMath::Max(0.f, PFwdSpeed); LeaderLen = PlayerHalfL * 2.f; }
		return Best;
	};
	auto Follower = [&](int32 Lane, float MyProg, int32 Self, float& FollowerV)
	{
		const bool bFwd = OgLanes::Forward(Lane);
		float Best = 1e9f; FollowerV = 0.f;
		for (int32 j = 0; j < Cars.Num(); ++j)
		{
			const FOgTrafficCar& O = Cars[j];
			if (j == Self || !O.bActive || OgLanes::Forward(O.Lane) != bFwd || !(O.LaneMask & Bit(Lane))) continue;
			const float D = MyProg - Pr[j];
			if (D > 0.f && D < Best) { Best = D; FollowerV = O.V; }
		}
		return Best;
	};
	// Is it safe and fair for vehicle i to move into lane Want right now?
	auto CanChange = [&](int32 i, int32 Want)
	{
		const FOgTrafficCar& C = Cars[i];
		const float MyProg = Pr[i], Len = Types()[C.Type].Size.X * M;
		float LV, LLen, FV;
		const float Ahead = Leader(Want, MyProg, i, LV, LLen) - Len;
		const float Behind = Follower(Want, MyProg, i, FV) - Len;
		if (Ahead < FMath::Max(14 * M, C.V * 0.9f + (C.V - LV) * 2.f)) return false;
		if (Behind < FMath::Max(12 * M, FV * 1.0f + (FV - C.V) * 2.5f)) return false;
		if (!OgLanes::Forward(C.Lane)) return true;
		// The player's side of the road. Never beside the player, and never while the player is closing fast from
		// behind: the whole manoeuvre (signal + move) has to be over, with a second to spare, before the player gets here.
		if (FMath::Abs(MyProg) < 32 * M) return false;
		const float Closing = PFwdSpeed - C.V;
		if (MyProg > 0.f && Closing > 3.f * M && MyProg / Closing < C.LcDur + 2.4f) return false;
		// And never if it would put a vehicle in every lane at once.
		uint8 Mask = Bit(C.Lane) | Bit(Want);
		for (int32 j : Fwd) if (j != i && FMath::Abs(Pr[j] - MyProg) < Window + Len) Mask |= Cars[j].LaneMask;
		return Mask != 7;
	};

	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		FOgTrafficCar& C = Cars[i];
		if (!C.bActive || C.bWaiting) continue;
		const FOgTrafficType& T = Types()[C.Type];
		const float MyProg = Pr[i];
		const bool bFwd = OgLanes::Forward(C.Lane);
		const float R = Rel(C.S, PS);

		if (C.bWreck)
		{
			// The physics engine owns a wreck. The player can still run into it; it is recycled once left well behind.
			const float Age = Time - C.WreckTime;
			if (PCar && !bGhost && Age > 0.4f && Time - C.LastHit > 0.6f && FMath::Abs(R) < (T.Size.X * 0.5f + PlayerHalfL) * M && FMath::Abs(C.Lateral - PLat) < T.Size.Y * 0.5f + PlayerHalfW)
			{
				C.LastHit = Time;
				const float Mass = T.Size.X * T.Size.Y * T.Size.Z * 110.f;
				{ const FVector Nv = PCar->Impact(Mass, C.Mesh->GetPhysicsLinearVelocity(), C.Mesh->GetComponentLocation(), this, FVector2D(C.Mesh->GetForwardVector()), T.Size); C.Mesh->SetPhysicsLinearVelocity(FVector(Nv.X, Nv.Y, FMath::Min(C.Mesh->GetPhysicsLinearVelocity().Z, 0.f))); }
			}
			if ((Age > 6.f && FMath::Abs(R) > 250 * M) || Age > 25.f || C.Mesh->GetComponentLocation().Z < -2000.f) { Respawn(C, PS, PFwdSpeed); if (!C.bWaiting) Place(C, 0.f); }
			continue;
		}

		// Recycle vehicles left far behind or run far ahead (measured along the loop, so it also works for oncoming lanes).
		if (R < -500 * M || R > 1850 * M) { Respawn(C, PS, PFwdSpeed); if (!C.bWaiting) Place(C, 0.f); continue; }

		// ---- following (Intelligent Driver Model, cm and cm/s): each driver has their own headway and pull.
		float LeaderV, LeaderLen;
		const float Gap = Leader(C.Lane, MyProg, i, LeaderV, LeaderLen) - (T.Size.X + LeaderLen) * 0.5f * M;
		const float A = T.Accel * M, B = 300.f, S0 = 250.f;
		const float SStar = S0 + FMath::Max(0.f, C.V * C.Headway + C.V * (C.V - LeaderV) / (2.f * FMath::Sqrt(A * B)));
		float Acc = A * (1.f - FMath::Pow(C.V / FMath::Max(C.V0, 1.f), 4.f) - FMath::Square(SStar / FMath::Max(Gap, 50.f)));
		if (C.bHold)
		{
			// Hang back a full window behind the group ahead: gently, so it reads as a driver easing off, not a brake test.
			// Lose the closing speed in the room there is, then hold station; firm only if it has been left late.
			const float Room = (C.HoldProg - MyProg) - Window * 1.1f, Dv = C.V - C.HoldV;
			const float Need = Dv > 0.f ? -Dv * Dv / (2.f * FMath::Max(Room, 150.f)) : 0.f;
			Acc = FMath::Min(Acc, FMath::Clamp(Need + Room * 0.3f - Dv * 0.9f, -520.f, A));
		}
		Acc = FMath::Max(Acc, -900.f);
		C.V = FMath::Clamp(C.V + Acc * Dt, 0.f, C.V0 * 1.1f);
		C.Acc = FMath::FInterpTo(C.Acc, Acc, Dt, 6.f);
		C.bBrake = C.Acc < (C.bBrake ? -40.f : -90.f);
		C.S = Wrap(C.S + (bFwd ? C.V : -C.V) * Dt);

		// ---- lane changes: decide, signal, check again, then ease across.
		if (C.LcT < 0.f && C.Signal <= 0.f && Time > C.NextThink)
		{
			C.NextThink = Time + Rng.FRandRange(1.2f, 3.5f);
			const int32 K = C.Lane % 3, Base = C.Lane - K;
			int32 Want = -1;
			if (C.V < C.V0 * 0.85f && Gap < 55 * M) Want = K > 0 ? C.Lane - 1 : (Rng.FRand() < 0.4f ? C.Lane + 1 : -1);   // held up: go round
			if (Want < 0 && T.bSlow && K < 2) Want = C.Lane + 1;                                                     // slow vehicles keep left
			if (Want < 0 && !T.bSlow && K < 2 && Rng.FRand() < 0.1f) Want = C.Lane + 1;                             // finished overtaking: move back
			if (Want >= Base && Want < Base + 3 && CanChange(i, Want)) { C.WantLane = Want; C.Signal = Rng.FRandRange(1.0f, 1.5f); }
		}
		if (C.Signal > 0.f && (C.Signal -= Dt) <= 0.f)
		{
			if (CanChange(i, C.WantLane)) { C.FromLane = C.Lane; C.Lane = C.WantLane; C.LatFrom = C.Lateral; C.LcT = 0.f; C.LaneMask = Bit(C.Lane) | Bit(C.FromLane); }
			else C.WantLane = -1;   // the gap closed (or the player turned up): indicator off, stay put
		}
		const float LatPrev = C.Lateral;
		if (C.LcT >= 0.f)
		{
			C.LcT += Dt / C.LcDur;
			C.Lateral = FMath::Lerp(C.LatFrom, OgLanes::Offset(C.Lane), Smoother(C.LcT));
			if (C.LcT > 0.72f) C.FromLane = -1;
			if (C.LcT >= 1.f) { C.LcT = -1.f; C.WantLane = -1; C.Lateral = OgLanes::Offset(C.Lane); }
		}
		C.LatVel = Dt > 1e-4f ? (C.Lateral - LatPrev) / Dt : 0.f;

		// ---- the player goes past: report it (the game mode scores near misses and overtakes).
		if (P && bFwd)
		{
			if (C.PrevAhead > 0.f && MyProg <= 0.f && !C.bPassed && FMath::Abs(MyProg) < 15 * M)
			{
				C.bPassed = true;
				FOgPass E;
				E.RelKmh = (PFwdSpeed - C.V) / Kmh;
				const float Clear = FMath::Abs(PLat - C.Lateral) - (T.Size.Y * 0.5f + PlayerHalfW);
				E.ClearM = FMath::Max(Clear, 0.f); E.Type = T.Name; E.Side = C.Lateral > PLat ? 1.f : -1.f;
				E.bNear = Clear < 1.1f && Clear > -0.6f && E.RelKmh > 25.f;
				if (E.RelKmh > 15.f) OnPass.Broadcast(E);
			}
			if (MyProg > 40 * M) C.bPassed = false;
			C.PrevAhead = MyProg;
		}
		Place(C, Dt);

		// ---- running into a wreck: this vehicle is knocked loose too (pile-ups), and shoves the wreck on.
		for (int32 j = 0; j < Cars.Num(); ++j)
		{
			FOgTrafficCar& O = Cars[j];
			if (!O.bWreck || !O.bActive || O.bWaiting || Time - O.WreckTime < 0.3f || OgLanes::Forward(O.Lane) != bFwd) continue;
			const FOgTrafficType& OT = Types()[O.Type];
			if (FMath::Abs(Pr[j] - MyProg) > (T.Size.X + OT.Size.X) * 0.5f * M || FMath::Abs(O.Lateral - C.Lateral) > (T.Size.Y + OT.Size.Y) * 0.5f || C.V < 4.f * M) continue;
			const FVector Dir = Road->At(C.S, 0).GetRotation().GetForwardVector() * (bFwd ? 1.f : -1.f);
			const float MyMass = T.Size.X * T.Size.Y * T.Size.Z * 110.f, OMass = OT.Size.X * OT.Size.Y * OT.Size.Z * 110.f;
			const FVector Shared = Dir * C.V * MyMass / (MyMass + OMass);   // plastic hit: both carry on at the shared speed
			O.Mesh->SetPhysicsLinearVelocity(O.Mesh->GetPhysicsLinearVelocity() * 0.3f + Shared);
			MakeWreck(C, Shared, C.Lateral > O.Lateral ? 1.f : -1.f);
			break;
		}
		if (C.bWreck) continue;

		// ---- touching the player: exchange momentum with the car's driving model (real masses), then hand this
		// vehicle to the physics engine so it spins away instead of standing there like a wall.
		if (PCar && !PCar->IsFrozen() && !bGhost)
		{
			const float FwdV = bFwd ? C.V : -C.V;
			const float Closing = FMath::Abs(PFwdSpeed - FwdV);
			const float HalfL = (T.Size.X * 0.5f + PlayerHalfL) * M + Closing * Dt + 10.f;
			const float HalfW = T.Size.Y * 0.5f + PlayerHalfW;
			if (FMath::Abs(Rel(C.S, PS)) < HalfL && FMath::Abs(C.Lateral - PLat) < HalfW)
			{
				const FVector Dir = Road->At(C.S, 0).GetRotation().GetForwardVector();
				const float Mass = T.Size.X * T.Size.Y * T.Size.Z * 110.f;
				const FVector After = PCar->Impact(Mass, Dir * FwdV + PRight * C.LatVel * M, C.Mesh->GetComponentLocation(), this, FVector2D(Dir), T.Size);
				MakeWreck(C, After, C.Lateral > PLat ? 1.f : -1.f);
			}
		}
	}
	{
		// Test aid: the highest any wreck has been thrown. On a road, wrecks should stay within a metre or two of it.
		static float Acc = 0.f, MaxUp = 0.f; Acc += Dt;
		for (const FOgTrafficCar& C : Cars) if (C.bWreck && C.bActive) MaxUp = FMath::Max(MaxUp, (float)(C.Mesh->GetComponentLocation().Z - Road->At(C.S, 0).GetLocation().Z) / 100.f);
		if (Acc > 10.f) { Acc = 0.f; UE_LOG(LogTemp, Display, TEXT("OG WRECKS highest above the road so far %.1f m"), MaxUp); }
	}
	UpdateLamps();
}

void AOgTraffic::UpdateLamps()
{
	if (!BrakeLamps && !Blinkers) return;
	const bool bBlinkOn = FMath::Fmod(Time, 0.7f) < 0.38f;
	const FTransform Hidden(FQuat::Identity, FVector(0, 0, -100000.f), FVector(0.001f));
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		const FOgTrafficCar& C = Cars[i];
		const FOgTrafficType& T = Types()[C.Type];
		const FTransform Body(C.Mesh->GetComponentQuat(), C.Mesh->GetComponentLocation());
		const float HalfL = T.Size.X * 0.5f * M, Y = T.Lamp.X * M;
		const float Z = (T.Lamp.Y - T.Size.Z * 0.5f) * M;
		if (BrakeLamps)
		{
			const bool bOn = C.bActive && !C.bWaiting && C.bBrake;
			for (int32 k = 0; k < 2; ++k)
				BrakeLamps->UpdateInstanceTransform(i * 2 + k, bOn ? FTransform(FQuat::Identity, FVector(-HalfL - 1.5f, k ? Y : -Y, Z), FVector(0.04f, FMath::Min(0.3f, T.Size.Y * 0.3f), 0.1f)) * Body : Hidden, true, false, true);
		}
		if (Blinkers)
		{
			// Indicator on the side it is moving to, front and rear, from the first blink until the move is done.
			const int32 To = C.LcT >= 0.f ? C.Lane : C.WantLane;
			const bool bOn = C.bActive && !C.bWaiting && !C.bWreck && bBlinkOn && To >= 0 && (C.Signal > 0.f || C.LcT >= 0.f);
			const float Side = bOn ? ((OgLanes::Offset(To) > C.Lateral) == OgLanes::Forward(C.Lane) ? 1.f : -1.f) : 1.f;
			for (int32 k = 0; k < 2; ++k)
				Blinkers->UpdateInstanceTransform(i * 2 + k, bOn ? FTransform(FQuat::Identity, FVector(k ? HalfL - 6.f : -HalfL - 2.f, Side * FMath::Min(Y + 12.f, T.Size.Y * 0.5f * M + 1.f), Z + (k ? -12.f : 0.f)), FVector(0.07f, 0.14f, 0.1f)) * Body : Hidden, true, false, true);
		}
	}
	if (BrakeLamps) BrakeLamps->MarkRenderStateDirty();
	if (Blinkers) Blinkers->MarkRenderStateDirty();
}

float AOgTraffic::FreeAhead(float PlayerS, float LatM, float HalfW, float RangeM, float& OutKmh) const
{
	float Best = RangeM; OutKmh = 0.f;
	for (const FOgTrafficCar& C : Cars)
	{
		if (!C.bActive || C.bWaiting || !OgLanes::Forward(C.Lane)) continue;
		const FOgTrafficType& T = Types()[C.Type];
		// A vehicle changing lanes sweeps everything between where it is and where it is going.
		const float Target = C.LcT >= 0.f ? OgLanes::Offset(C.Lane) : C.Lateral;
		const float Lo = FMath::Min(C.Lateral, Target) - T.Size.Y * 0.5f - HalfW, Hi = FMath::Max(C.Lateral, Target) + T.Size.Y * 0.5f + HalfW;
		if (LatM < Lo || LatM > Hi) continue;
		const float D = Rel(C.S, PlayerS) / 100.f - T.Size.X * 0.5f;
		if (D > -T.Size.X - 4.f && D < Best) { Best = FMath::Max(D, 0.f); OutKmh = C.bWreck ? 0.f : C.V * 0.036f; }
	}
	return Best;
}
