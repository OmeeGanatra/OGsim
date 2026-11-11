#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HiggsTraffic.generated.h"

class AHiggsRoad;
class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

/** One kind of Indian road user. Sizes in metres, speeds in km/h. */
struct FHiggsTrafficType
{
	FName Name;
	FVector Size;          // length, width, height
	FVector2D Kmh;         // cruising speed range
	float Weight;          // spawn share
	bool bSlow;            // keeps to the outer (left) lane
	FLinearColor Colors[4];
};

struct FHiggsTrafficCar
{
	int32 Type = 0;
	int32 Lane = 0;        // see HiggsLanes
	float Lateral = 0.f;   // current lateral offset (m), eases toward the lane centre during a lane change
	float S = 0.f;         // distance along the loop (cm)
	float V = 0.f;         // speed (cm/s), always >= 0, direction from the lane
	float V0 = 0.f;        // desired speed (cm/s)
	float NextThink = 0.f;
	float PrevAhead = 0.f; // player-relative longitudinal position last frame (cm), for near-miss detection
	bool bNearMissed = false;
	bool bWreck = false;   // hit by the player: now a free physics body until recycled
	float WreckTime = 0.f;
	UStaticMeshComponent* Mesh = nullptr;
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FHiggsNearMiss, float /*ClearanceM*/, float /*RelKmh*/, FName /*Type*/);

/** Kinematic traffic on the loop: IDM car-following, simple lane changes, left-hand Indian traffic. */
UCLASS()
class HIGGSNH_API AHiggsTraffic : public AActor
{
	GENERATED_BODY()

public:
	AHiggsTraffic();
	void Init(AHiggsRoad* InRoad, int32 PerDirection);
	virtual void Tick(float Dt) override;
	/** Clear the area around the player after a reset so the run doesn't restart inside a truck. */
	void ClearAround(float PlayerS, float RadiusCm);

	FHiggsNearMiss OnNearMiss;
	static const TArray<FHiggsTrafficType>& Types();

private:
	void Respawn(FHiggsTrafficCar& C, float PlayerS, bool bFar);
	void Place(FHiggsTrafficCar& C);
	float Wrap(float D) const;
	float Rel(float S, float PlayerS) const;
	UPROPERTY() TObjectPtr<AHiggsRoad> Road;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	TArray<FHiggsTrafficCar> Cars;
	FRandomStream Rng;
	float Time = 0.f;
};
