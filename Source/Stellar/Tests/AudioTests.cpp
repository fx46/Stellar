#include "Misc/AutomationTest.h"
#include "Game/Ambience.h"
#include "Sound/SoundWave.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
	constexpr EAutomationTestFlags AudioFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarAudioAssets, "Stellar.Audio.Assets", AudioFlags)
bool FStellarAudioAssets::RunTest(const FString &)
{
	// Scripts/build_audio.py: mono 48 kHz loops, virtualised (restarting) when inaudible.
	const TPair<const TCHAR *, float> Sounds[] = {{TEXT("SW_Wind"), 8.f}, {TEXT("SW_Walker"), 4.f}, {TEXT("SW_Drill"), 4.f}, {TEXT("SW_Refinery"), 4.f}};
	for (const TPair<const TCHAR *, float> &S : Sounds)
	{
		USoundWave *W = LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Audio/%s.%s"), S.Key, S.Key));
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), S.Key), W))
			continue;
		TestTrue(FString::Printf(TEXT("%s loops"), S.Key), bool(W->bLooping));
		TestEqual(FString::Printf(TEXT("%s is mono"), S.Key), W->NumChannels, 1);
		TestEqual(FString::Printf(TEXT("%s is 48 kHz"), S.Key), int32(W->GetImportedSampleRate()), 48000);
		TestTrue(FString::Printf(TEXT("%s lasts %.0f s"), S.Key, S.Value), FMath::IsNearlyEqual(W->Duration, S.Value, 0.01f));
		TestTrue(FString::Printf(TEXT("%s restarts when audible again"), S.Key), W->VirtualizationMode == EVirtualizationMode::Restart);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarAudioAttenuation, "Stellar.Audio.Attenuation", AudioFlags)
bool FStellarAudioAttenuation::RunTest(const FString &)
{
	// The big machines reach far but turn into low rumbles; a refinery is heard only nearby.
	const FSoundAttenuationSettings Big = UStellarAmbience::BigMachine();
	const FSoundAttenuationSettings Small = UStellarAmbience::SmallMachine();
	auto Reach = [](const FSoundAttenuationSettings &S) { return S.AttenuationShapeExtents.X + S.FalloffDistance; };
	TestTrue(TEXT("big machines are attenuated and spatialised"), Big.bAttenuate && Big.bSpatialize);
	TestTrue(TEXT("big machines are heard over a kilometre away"), Reach(Big) >= 1000.f * 100.f);
	TestTrue(TEXT("air takes the highs from distant machines"), Big.bAttenuateWithLPF && Big.LPFFrequencyAtMax <= 400.f && Big.LPFFrequencyAtMin >= 15000.f);
	TestTrue(TEXT("the filter closes over the audible range"), Big.LPFRadiusMin < Big.LPFRadiusMax && Big.LPFRadiusMax <= Reach(Big) + 1.f);
	TestTrue(TEXT("a refinery is heard only nearby"), Reach(Small) <= 100.f * 100.f && Reach(Small) < Reach(Big));
	TestFalse(TEXT("no sound in an automation world without audio"), UStellarAmbience::CanPlay(nullptr));
	return true;
}
#endif
