#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OgRoad.generated.h"

class USplineComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

/** Lane geometry (metres), matching tools/roadkit.py: 3 lanes each way, median 0.6, inner shoulder 0.6. */
namespace OgLanes
{
	constexpr float LaneWidth = 3.5f;
	constexpr float InnerEdge = 0.3f + 0.6f;   // half median + inner shoulder
	constexpr int32 PerSide = 3;
	/** Signed lateral offset (m, +right of spline direction) of lane centre. Lanes 0-2 travel with the spline on the LEFT
	 *  carriageway (India drives on the left): 0 = fast lane next to the median. Lanes 3-5 run against the spline on the right. */
	inline float Offset(int32 Lane)
	{
		const int32 K = Lane % PerSide;
		const float D = InnerEdge + LaneWidth * (K + 0.5f);
		return Lane < PerSide ? -D : D;
	}
	inline bool Forward(int32 Lane) { return Lane < PerSide; }
}

/**
 * The Mumbai loop: a closed spline carrying the elevated 3+3 expressway built from the road kit (spline meshes),
 * with piers, median lights, sign gantries, sea-link pylons, the sea and a city skyline around it.
 */
UCLASS()
class OGSIM_API AOgRoad : public AActor
{
	GENERATED_BODY()

public:
	AOgRoad();
	virtual void OnConstruction(const FTransform& T) override;

	float Length() const;
	/** World transform of a point on the road: distance along the loop (cm, wraps) and lateral offset (m, +right). */
	FTransform At(float DistCm, float LateralM, bool bFaceForward = true) const;
	/** Nearest distance along the loop to a world location. */
	float DistanceOf(const FVector& World) const;
	/** Closest median-light positions to a point, for the street-light pool. */
	void NearestLamps(const FVector& P, int32 Count, TArray<FTransform>& Out) const;
	bool IsOverSea(float DistCm) const;
	/** [start, end] distance (cm) of the stretch over the water. */
	FVector2D SeaRange() const { return SeaSpan; }

	UPROPERTY(VisibleAnywhere) TObjectPtr<USplineComponent> Spline;

private:
	void Build();
	void BuildDeck();
	void BuildCollision();
	void BuildFurniture();
	void BuildSeaLink();
	void BuildCity();
	UHierarchicalInstancedStaticMeshComponent* NewHism(const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat = nullptr);

	UPROPERTY() TObjectPtr<UStaticMesh> DeckMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> PierMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> LightMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> GantryMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
	UPROPERTY() TArray<TObjectPtr<UActorComponent>> Built;
	TArray<FTransform> Lamps;
	FVector2D SeaSpan = FVector2D(0, 0);   // [start, end] distance (cm) of the sea-link stretch
	bool bBuilt = false;
};
