#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Ambience.generated.h"

class UAudioComponent;
class USceneComponent;
class USoundBase;

/**
 * The world's sound (moodboard: monumental scale, heavy machines): a 2D wind bed that is louder
 * high up and in the open and muffled underground, and long-reaching drones on the big machine
 * stand-ins whose distance filter turns far machines into low rumbles. The sounds are
 * synthesised by Scripts/build_audio.py into /Game/Audio (looping, virtualised when inaudible).
 * Without an audio device (-nosound, the automation runs) nothing is created; a missing asset is
 * skipped. stellar.Volume scales everything.
 */
UCLASS()
class STELLAR_API UStellarAmbience : public UActorComponent
{
	GENERATED_BODY()

  public:
	UStellarAmbience();

	/** Starts the wind and attaches drones to the walking factory and the drill crawler. */
	void Setup(USceneComponent *Walker, USceneComponent *Crawler);

	/**
	 * The listener's surroundings, from the world's haze update: Open is 1 in the open air and 0
	 * well below the untouched ground (a cavern, a shaft); Altitude is metres above the site.
	 */
	void SetListener(float Open, double Altitude);

	/** Whether this world plays sound at all (false with -nosound and without an audio device). */
	static bool CanPlay(const UWorld *World);

	/**
	 * Distance behaviour for a machine: full level within Inner metres, gone by Inner + Falloff;
	 * the air takes the highs away from Clear metres on, down to FarCutoffHz at Inner + Falloff.
	 */
	static FSoundAttenuationSettings MachineAttenuation(double Inner, double Falloff, double Clear, float FarCutoffHz);

	/** A looping 3D sound on Parent (null when sound is off or the asset is missing). */
	static UAudioComponent *MakeLoop(UObject *Owner, USceneComponent *Parent, const TCHAR *Sound,
									 const FSoundAttenuationSettings &Attenuation, float Volume, bool bPlay = true);

	/** Shared settings for the machine kinds (also used by the structures' refinery hum). */
	static FSoundAttenuationSettings BigMachine() { return MachineAttenuation(25, 1500, 40, 250.f); }
	static FSoundAttenuationSettings SmallMachine() { return MachineAttenuation(4, 60, 8, 1500.f); }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction *ThisTickFunction) override;

	/** For tests and the log: the wind's current gain and low-pass cutoff (Hz). */
	float GetWindGain() const { return WindGain; }
	float GetWindCutoff() const { return WindCutoff; }
	int32 NumPlaying() const;

  private:
	void ApplyWind();

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Wind;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Machines;

	float Openness = 1.f;
	double ListenerAltitude = 0;
	float WindGain = -1.f, WindCutoff = -1.f, AppliedVolume = -1.f;
	double ReportAt = 5.0, Elapsed = 0.0;
	bool bUnderground = false;
};
