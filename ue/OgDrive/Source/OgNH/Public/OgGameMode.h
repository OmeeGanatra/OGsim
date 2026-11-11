#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "OgGameMode.generated.h"

class AOgRoad;
class AOgTraffic;
class AOgCar;
class USpotLightComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UMaterialParameterCollection;

/** Sky, sun/moon, fog, post and the pooled street lights. Night <-> day blends with SetNight(0..1). */
UCLASS()
class OGNH_API AOgEnvironment : public AActor
{
	GENERATED_BODY()
public:
	AOgEnvironment();
	void SetNight(float N);
	void UpdateLampPool(const TArray<FTransform>& Heads, float N);

	UPROPERTY(VisibleAnywhere) TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyAtmosphereComponent> Atmosphere;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Post;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UVolumetricCloudComponent> Clouds;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> LampPool;
	UPROPERTY() TObjectPtr<UMaterialParameterCollection> Mpc;
};

/** A floating score message ("NEAR MISS +420"). */
struct FOgPopup
{
	FString Text;
	FLinearColor Color;
	float Age = 0.f;
};

/** No Hesi rules on the Mumbai loop: score while you weave fast through traffic, any crash wipes the run. */
UCLASS()
class OGNH_API AOgGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AOgGameMode();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

	// Read by the HUD.
	AOgCar* Car() const { return PlayerCar; }
	float Score = 0.f, Best = 0.f, Multiplier = 1.f, ComboTime = 0.f, CrashBanner = 0.f, Night = 1.f;
	int32 NearMisses = 0;
	TArray<FOgPopup> Popups;
	FString LastCrashBy;

private:
	void SpawnWorld();
	void SpawnPlayer();
	void HandleCrash(AActor* Other, float ImpactKmh);
	void HandleNearMiss(float Clearance, float RelKmh, FName Type);
	void EndRun(const FString& Why);
	void ResetCarToRoad(bool bClearTraffic);
	void SaveBest() const;

	UPROPERTY() TObjectPtr<AOgRoad> Road;
	UPROPERTY() TObjectPtr<AOgTraffic> Traffic;
	UPROPERTY() TObjectPtr<AOgCar> PlayerCar;
	UPROPERTY() TObjectPtr<AOgEnvironment> Env;
	float NightTarget = 1.f;
	float ShotClock = 0.f;
	int32 ShotIndex = 0;
	bool bShots = false;
	void TestShots(float Dt);
	float LampTimer = 0.f;
	float SlowTime = 0.f;
};
