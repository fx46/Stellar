#include "Game/Ambience.h"
#include "Stellar.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Sound/SoundBase.h"

namespace
{
	TAutoConsoleVariable<float> CVarVolume(TEXT("stellar.Volume"), 1.f, TEXT("Master volume of the world's ambience (0 = silent)."));

	using Stellar::UU; // centimetres per metre (its own copy clashed in unity builds)

	// The mix: the machines carry the scene, the wind is a bed under them.
	constexpr float WindLevel = 0.45f;
	constexpr float WalkerLevel = 1.0f;
	constexpr float DrillLevel = 0.8f;

	USoundBase *LoadSound(const TCHAR *Name)
	{
		return LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Audio/%s.%s"), Name, Name));
	}
}

UStellarAmbience::UStellarAmbience()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

bool UStellarAmbience::CanPlay(const UWorld *World)
{
	return World != nullptr && World->IsGameWorld() && FApp::CanEverRenderAudio() && World->GetAudioDevice().IsValid();
}

FSoundAttenuationSettings UStellarAmbience::MachineAttenuation(double Inner, double Falloff, double Clear, float FarCutoffHz)
{
	FSoundAttenuationSettings S;
	S.bAttenuate = true;
	S.bSpatialize = true;
	S.AttenuationShape = EAttenuationShape::Sphere;
	S.AttenuationShapeExtents = FVector(Inner * UU, 0, 0);
	S.FalloffDistance = float(Falloff * UU);
	// Natural falloff (about -6 dB per doubling, a real point source), floored near the edge so
	// a big machine is still a faint rumble far away rather than gone.
	S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	S.dBAttenuationAtMax = -50.f;
	// Air absorption: highs go first with distance.
	S.bAttenuateWithLPF = true;
	S.AbsorptionMethod = EAirAbsorptionMethod::Linear;
	S.LPFRadiusMin = float(Clear * UU);
	S.LPFRadiusMax = float((Inner + Falloff) * UU);
	S.LPFFrequencyAtMin = 20000.f;
	S.LPFFrequencyAtMax = FarCutoffHz;
	// Close to a machine the sound comes from its whole body, not a point.
	S.NonSpatializedRadiusStart = float(Inner * 0.4 * UU);
	S.NonSpatializedRadiusEnd = float(Inner * 0.1 * UU);
	S.StereoSpread = float(Inner * 0.5 * UU);
	S.bEnableOcclusion = false;
	return S;
}

UAudioComponent *UStellarAmbience::MakeLoop(UObject *Owner, USceneComponent *Parent, const TCHAR *Sound,
											const FSoundAttenuationSettings &Attenuation, float Volume, bool bPlay)
{
	if (Owner == nullptr || Parent == nullptr || !CanPlay(Owner->GetWorld()))
		return nullptr;
	USoundBase *Wave = LoadSound(Sound);
	if (Wave == nullptr)
	{
		UE_LOG(LogStellar, Warning, TEXT("Ambience: /Game/Audio/%s is missing (Scripts/build_audio.py makes it)"), Sound);
		return nullptr;
	}
	UAudioComponent *A = NewObject<UAudioComponent>(Owner);
	A->SetSound(Wave);
	A->bAutoActivate = false;
	A->bAutoDestroy = false;
	A->bOverrideAttenuation = true;
	A->AttenuationOverrides = Attenuation;
	A->SetVolumeMultiplier(Volume * CVarVolume.GetValueOnGameThread());
	A->SetupAttachment(Parent);
	A->RegisterComponent();
	if (bPlay)
		// A random start, so identical machines don't clank in step.
		A->Play(FMath::FRandRange(0.f, 3.5f));
	return A;
}

void UStellarAmbience::Setup(USceneComponent *Walker, USceneComponent *Crawler)
{
	if (!CanPlay(GetWorld()) || Wind != nullptr)
		return;
	AppliedVolume = CVarVolume.GetValueOnGameThread();
	if (USoundBase *W = LoadSound(TEXT("SW_Wind")))
	{
		Wind = NewObject<UAudioComponent>(GetOwner());
		Wind->SetSound(W);
		Wind->bAutoActivate = false;
		Wind->bAllowSpatialization = false;
		Wind->bAutoDestroy = false;
		Wind->SetupAttachment(GetOwner()->GetRootComponent());
		Wind->RegisterComponent();
		Wind->SetLowPassFilterEnabled(true);
		ApplyWind();
		Wind->Play(FMath::FRandRange(0.f, 7.f));
	}
	if (UAudioComponent *A = MakeLoop(GetOwner(), Walker, TEXT("SW_Walker"), BigMachine(), WalkerLevel))
		Machines.Add(A);
	if (UAudioComponent *A = MakeLoop(GetOwner(), Crawler, TEXT("SW_Drill"), MachineAttenuation(15, 900, 25, 300.f), DrillLevel))
		Machines.Add(A);
	UE_LOG(LogStellar, Log, TEXT("Ambience: wind %s, %d machine drones"), Wind ? TEXT("on") : TEXT("missing"), Machines.Num());
}

void UStellarAmbience::SetListener(float Open, double Altitude)
{
	Openness = Open;
	ListenerAltitude = Altitude;
}

void UStellarAmbience::ApplyWind()
{
	if (Wind == nullptr)
		return;
	// Stronger with height (the boundary layer: calm near the ground, full force by 300 m up);
	// underground only a faint, dull draught.
	const float High = float(FMath::SmoothStep(0.0, 300.0, ListenerAltitude));
	const float Gain = WindLevel * (0.7f + 0.6f * High) * (0.08f + 0.92f * Openness) * CVarVolume.GetValueOnGameThread();
	const float Cutoff = FMath::Lerp(350.f, 20000.f, Openness * Openness);
	if (FMath::Abs(Gain - WindGain) >= 0.005f)
	{
		WindGain = Gain;
		Wind->SetVolumeMultiplier(FMath::Max(Gain, 0.001f));
	}
	if (FMath::Abs(Cutoff - WindCutoff) >= 50.f)
	{
		WindCutoff = Cutoff;
		Wind->SetLowPassFilterFrequency(Cutoff);
	}
}

void UStellarAmbience::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction *ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ApplyWind();
	const float Volume = CVarVolume.GetValueOnGameThread();
	if (Volume != AppliedVolume && AppliedVolume > 0.f)
	{
		for (UAudioComponent *A : Machines)
			if (A)
				A->SetVolumeMultiplier(A->VolumeMultiplier * Volume / AppliedVolume);
		AppliedVolume = Volume;
	}
	// A line when the listener goes underground or comes back up, so runs show the muffling.
	if (Wind != nullptr && (Openness < 0.5f) != bUnderground)
	{
		bUnderground = !bUnderground;
		UE_LOG(LogStellar, Log, TEXT("Ambience: %s, wind gain %.3f cutoff %.0f Hz (%d sounds playing)"),
			   bUnderground ? TEXT("underground") : TEXT("in the open"), WindGain, WindCutoff, NumPlaying());
	}
	// One line in the log once things settle, so runs show what played.
	Elapsed += DeltaTime;
	if (Elapsed >= ReportAt)
	{
		ReportAt = TNumericLimits<double>::Max();
		UE_LOG(LogStellar, Log, TEXT("Ambience: %d sounds playing, wind gain %.3f cutoff %.0f Hz (open %.2f, %.0f m up)"), NumPlaying(),
			   WindGain, WindCutoff, Openness, ListenerAltitude);
	}
}

int32 UStellarAmbience::NumPlaying() const
{
	int32 N = Wind != nullptr && Wind->IsPlaying() ? 1 : 0;
	for (const UAudioComponent *A : Machines)
		N += A != nullptr && A->IsPlaying() ? 1 : 0;
	return N;
}
