#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OgEnvironment.generated.h"

class USpotLightComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UMaterialParameterCollection;

/** The weather the player can choose. */
enum class EOgWeather : uint8 { Clear, Cloudy, Overcast, Rain, Storm, Snow, Num };

/** What the weather currently does to the world, as numbers the car and the audio can use. */
struct FOgWeatherState
{
	float Wet = 0.f;        // 0 dry .. 1 standing water on the road
	float Snow = 0.f;       // 0 none .. 1 road covered
	float Grip = 1.f;       // multiplier on tyre grip
	float Rain = 0.f;       // 0..1 how hard it is falling right now (rain or snow), for sound and wipers
	float Visibility = 1.f; // 1 clear .. 0 whiteout
	FVector2D WindMs = FVector2D::ZeroVector;   // world-space wind, gusts included (m/s)
	float Flash = 0.f;      // 0..1 lightning brightness this frame
};

/** Sky, sun/moon, fog, post and the pooled street lights. Night <-> day blends with SetNight(0..1). */
UCLASS()
class OGSIM_API AOgEnvironment : public AActor
{
	GENERATED_BODY()
public:
	AOgEnvironment();
	void SetNight(float N);
	void UpdateLampPool(const TArray<FTransform>& Heads, float N);
	/** Speed feel: motion blur, vignette and lens fringe grow gently with road speed. */
	void SetSpeed(float Kmh);
	/** Heavy lighting (Lumen global illumination and reflections) on or off: the TURBO graphics profile. */
	void SetLumen(bool bOn);
	bool bLumen = false;

	// ---- weather. The game mode picks it (menu), calls TickWeather every frame, and feeds Weather() to the car.
	void SetWeather(EOgWeather W, bool bInstant = false);
	EOgWeather GetWeather() const { return WeatherNow; }
	/** Advances the weather: blends towards the chosen one, moves rain/snow with the camera, gusts, lightning. */
	void TickWeather(float Dt, const FVector& CamPos, const FVector& CamVel);
	const FOgWeatherState& Weather() const { return State; }
	static const TCHAR* WeatherName(EOgWeather W);

	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

protected:
	/** Everything a weather type sets, as numbers that can be blended from one weather to the next. */
	struct FLook
	{
		float Cloud = 0.12f;    // cloud cover 0..1
		float Dark = 0.f;       // how heavy the cloud base is (0 fair-weather white .. 1 storm slate)
		float Sun = 1.f;        // share of direct sunlight that gets through
		float Fill = 1.f;       // sky fill light
		float Haze = 1.f;       // fog density multiplier
		float Grey = 0.f;       // how far the haze and fill lose their colour
		float Rain = 0.f;       // rain falling 0..1
		float Flakes = 0.f;     // snow falling 0..1
		float Wet = 0.f;        // where the road wetness settles
		float Cover = 0.f;      // where the snow cover settles
		float Wind = 2.f;       // steady wind, m/s
		float Gust = 1.f;       // extra in the gusts, m/s
		float Storm = 0.f;      // lightning on
	};
	static FLook LookFor(EOgWeather W);
	void ApplyLook();
	void BuildWeather();
	void Strike();

	EOgWeather WeatherNow = EOgWeather::Clear;
	FOgWeatherState State;
	FLook Look;
	float NightNow = 1.f;
	float WeatherClock = 0.f, WindAngle = 0.8f, GustNow = 0.f, NextStrike = 6.f, FlashAge = 99.f, FlashPeak = 1.f, ThunderIn = -1.f, ThunderVol = 1.f;
	FVector PrecipOffset = FVector::ZeroVector;
	FVector2D CloudScroll = FVector2D::ZeroVector;
	uint64 LastWeatherFrame = 0;
	bool bWeatherBuilt = false;
	UPROPERTY() TObjectPtr<class UStaticMeshComponent> CloudSheet;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> Precip;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> CloudMid;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> PrecipMid;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Bolt;
	UPROPERTY() TObjectPtr<class UAudioComponent> RainSnd;
	UPROPERTY() TObjectPtr<class UAudioComponent> HeavySnd;
	UPROPERTY() TObjectPtr<class UAudioComponent> WindSnd;
	UPROPERTY() TArray<TObjectPtr<class USoundWave>> Thunder;
public:

	UPROPERTY(VisibleAnywhere) TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyAtmosphereComponent> Atmosphere;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Post;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UVolumetricCloudComponent> Clouds;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> LampPool;
	UPROPERTY() TObjectPtr<UMaterialParameterCollection> Mpc;
};

