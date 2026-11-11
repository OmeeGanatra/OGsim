#include "HiggsTraffic.h"
#include "HiggsRoad.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Pawn.h"
#include "HiggsCar.h"

namespace
{
	constexpr float M = 100.f;
	constexpr float Kmh = 100.f / 3.6f;   // km/h -> cm/s
}

const TArray<FHiggsTrafficType>& AHiggsTraffic::Types()
{
	auto C = [](float R, float G, float B) { return FLinearColor(R, G, B); };
	static const TArray<FHiggsTrafficType> T = {
		{TEXT("Hatchback"), {3.8f, 1.7f, 1.5f}, {62, 92}, 0.30f, false, {C(.85f, .85f, .86f), C(.6f, .05f, .04f), C(.25f, .27f, .3f), C(.05f, .08f, .25f)}},
		{TEXT("Sedan"), {4.45f, 1.75f, 1.48f}, {70, 100}, 0.15f, false, {C(.9f, .9f, .9f), C(.02f, .02f, .02f), C(.45f, .45f, .47f), C(.35f, .3f, .22f)}},
		{TEXT("SUV"), {4.6f, 1.85f, 1.8f}, {75, 108}, 0.17f, false, {C(.92f, .92f, .92f), C(.02f, .02f, .02f), C(.3f, .32f, .33f), C(.4f, .02f, .02f)}},
		{TEXT("Auto"), {2.7f, 1.4f, 1.75f}, {35, 48}, 0.09f, true, {C(.85f, .7f, .02f), C(.05f, .25f, .05f), C(.85f, .7f, .02f), C(.05f, .25f, .05f)}},
		{TEXT("Taxi"), {3.7f, 1.6f, 1.6f}, {50, 75}, 0.06f, false, {C(.85f, .7f, .02f), C(.85f, .7f, .02f), C(.02f, .02f, .02f), C(.85f, .7f, .02f)}},
		{TEXT("Truck"), {7.6f, 2.45f, 3.4f}, {44, 62}, 0.10f, true, {C(.8f, .3f, .02f), C(.05f, .3f, .6f), C(.7f, .1f, .1f), C(.9f, .75f, .1f)}},
		{TEXT("Bus"), {11.0f, 2.6f, 3.2f}, {50, 66}, 0.06f, true, {C(.65f, .05f, .03f), C(.65f, .05f, .03f), C(.9f, .9f, .85f), C(.1f, .35f, .6f)}},
		{TEXT("Bike"), {2.0f, 0.75f, 1.35f}, {55, 85}, 0.07f, false, {C(.03f, .03f, .03f), C(.5f, .02f, .02f), C(.05f, .05f, .3f), C(.6f, .6f, .62f)}},
	};
	return T;
}

AHiggsTraffic::AHiggsTraffic()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Tags.Add(TEXT("Traffic"));
}

float AHiggsTraffic::Wrap(float D) const
{
	const float L = Road->Length();
	return FMath::Fmod(FMath::Fmod(D, L) + L, L);
}

float AHiggsTraffic::Rel(float S, float PlayerS) const
{
	const float L = Road->Length();
	return Wrap(S - PlayerS + L * 0.5f) - L * 0.5f;
}

void AHiggsTraffic::Init(AHiggsRoad* InRoad, int32 PerDirection)
{
	Road = InRoad;
	Rng.Initialize(1307);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Higgs/Materials/M_TrafficPaint.M_TrafficPaint"));
	if (!Paint) Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	const int32 N = PerDirection * 2;
	Cars.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		FHiggsTrafficCar& C = Cars[i];
		// Weighted type pick.
		float X = Rng.FRand(), Acc = 0;
		for (int32 t = 0; t < Types().Num(); ++t) { Acc += Types()[t].Weight; if (X <= Acc) { C.Type = t; break; } }
		const FHiggsTrafficType& T = Types()[C.Type];

		// A real model if one has been imported for this type, else a sized box.
		UStaticMesh* Model = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Higgs/Traffic/SM_%s.SM_%s"), *T.Name.ToString(), *T.Name.ToString()));
		auto* Mc = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Traffic_%03d"), i));
		Mc->SetStaticMesh(Model ? Model : Cube);
		Mc->SetMobility(EComponentMobility::Movable);
		Mc->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Mc->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Mc->SetSimulatePhysics(false);
		Mc->SetupAttachment(RootComponent);
		Mc->RegisterComponent();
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
		if (T.bSlow) C.Lane = C.Lane < 3 ? 2 : 5;
	}
	// Initial spread over the whole loop so the world is busy from the first frame.
	for (FHiggsTrafficCar& C : Cars)
	{
		C.S = Rng.FRandRange(0, Road->Length());
		C.Lateral = HiggsLanes::Offset(C.Lane);
		C.V0 = Rng.FRandRange(Types()[C.Type].Kmh.X, Types()[C.Type].Kmh.Y) * Kmh;
		C.V = C.V0;
		Place(C);
	}
}

void AHiggsTraffic::Place(FHiggsTrafficCar& C)
{
	const FHiggsTrafficType& T = Types()[C.Type];
	FTransform X = Road->At(C.S, C.Lateral, HiggsLanes::Forward(C.Lane));
	// Lean into lane changes a touch, sit on the deck.
	const float Target = HiggsLanes::Offset(C.Lane);
	const float Yaw = FMath::Clamp((Target - C.Lateral) * 2.f, -6.f, 6.f) * (HiggsLanes::Forward(C.Lane) ? 1.f : -1.f);
	X.SetRotation(X.GetRotation() * FQuat(FRotator(0, Yaw, 0)));
	X.AddToTranslation(FVector(0, 0, T.Size.Z * 0.5f * M + 2.f));
	X.SetScale3D(C.Mesh->GetRelativeScale3D());
	C.Mesh->SetWorldTransform(X, false, nullptr, ETeleportType::None);
}

void AHiggsTraffic::Respawn(FHiggsTrafficCar& C, float PlayerS, bool bFar)
{
	// Re-enter ahead of the player (same-direction traffic is overtaken; oncoming traffic drives toward the player).
	const bool bFwd = HiggsLanes::Forward(C.Lane);
	for (int32 Try = 0; Try < 8; ++Try)
	{
		const float Ahead = bFar ? Rng.FRandRange(900, 1500) * M : Rng.FRandRange(250, 1500) * M;
		const float S = Wrap(PlayerS + Ahead);
		bool bFree = true;
		for (const FHiggsTrafficCar& O : Cars)
			if (&O != &C && O.Lane == C.Lane && FMath::Abs(Rel(O.S, S)) < 30 * M) { bFree = false; break; }
		if (!bFree) continue;
		C.S = S;
		C.Lateral = HiggsLanes::Offset(C.Lane);
		C.V0 = Rng.FRandRange(Types()[C.Type].Kmh.X, Types()[C.Type].Kmh.Y) * Kmh;
		C.V = C.V0;
		C.bNearMissed = false;
		C.PrevAhead = 0.f;
		return;
	}
	(void)bFwd;
}

void AHiggsTraffic::ClearAround(float PlayerS, float R)
{
	for (FHiggsTrafficCar& C : Cars)
		if (FMath::Abs(Rel(C.S, PlayerS)) < R) { Respawn(C, PlayerS, true); Place(C); }
}

void AHiggsTraffic::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Road || Cars.Num() == 0) return;
	Dt = FMath::Min(Dt, 0.05f);
	Time += Dt;

	APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	const FVector PL = P ? P->GetActorLocation() : FVector::ZeroVector;
	const float PS = P ? Road->DistanceOf(PL) : 0.f;
	const FTransform PRoad = Road->At(PS, 0);
	const float PLat = FVector::DotProduct(PL - PRoad.GetLocation(), PRoad.GetRotation().GetRightVector()) / M;
	AHiggsCar* PCar = Cast<AHiggsCar>(P);
	const float PFwdSpeed = PCar ? FVector::DotProduct(PCar->WorldVel(), PRoad.GetRotation().GetForwardVector()) : 0.f;
	int32 PLane = -1;
	for (int32 l = 0; l < 6; ++l) if (FMath::Abs(PLat - HiggsLanes::Offset(l)) < HiggsLanes::LaneWidth * 0.6f) PLane = l;

	// Lanes ordered by progress in their own travel direction.
	TArray<int32> ByLane[6];
	auto Prog = [&](const FHiggsTrafficCar& C) { return HiggsLanes::Forward(C.Lane) ? Rel(C.S, PS) : -Rel(C.S, PS); };
	for (int32 i = 0; i < Cars.Num(); ++i) if (!Cars[i].bWreck) ByLane[Cars[i].Lane].Add(i);
	for (TArray<int32>& L : ByLane) L.Sort([&](int32 A, int32 B) { return Prog(Cars[A]) < Prog(Cars[B]); });

	auto GapAhead = [&](int32 Lane, float MyProg, int32 Self, float& LeaderV)
	{
		float Best = 1e9f; LeaderV = 0;
		for (int32 j : ByLane[Lane])
		{
			if (j == Self) continue;
			const float D = Prog(Cars[j]) - MyProg;
			if (D > 0 && D < Best) { Best = D; LeaderV = Cars[j].V; }
		}
		if (PLane == Lane)   // the player is an obstacle too
		{
			const float D = -MyProg;   // the player sits at progress 0
			const float PV = HiggsLanes::Forward(Lane) ? PFwdSpeed : -PFwdSpeed;
			if (D > 0 && D < Best) { Best = D; LeaderV = FMath::Max(0.f, PV); }
		}
		return Best;
	};
	auto GapBehind = [&](int32 Lane, float MyProg)
	{
		float Best = 1e9f;
		for (int32 j : ByLane[Lane]) { const float D = MyProg - Prog(Cars[j]); if (D > 0 && D < Best) Best = D; }
		return Best;
	};

	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		FHiggsTrafficCar& C = Cars[i];
		const FHiggsTrafficType& T = Types()[C.Type];
		const float MyProg = Prog(C);
		if (C.bWreck)
		{
			// Leave the wreck to the physics engine; recycle it once the player has left it behind.
			const float Age = Time - C.WreckTime;
			if ((Age > 6.f && FMath::Abs(Rel(Road->DistanceOf(C.Mesh->GetComponentLocation()), PS)) > 250 * M) || Age > 25.f)
			{
				C.Mesh->SetSimulatePhysics(false);
				C.bWreck = false;
				Respawn(C, PS, true); Place(C);
			}
			continue;
		}

		// Recycle cars far behind or far ahead of the player (measured along the loop, so it also works for oncoming lanes).
		const float R = Rel(C.S, PS);
		if (R < -700 * M || R > 1800 * M) { Respawn(C, PS, true); Place(C); continue; }

		// IDM car following (cm, cm/s). Indian traffic: short headways.
		float LeaderV;
		const float Gap = GapAhead(C.Lane, MyProg, i, LeaderV) - (T.Size.X * M);
		const float A = 160.f, B = 350.f, S0 = 300.f, Th = 1.1f;
		const float SStar = S0 + FMath::Max(0.f, C.V * Th + C.V * (C.V - LeaderV) / (2.f * FMath::Sqrt(A * B)));
		const float Acc = A * (1.f - FMath::Pow(C.V / FMath::Max(C.V0, 1.f), 4.f) - FMath::Square(SStar / FMath::Max(Gap, 50.f)));
		C.V = FMath::Clamp(C.V + FMath::Max(Acc, -900.f) * Dt, 0.f, C.V0 * 1.1f);
		C.S = Wrap(C.S + (HiggsLanes::Forward(C.Lane) ? C.V : -C.V) * Dt);

		// Lane changes: overtake when held up, slow vehicles drift back to the outer lane.
		if (Time > C.NextThink)
		{
			C.NextThink = Time + Rng.FRandRange(1.5f, 4.f);
			const int32 K = C.Lane % 3, Base = C.Lane - K;
			int32 Want = -1;
			if (C.V < C.V0 * 0.85f && Gap < 60 * M) Want = K > 0 ? C.Lane - 1 : -1;            // move toward the fast lane
			if (Want < 0 && T.bSlow && K < 2) Want = C.Lane + 1;                                 // keep left
			if (Want < 0 && !T.bSlow && K < 2 && Rng.FRand() < 0.15f) Want = C.Lane + 1;
			if (Want >= Base && Want < Base + 3 && FMath::Abs(C.Lateral - HiggsLanes::Offset(C.Lane)) < 0.3f)
			{
				float LV;
				const bool bClear = GapAhead(Want, MyProg, i, LV) > 35 * M && GapBehind(Want, MyProg) > 25 * M
					&& !(PLane == Want && FMath::Abs(MyProg) < 30 * M);
				if (bClear) { ByLane[C.Lane].Remove(i); C.Lane = Want; ByLane[Want].Add(i); }
			}
		}
		C.Lateral = FMath::FInterpConstantTo(C.Lateral, HiggsLanes::Offset(C.Lane), Dt, 1.4f);

		// Near miss: the player passes a same-direction car close alongside at speed.
		if (P && HiggsLanes::Forward(C.Lane))
		{
			const float Ahead = MyProg;   // + = car ahead of the player
			if (C.PrevAhead > 0 && Ahead <= 0 && !C.bNearMissed && FMath::Abs(Ahead) < 15 * M)
			{
				const float Clear = FMath::Abs(PLat - C.Lateral) - (T.Size.Y * 0.5f + 1.0f);
				const float RelKmh = (PFwdSpeed - C.V) / Kmh;
				if (Clear < 1.1f && Clear > -0.6f && RelKmh > 25.f)
				{
					C.bNearMissed = true;
					OnNearMiss.Broadcast(FMath::Max(Clear, 0.f), RelKmh, T.Name);
				}
			}
			if (Ahead > 40 * M) C.bNearMissed = false;
			C.PrevAhead = Ahead;
		}
		Place(C);

		// Touching the player: exchange momentum with the car's driving model (real masses), then hand this vehicle to the
		// physics engine as a wreck so it tumbles away instead of standing there like a wall.
		if (PCar)
		{
			const float Fwd = HiggsLanes::Forward(C.Lane) ? C.V : -C.V;
			const float Closing = FMath::Abs(PFwdSpeed - Fwd);
			const float HalfL = (T.Size.X * 0.5f + 2.45f) * M + Closing * Dt + 10.f;
			const float HalfW = T.Size.Y * 0.5f + 0.95f;
			if (FMath::Abs(Rel(C.S, PS)) < HalfL && FMath::Abs(C.Lateral - PLat) < HalfW)
			{
				C.bWreck = true; C.WreckTime = Time;
				const FVector Dir = Road->At(C.S, 0).GetRotation().GetForwardVector();
				const float Mass = T.Size.X * T.Size.Y * T.Size.Z * 110.f;
				const FVector After = PCar->Impact(Mass, Dir * Fwd, C.Mesh->GetComponentLocation(), this);
				C.Mesh->SetSimulatePhysics(true);
				C.Mesh->SetMassOverrideInKg(NAME_None, Mass, true);
				C.Mesh->SetAngularDamping(0.5f);
				const float Light = FMath::Clamp(1200.f / Mass, 0.12f, 1.f);   // a hatchback spins away, a bus barely notices
				C.Mesh->SetPhysicsLinearVelocity(After + FVector(0, 0, 40.f * Light));
				C.Mesh->SetPhysicsAngularVelocityInDegrees(FVector(Rng.FRandRange(-12, 12), Rng.FRandRange(-8, 8), (C.Lateral > PLat ? 1.f : -1.f) * Rng.FRandRange(40, 140)) * Light);
			}
		}
	}
}
