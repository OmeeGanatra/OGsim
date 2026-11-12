#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OgTraffic.generated.h"

class AOgRoad;
class AOgCar;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

/** One kind of Indian road user. Sizes in metres, speeds in km/h, acceleration in m/s2. */
struct FOgTrafficType
{
	FName Name;
	FVector Size;          // length, width, height
	FVector2D Kmh;         // cruising speed range
	float Weight;          // spawn share
	bool bSlow;            // keeps to the outer (left) lane
	float Accel;           // how briskly it pulls away
	FLinearColor Colors[4];
	FVector2D Lamp;        // tail lamps: half their spacing, and their height above the road (m)
};

struct FOgTrafficCar
{
	int32 Type = 0;
	int32 Lane = 0;        // see OgLanes. During a lane change this is already the lane being entered.
	int32 FromLane = -1;   // the lane being left, until the car is clear of it
	int32 WantLane = -1;   // signalling for this lane
	float Lateral = 0.f;   // current lateral offset (m)
	float LatFrom = 0.f, LatVel = 0.f;
	float S = 0.f;         // distance along the loop (cm)
	float V = 0.f;         // speed (cm/s), always >= 0, direction from the lane
	float V0 = 0.f;        // desired speed (cm/s)
	float Acc = 0.f;       // cm/s2, for brake lights and body pitch
	float Headway = 1.1f;  // this driver's following time (s)
	float NextThink = 0.f;
	float Signal = 0.f;    // seconds of indicator left before the move starts
	float LcT = -1.f, LcDur = 2.4f;   // lane-change progress 0..1 (< 0: none) and how long this driver takes
	float PrevAhead = 0.f; // player-relative longitudinal position last frame (cm), for pass detection
	float Pitch = 0.f, Roll = 0.f, Bob = 0.f;
	float HoldProg = 0.f, HoldV = 0.f;   // "hang back" target, see AOgTraffic::Tick
	float WreckTime = 0.f, LastHit = -10.f;
	uint8 LaneMask = 0;    // lanes on its own carriageway that it currently blocks (bit 0 = fast lane)
	bool bPassed = false;
	bool bWreck = false;   // hit: now a free physics body until recycled
	bool bActive = true;   // false = parked out of the world (lower traffic density)
	bool bWaiting = false; // no free slot to re-enter yet: off the road until there is one
	bool bHold = false, bBrake = false;
	UStaticMeshComponent* Mesh = nullptr;
};

/** The player has just gone past a vehicle travelling the same way. */
struct FOgPass
{
	float ClearM = 0.f;    // gap between the two bodies, side to side
	float RelKmh = 0.f;    // how much faster the player was
	FName Type;
	float Side = 0.f;      // -1 = it was on the player's left, +1 = on the right
	bool bNear = false;    // close enough to score as a near miss
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOgPassEvent, const FOgPass&);

/**
 * Traffic on the loop, left-hand Indian rules. Each vehicle follows the one ahead (Intelligent Driver Model), signals
 * and then eases across into another lane, brakes for wrecks and for the player, and is knocked into a free physics
 * body when hit. Two rules exist for the player's sake: nobody starts a lane change while the player is closing fast
 * from behind, and vehicles never line up across all three lanes: the rear one hangs back so there is always a lane
 * to go through, with room to switch into it.
 */
UCLASS()
class OGSIM_API AOgTraffic : public AActor
{
	GENERATED_BODY()

public:
	AOgTraffic();
	void Init(AOgRoad* InRoad, int32 PerDirection);
	virtual void Tick(float Dt) override;
	/** Clear the area around the player after a reset so the run doesn't restart inside a truck. */
	void ClearAround(float PlayerS, float RadiusCm);
	/** While set, traffic and wrecks pass through the player (crash recovery). */
	void SetGhost(bool bOn) { bGhost = bOn || bGhostFlag; }
	/** 0 light, 1 medium, 2 heavy. */
	void SetDensity(int32 Level);
	/** Spread the traffic out afresh around a point on the loop (new spawn point, new run). */
	void Populate(float PlayerS);
	/** Length of clear road (m) the open lane is currently guaranteed between groups of vehicles. */
	float GapWindowM() const { return Window / 100.f; }
	/** Widest stretch (m) found this frame where all three lanes were blocked together; 0 when there is none. */
	float WorstWallM() const { return WorstWall / 100.f; }

	/** Clear road (m) ahead of a point for a body HalfW wide at lateral LatM, and the speed (km/h) of whatever ends it. Wrecks count. */
	float FreeAhead(float PlayerS, float LatM, float HalfW, float RangeM, float& OutKmh) const;

	FOgPassEvent OnPass;
	static const TArray<FOgTrafficType>& Types();

private:
	void Respawn(FOgTrafficCar& C, float PlayerS, float PlayerV);
	bool PlaceFree(FOgTrafficCar& C, float PlayerS, float S) const;
	void PickDriver(FOgTrafficCar& C);
	void Place(FOgTrafficCar& C, float Dt);
	void MakeWreck(FOgTrafficCar& C, const FVector& Vel, float SpinSide);
	void UpdateLamps();
	float Wrap(float D) const;
	float Rel(float S, float PlayerS) const;
	float Prog(const FOgTrafficCar& C, float PlayerS) const;

	UPROPERTY() TObjectPtr<AOgRoad> Road;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> BrakeLamps;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Blinkers;
	TArray<FOgTrafficCar> Cars;
	FRandomStream Rng;
	float Time = 0.f, Window = 5000.f, WorstWall = 0.f;
	int32 PerDir = 0;
	bool bGhost = false, bGhostFlag = false;
};
