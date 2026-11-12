#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "OgTraffic.h"
#include "OgGameMode.generated.h"

class AOgRoad;
class AOgCar;
class USpotLightComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UMaterialParameterCollection;
class USoundWave;

/** Sky, sun/moon, fog, post and the pooled street lights. Night <-> day blends with SetNight(0..1). */
UCLASS()
class OGNH_API AOgEnvironment : public AActor
{
	GENERATED_BODY()
public:
	AOgEnvironment();
	void SetNight(float N);
	void UpdateLampPool(const TArray<FTransform>& Heads, float N);
	/** Speed feel: motion blur, vignette and lens fringe grow gently with road speed. */
	void SetSpeed(float Kmh);

	UPROPERTY(VisibleAnywhere) TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyAtmosphereComponent> Atmosphere;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Post;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UVolumetricCloudComponent> Clouds;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> LampPool;
	UPROPERTY() TObjectPtr<UMaterialParameterCollection> Mpc;
};

/** Loader -> car / spawn menu -> driving. */
enum class EOgPhase : uint8 { Boot, Menu, Drive };

/** A floating score message ("NEAR MISS +420"). Size 1 = normal, larger for the ones that matter. */
struct FOgPopup
{
	FString Text;
	FLinearColor Color;
	float Age = 0.f;
	float Size = 1.f;
};

/** One line of the car menu, read from the car's spec file. */
struct FOgCarInfo
{
	FString Id, Name;
	float Hp = 0, Nm = 0, Kg = 0, TopKmh = 0;
	int32 Gears = 0;
	bool bTurbo = false, bAwd = false;
};

struct FOgDisplayMode
{
	FString Name;
	int32 W = 0, H = 0;
	bool bFull = false;
};

struct FOgSpawnPoint
{
	FString Name;
	float DistCm = 0.f;
};

/** What the end-of-run card shows. */
struct FOgRunSummary
{
	FString Why, Rank;
	float Score = 0, TopKmh = 0, Km = 0, BestMult = 1;
	int32 NearMisses = 0, BestChain = 0, Overtakes = 0;
	bool bNewBest = false;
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

	// ---- read by the HUD
	AOgCar* Car() const { return PlayerCar; }
	EOgPhase Phase = EOgPhase::Boot;
	float PhaseTime = 0.f;
	static constexpr float BootSeconds = 4.2f;

	TArray<FOgCarInfo> Cars;
	TArray<FOgSpawnPoint> Spawns;
	int32 CarIdx = 0, SpawnIdx = 0, MenuRow = 0, Density = 1, PaintIdx = 0;
	const TCHAR* PaintName() const;
	int32 NumPaints() const;
	FLinearColor PaintAt(int32 I) const;
	// Display: the whole screen or a window, and how many pixels are rendered inside it.
	TArray<FOgDisplayMode> Displays;
	int32 DisplayIdx = 0, QualityIdx = 1, ScreenW = 1920, ScreenH = 1080, NotchPx = 0;
	bool bCustomSize = false, bFixedQuality = false, bMenuPad = false;
	FString DisplayLabel() const;
	FString QualityLabel() const;
	/** Pixels at the bottom of the picture that cannot be seen (full screen on a notched MacBook). */
	float BottomInset() const;
	FLinearColor PaintColor() const;
	bool bNightSel = true;

	float Score = 0.f, Best = 0.f, Lifetime = 0.f, Multiplier = 1.f, ComboTime = 0.f, Night = 1.f;
	float SpeedTier = 1.f, TopKmh = 0.f, RunKm = 0.f, BestMult = 1.f;
	int32 NearMisses = 0, Overtakes = 0, Chain = 0, BestChain = 0, Rank = 0;
	TArray<FOgPopup> Popups;
	FOgPopup Banner;                 // one big centre-screen line (rank up, combo milestone)
	FOgRunSummary Summary;
	float SummaryTime = 0.f;         // > 0 while the end-of-run card is up

	static constexpr float ComboSeconds = 6.f, MaxMultiplier = 10.f;
	static int32 NumRanks();
	static const TCHAR* RankName(int32 I);
	static float RankScore(int32 I);

private:
	void ApplyDisplay();
	void SpawnWorld();
	void SpawnPlayer(const FString& CarId, float DistCm);
	void BuildMenuData();
	void TickBoot(float Dt);
	void TickMenu(float Dt);
	void TickDrive(float Dt);
	void EnterMenu();
	void StartDrive();
	void HandleCrash(AActor* Other, float ImpactKmh);
	void HandlePass(const FOgPass& Pass);
	void AddPopup(const FString& Text, const FLinearColor& Color, float Size = 1.f);
	void SetBanner(const FString& Text, const FLinearColor& Color);
	void Sfx(const TCHAR* Name, float Volume = 1.f, float Pitch = 1.f);
	void EndRun(const FString& Why);
	void ResetCarToRoad(bool bClearTraffic);
	void LoadProfile();
	void SaveProfile() const;
	void TestShots(float Dt);
	void TestTour(float Dt);
	void TestScripts(float Dt);

	UPROPERTY() TObjectPtr<AOgRoad> Road;
	UPROPERTY() TObjectPtr<AOgTraffic> Traffic;
	UPROPERTY() TObjectPtr<AOgCar> PlayerCar;
	UPROPERTY() TObjectPtr<AOgEnvironment> Env;
	UPROPERTY() TMap<FName, TObjectPtr<USoundWave>> SfxCache;
	float NightTarget = 1.f;
	float ShotClock = 0.f;
	int32 ShotIndex = 0;
	bool bShots = false, bTour = false, bTestRun = false;
	float LampTimer = 0.f, SlowTime = 0.f, LastNearTime = -10.f, LastNearSide = 0.f, KmAcc = 0.f;
	int32 MultStep = 0, SpeedClub = 0;
	float RecoverT = 0.f, RecoverKmh = 130.f, PreCrashKmh = 0.f;
	FString SavedCar;
};
