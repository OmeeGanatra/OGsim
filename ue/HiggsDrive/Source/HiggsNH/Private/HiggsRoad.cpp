#include "HiggsRoad.h"
#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Components/BoxComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace
{
	constexpr float M = 100.f; // metres -> cm

	// The loop (metres). X = north, Y = east, Z = deck height. ~19 km: a 6 km city flyover up the east side with gentle
	// S-bends, a wide sweep out to sea, the sea link back down the west side (Y < -1300 is sea), a wide sweep home.
	const FVector Route[] = {
		{-2000, 400, 14},  {-1000, 480, 14},  {0, 380, 15},      {1000, 470, 16},   {2000, 360, 15},   {3000, 450, 16},   {4000, 380, 17},
		{4900, 150, 18},   {5450, -500, 20},  {5550, -1300, 22}, {5150, -1950, 24},
		{4200, -2250, 26}, {3200, -2180, 27}, {2200, -2280, 27}, {1200, -2190, 26}, {200, -2270, 25},  {-800, -2200, 23}, {-1800, -2260, 20},
		{-2750, -1950, 16}, {-3150, -1300, 12}, {-3050, -500, 11}, {-2650, 100, 13},
	};
	constexpr float CoastY = -1300.f;
	const FBox2D Land(FVector2D(-4300, CoastY + 40), FVector2D(6900, 4200));

	template <typename T>
	T* Load(const TCHAR* Path) { return LoadObject<T>(nullptr, Path); }
}

AHiggsRoad::AHiggsRoad()
{
	PrimaryActorTick.bCanEverTick = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	RootComponent = Spline;
	Spline->SetClosedLoop(true, false);
	Spline->ClearSplinePoints(false);
	for (const FVector& P : Route) Spline->AddSplinePoint(P * M, ESplineCoordinateSpace::Local, false);
	for (int32 i = 0; i < Spline->GetNumberOfSplinePoints(); ++i) Spline->SetSplinePointType(i, ESplinePointType::Curve, false);
	Spline->UpdateSpline();
}

float AHiggsRoad::Length() const { return Spline->GetSplineLength(); }

FTransform AHiggsRoad::At(float D, float LateralM, bool bFaceForward) const
{
	const float L = Length();
	D = FMath::Fmod(FMath::Fmod(D, L) + L, L);
	const FVector P = Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World);
	FVector Fwd = Spline->GetDirectionAtDistanceAlongSpline(D, ESplineCoordinateSpace::World);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal();
	if (!bFaceForward) Fwd = -Fwd;
	return FTransform(FRotationMatrix::MakeFromXZ(Fwd, FVector::UpVector).Rotator(), P + Right * LateralM * M);
}

float AHiggsRoad::DistanceOf(const FVector& W) const
{
	const float Key = Spline->FindInputKeyClosestToWorldLocation(W);
	return Spline->GetDistanceAlongSplineAtSplineInputKey(Key);
}

bool AHiggsRoad::IsOverSea(float D) const { return D > SeaSpan.X && D < SeaSpan.Y; }

void AHiggsRoad::NearestLamps(const FVector& P, int32 Count, TArray<FTransform>& Out) const
{
	Out.Reset();
	TArray<TPair<float, int32>> Ds;
	Ds.Reserve(Lamps.Num());
	for (int32 i = 0; i < Lamps.Num(); ++i) Ds.Emplace(FVector::DistSquared(Lamps[i].GetLocation(), P), i);
	const int32 N = FMath::Min(Count, Ds.Num());
	Ds.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
	for (int32 i = 0; i < N; ++i) Out.Add(Lamps[Ds[i].Value]);
}

void AHiggsRoad::OnConstruction(const FTransform& T)
{
	Super::OnConstruction(T);
	if (!bBuilt) Build();
}

UHierarchicalInstancedStaticMeshComponent* AHiggsRoad::NewHism(const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat)
{
	auto* H = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, Name);
	H->SetStaticMesh(Mesh);
	if (Mat) for (int32 i = 0; i < Mesh->GetStaticMaterials().Num(); ++i) H->SetMaterial(i, Mat);
	H->SetupAttachment(RootComponent);
	H->SetMobility(EComponentMobility::Static);
	H->RegisterComponent();
	Built.Add(H);
	return H;
}

void AHiggsRoad::Build()
{
	bBuilt = true;
	DeckMesh = Load<UStaticMesh>(TEXT("/Game/Higgs/RoadKit/SM_Road_Elevated_3x3_20m.SM_Road_Elevated_3x3_20m"));
	PierMesh = Load<UStaticMesh>(TEXT("/Game/Higgs/RoadKit/SM_Pier_Hammerhead_12m.SM_Pier_Hammerhead_12m"));
	LightMesh = Load<UStaticMesh>(TEXT("/Game/Higgs/RoadKit/SM_Light_Median_12m.SM_Light_Median_12m"));
	GantryMesh = Load<UStaticMesh>(TEXT("/Game/Higgs/RoadKit/SM_Gantry_Sign.SM_Gantry_Sign"));
	CubeMesh = Load<UStaticMesh>(TEXT("/Engine/BasicShapes/Cube.Cube"));
	CylMesh = Load<UStaticMesh>(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	PlaneMesh = Load<UStaticMesh>(TEXT("/Engine/BasicShapes/Plane.Plane"));

	// Sea-link span: the stretch of the loop that runs over the water.
	const float L = Length();
	SeaSpan = FVector2D(L, 0);
	for (float D = 0; D < L; D += 10 * M)
		if (Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).Y < CoastY * M)
			SeaSpan = FVector2D(FMath::Min(SeaSpan.X, D), FMath::Max(SeaSpan.Y, D));

	BuildDeck();
	BuildCollision();
	BuildFurniture();
	BuildSeaLink();
	BuildCity();
}

void AHiggsRoad::BuildDeck()
{
	if (!DeckMesh) return;
	UMaterialInterface* Road = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Road.M_Road"));
	const float L = Length();
	const int32 N = FMath::Max(1, FMath::RoundToInt(L / (20 * M)));
	const float Seg = L / N;
	for (int32 i = 0; i < N; ++i)
	{
		const float D0 = i * Seg, D1 = (i + 1) * Seg;
		auto* S = NewObject<USplineMeshComponent>(this, *FString::Printf(TEXT("Deck_%04d"), i));
		S->SetStaticMesh(DeckMesh);
		if (Road) S->SetMaterial(0, Road);
		S->SetMobility(EComponentMobility::Static);
		S->SetForwardAxis(ESplineMeshAxis::X, false);
		const FVector P0 = Spline->GetLocationAtDistanceAlongSpline(D0, ESplineCoordinateSpace::Local);
		const FVector P1 = Spline->GetLocationAtDistanceAlongSpline(FMath::Min(D1, L - 0.01f), ESplineCoordinateSpace::Local);
		const FVector T0 = Spline->GetDirectionAtDistanceAlongSpline(D0, ESplineCoordinateSpace::Local) * Seg;
		const FVector T1 = Spline->GetDirectionAtDistanceAlongSpline(FMath::Min(D1, L - 0.01f), ESplineCoordinateSpace::Local) * Seg;
		S->SetStartAndEnd(P0, T0, i == N - 1 ? Spline->GetLocationAtDistanceAlongSpline(0, ESplineCoordinateSpace::Local) : P1, T1, false);
		S->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // driving surface is the procedural collision strip
		S->SetupAttachment(RootComponent);
		S->RegisterComponent();
		Built.Add(S);
	}
}

void AHiggsRoad::BuildCollision()
{
	// Invisible drivable collision as oriented boxes along each 20 m chord of the loop: the deck slab plus both parapets and
	// the median wall (0.9 m). Boxes need no runtime cooking (a long triangle mesh had one-sided contact problems, and
	// thousands of convex hulls took too long to cook).
	constexpr float Half = 13.35f, Parapet = 0.45f, Med = 0.3f, Wall = 0.9f, Seg = 20.f, Overlap = 0.6f, Thick = 1.0f;
	struct FBand { float L0, L1, Z0, Z1; };
	const FBand Bands[] = {
		{-(Half - Parapet), Half - Parapet, -Thick, 0.f},
		{-Half, -(Half - Parapet), -Thick, Wall},
		{Half - Parapet, Half, -Thick, Wall},
		{-Med, Med, -Thick, Wall},
	};
	// Barriers are slick: a glancing hit at speed scrapes along the wall instead of stopping the car dead.
	UPhysicalMaterial* Slick = NewObject<UPhysicalMaterial>(this);
	Slick->Friction = 0.1f; Slick->StaticFriction = 0.1f; Slick->Restitution = 0.05f;
	Slick->bOverrideFrictionCombineMode = true; Slick->FrictionCombineMode = EFrictionCombineMode::Min;
	const float L = Length();
	const int32 N = FMath::CeilToInt(L / (Seg * M));
	int32 Count = 0;
	for (int32 i = 0; i < N; ++i)
	{
		const FVector P0 = Spline->GetLocationAtDistanceAlongSpline(L * i / N, ESplineCoordinateSpace::Local);
		const FVector P1 = Spline->GetLocationAtDistanceAlongSpline(FMath::Fmod(L * (i + 1) / N, L), ESplineCoordinateSpace::Local);
		const FVector F = (P1 - P0).GetSafeNormal();
		const FVector R = FVector::CrossProduct(FVector::UpVector, F).GetSafeNormal();
		const FVector U = FVector::CrossProduct(F, R).GetSafeNormal();
		const FQuat Q = FRotationMatrix::MakeFromXY(F, R).ToQuat();
		const float HalfLen = (P1 - P0).Size() * 0.5f + Overlap * M;
		for (const FBand& B : Bands)
		{
			auto* Box = NewObject<UBoxComponent>(this);
			const FVector Centre = (P0 + P1) * 0.5f + R * (B.L0 + B.L1) * 0.5f * M + U * (B.Z0 + B.Z1) * 0.5f * M;
			Box->SetBoxExtent(FVector(HalfLen, (B.L1 - B.L0) * 0.5f * M, (B.Z1 - B.Z0) * 0.5f * M), false);
			Box->SetRelativeLocationAndRotation(Centre, Q);
			Box->SetCollisionProfileName(TEXT("BlockAll"));
			if (&B != &Bands[0]) Box->SetPhysMaterialOverride(Slick);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetMobility(EComponentMobility::Static);
			Box->SetHiddenInGame(true);
			Box->SetupAttachment(RootComponent);
			Box->RegisterComponent();
			Built.Add(Box);
			++Count;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("HIGGS ROADCOL boxes=%d"), Count);
}

void AHiggsRoad::BuildFurniture()
{
	const float L = Length();
	auto Frame = [&](float D, float Lat = 0.f) { return At(D, Lat); };

	if (PierMesh)
	{
		UHierarchicalInstancedStaticMeshComponent* Piers = NewHism(TEXT("Piers"), PierMesh);
		for (float D = 15 * M; D < L; D += 32 * M)
		{
			FTransform T = Frame(D);
			const float DeckZ = T.GetLocation().Z / M;
			T.SetScale3D(FVector(1, 1, FMath::Max(0.6f, DeckZ / 12.f)));
			Piers->AddInstance(T, true);
		}
	}
	if (LightMesh)
	{
		UHierarchicalInstancedStaticMeshComponent* Poles = NewHism(TEXT("MedianLights"), LightMesh);
		Poles->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // the auto convex hull of a T-pole juts over the fast lanes
		if (UMaterialInterface* Lamp = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Lamp.M_Lamp"))) Poles->SetMaterial(1, Lamp);
		for (float D = 0; D < L; D += 36 * M)
		{
			const FTransform T = Frame(D);
			Poles->AddInstance(T, true);
			for (float Side : {-2.75f, 2.75f})
			{
				FTransform Head = Frame(D, Side);
				Head.AddToTranslation(FVector(0, 0, 12.3f * M));
				Lamps.Add(Head);
			}
		}
	}
	if (GantryMesh)
	{
		UHierarchicalInstancedStaticMeshComponent* G = NewHism(TEXT("Gantries"), GantryMesh);
		G->SetCollisionEnabled(ECollisionEnabled::NoCollision);       // its convex hull is a 7 m wall across the road; posts stand behind the parapets
		if (UMaterialInterface* Sign = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Sign.M_Sign"))) G->SetMaterial(1, Sign);
		for (float D = 600 * M; D < L; D += 1400 * M) G->AddInstance(Frame(D), true);
	}
}

void AHiggsRoad::BuildSeaLink()
{
	if (!CubeMesh || !CylMesh || SeaSpan.Y <= SeaSpan.X) return;
	UMaterialInterface* Concrete = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_PylonConcrete.M_PylonConcrete"));
	UMaterialInterface* Cable = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Cable.M_Cable"));
	UHierarchicalInstancedStaticMeshComponent* Legs = NewHism(TEXT("PylonLegs"), CubeMesh, Concrete);
	UHierarchicalInstancedStaticMeshComponent* Cables = NewHism(TEXT("Cables"), CylMesh, Cable);
	Cables->SetCastShadow(false);
	Cables->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	const float Span = SeaSpan.Y - SeaSpan.X;
	for (float F : {0.34f, 0.66f})
	{
		const float D = SeaSpan.X + Span * F;
		const FTransform T = At(D, 0);
		const float Deck = T.GetLocation().Z;
		const float H = 115 * M;   // tower height above the sea
		// Inverted-Y style tower: two legs outside the parapets meeting above the deck, plus a single mast.
		for (float Side : {-1.f, 1.f})
		{
			const FVector Foot = At(D, Side * 17.f).GetLocation() * FVector(1, 1, 0);
			const FVector Knee = At(D, Side * 3.f).GetLocation() * FVector(1, 1, 0) + FVector(0, 0, Deck + 38 * M);
			const FVector Mid = (Foot + Knee) / 2, Dir = (Knee - Foot);
			FTransform Leg(FRotationMatrix::MakeFromZX(Dir.GetSafeNormal(), T.GetRotation().GetForwardVector()).Rotator(), Mid, FVector(5.f, 3.5f, Dir.Size() / M));
			Legs->AddInstance(Leg, true);
		}
		const FVector MastBase = At(D, 0).GetLocation() * FVector(1, 1, 0) + FVector(0, 0, Deck + 36 * M);
		const float MastLen = H - (Deck + 36 * M);
		Legs->AddInstance(FTransform(T.GetRotation(), MastBase + FVector(0, 0, MastLen / 2), FVector(3.5f, 4.5f, MastLen / M)), true);

		// Fan of stays from the mast to both deck edges, fore and aft.
		for (int32 k = 1; k <= 14; ++k)
			for (float Dir : {-1.f, 1.f})
				for (float Side : {-1.f, 1.f})
				{
					const FVector Top = MastBase + FVector(0, 0, MastLen * (0.45f + 0.04f * k));
					const FVector Anchor = At(D + Dir * k * 15 * M, Side * 13.2f).GetLocation() + FVector(0, 0, 1.2f * M);
					const FVector V = Anchor - Top;
					Cables->AddInstance(FTransform(FRotationMatrix::MakeFromZ(V.GetSafeNormal()).Rotator(), (Top + Anchor) / 2, FVector(0.22f, 0.22f, V.Size() / M)), true);
				}
	}
}

void AHiggsRoad::BuildCity()
{
	if (!CubeMesh || !PlaneMesh) return;
	FRandomStream R(8221);

	// Sea and land.
	auto* Sea = NewObject<UStaticMeshComponent>(this, TEXT("Sea"));
	Sea->SetStaticMesh(PlaneMesh);
	if (UMaterialInterface* W = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Water.M_Water"))) Sea->SetMaterial(0, W);
	Sea->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(1000 * M, 0, -0.3f * M), FVector(40000, 40000, 1)));   // 40 km (the plane is 1 m)
	Sea->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Sea->SetupAttachment(RootComponent);
	Sea->RegisterComponent();
	Built.Add(Sea);

	auto* Ground = NewObject<UStaticMeshComponent>(this, TEXT("Land"));
	Ground->SetStaticMesh(PlaneMesh);
	if (UMaterialInterface* G = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Ground.M_Ground"))) Ground->SetMaterial(0, G);
	const FVector2D C = Land.GetCenter(), E = Land.GetSize();
	Ground->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(C.X * M, C.Y * M, 0.2f * M), FVector(E.X, E.Y, 1)));
	Ground->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Ground->SetupAttachment(RootComponent);
	Ground->RegisterComponent();
	Built.Add(Ground);

	UMaterialInterface* BMat = Load<UMaterialInterface>(TEXT("/Game/Higgs/Materials/M_Building.M_Building"));
	UHierarchicalInstancedStaticMeshComponent* B = NewHism(TEXT("Buildings"), CubeMesh, BMat);
	B->SetCastShadow(true);
	B->NumCustomDataFloats = 1;   // per-building random seed for the window pattern

	// Keep-out test against the road: sample the loop once.
	TArray<FVector2D> Samples;
	for (float D = 0; D < Length(); D += 20 * M) Samples.Add(FVector2D(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)) / M);
	auto ClearOfRoad = [&](const FVector2D& P, float Radius)
	{
		for (const FVector2D& S : Samples) if (FVector2D::DistSquared(S, P) < Radius * Radius) return false;
		return true;
	};
	auto Place = [&](const FVector2D& P, float W, float Dp, float H, float Yaw)
	{
		if (!Land.IsInside(P) || P.Y < CoastY + 60 || !ClearOfRoad(P, FMath::Max(W, Dp) * 0.75f + 24.f)) return;
		const int32 I = B->AddInstance(FTransform(FRotator(0, Yaw, 0), FVector(P.X, P.Y, H / 2) * M, FVector(W, Dp, H)), true);
		B->SetCustomDataValue(I, 0, R.FRand(), false);
	};

	// Street-front blocks along the loop, then a deeper skyline grid.
	for (float D = 0; D < Length(); D += 28 * M)
	{
		const FTransform T = At(D, 0);
		const FVector2D P(T.GetLocation() / M), Fw(T.GetRotation().GetForwardVector()), Rt(-Fw.Y, Fw.X);
		const float Yaw = T.Rotator().Yaw;
		for (float Side : {-1.f, 1.f})
			for (int32 Row = 0; Row < 3; ++Row)
			{
				const float Off = 42.f + Row * 48.f + R.FRandRange(0, 14);
				const bool bTower = R.FRand() < 0.12f + Row * 0.06f;
				const float H = bTower ? R.FRandRange(90, 230) : R.FRandRange(14, 55);
				Place(P + Rt * Side * Off + Fw * R.FRandRange(-8, 8), R.FRandRange(16, 34), R.FRandRange(16, 30), H, Yaw + R.FRandRange(-4, 4));
			}
	}
	for (float X = Land.Min.X + 100; X < Land.Max.X; X += 75)
		for (float Y = Land.Min.Y + 80; Y < Land.Max.Y; Y += 75)
		{
			if (R.FRand() < 0.25f) continue;
			const float Dist = FVector2D(X - 1000, Y - 0).Size();   // denser, taller core near the middle of the city side
			const float Tall = FMath::Clamp(1.f - Dist / 4500.f, 0.f, 1.f);
			const float H = R.FRand() < 0.08f + 0.25f * Tall ? R.FRandRange(80, 260) : R.FRandRange(10, 45);
			Place(FVector2D(X + R.FRandRange(-18, 18), Y + R.FRandRange(-18, 18)), R.FRandRange(18, 40), R.FRandRange(18, 36), H, R.FRandRange(-10, 10));
		}
}
