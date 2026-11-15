#include "Misc/AutomationTest.h"
#include "Game/Excavation.h"
#include "Game/WorldSave.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
constexpr EAutomationTestFlags ExcavationFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExcavationConservation, "Stellar.Excavation.Conservation", ExcavationFlags)
bool FExcavationConservation::RunTest(const FString &)
{
	FExcavationState S;
	S.bPresent = S.bEnabled = true;
	S.OreDepot = 1;
	S.SpoilDepot = 2;
	// Many sub-item bites must pay exactly the combined removed volume, across saves too.
	for (int32 I = 0; I < 30; ++I)
	{
		FEditResult R;
		R.Volume[int32(EGeoMaterial::IronOre)] = .2;
		R.Volume[int32(EGeoMaterial::Sandstone)] = .1;
		S.Commit(R);
		if (I == 12)
		{
			FBufferArchive A;
			S.Serialize(A);
			FMemoryReader B(A);
			FExcavationState Restored;
			Restored.Serialize(B);
			TestFalse(TEXT("valid fractional state loads"), B.IsError());
			S = Restored;
		}
	}
	TestEqual(TEXT("nine iron ore units for six cubic metres"), S.Buffer.Count(EItemType::IronOre), 9);
	TestEqual(TEXT("four whole stone units for three cubic metres"), S.Buffer.Count(EItemType::Stone), 4);
	TestEqual(TEXT("output accounting equals stored freight"), S.Produced, int64(S.Buffer.Total()));
	TestTrue(TEXT("each committed cut advances the plan"), FMath::IsNearlyEqual(S.Advance, 30 * S.StepMetres));
	TestTrue(TEXT("volume survives fractional save/load"), FMath::IsNearlyEqual(S.RemovedVolume, 9.));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExcavationBackpressure, "Stellar.Excavation.Backpressure", ExcavationFlags)
bool FExcavationBackpressure::RunTest(const FString &)
{
	FExcavationState S;
	S.bPresent = S.bEnabled = true;
	S.OreDepot = 1;
	S.SpoilDepot = 2;
	TestTrue(TEXT("initially accepts cuts"), S.CanCut());
	S.Buffer.Add(EItemType::Stone, S.BufferCapacity - S.CutReservation + 1);
	TestFalse(TEXT("a full output buffer prevents submitting the next terrain edit"), S.CanCut());
	S.Buffer.Remove(EItemType::Stone, 1);
	TestTrue(TEXT("clearing exactly the reserved capacity resumes drilling"), S.CanCut());
	FEditResult R;
	R.Volume[int32(EGeoMaterial::IronOre)] = 4. / 3. * UE_DOUBLE_PI * 64;
	S.Commit(R);
	TestTrue(TEXT("even a whole solid sphere fits; no freight dropped"), S.Buffer.Total() <= S.BufferCapacity);
	S.bEnabled = false;
	TestFalse(TEXT("paused drills submit no work"), S.CanCut());
	S.bEnabled = true;
	S.Advance = S.PlanMetres;
	TestFalse(TEXT("finished plans stop"), S.CanCut());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExcavationSaveValidation, "Stellar.Excavation.SaveValidation", ExcavationFlags)
bool FExcavationSaveValidation::RunTest(const FString &)
{
	for (int32 Bad = 0; Bad < 3; ++Bad)
	{
		FExcavationState S;
		S.bPresent = true;
		S.OreDepot = 1;
		S.SpoilDepot = 2;
		if (Bad == 0)
			S.Advance = 1e9;
		if (Bad == 1)
			S.Buffer.Capacity = 0;
		if (Bad == 2)
			S.SpoilDepot = S.OreDepot;
		FBufferArchive A;
		S.Serialize(A);
		FMemoryReader B(A);
		FExcavationState Read;
		Read.Serialize(B);
		TestTrue(TEXT("malformed state rejected before live restore"), B.IsError());
	}
	FExcavationState OldSave;
	TestFalse(TEXT("saves without FRNT do not conjure a new factory"), OldSave.bPresent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExcavationAssets, "Stellar.Excavation.Assets", ExcavationFlags)
bool FExcavationAssets::RunTest(const FString &)
{
	for (const TCHAR *Name : {TEXT("Beam"), TEXT("Grating"), TEXT("Tire"), TEXT("Wheel"), TEXT("Tread"), TEXT("Cutter")})
	{
		const FString P = FString::Printf(TEXT("/Game/Visual/Meshes/SM_Frontier_%s.SM_Frontier_%s"), Name, Name);
		const UStaticMesh *M = LoadObject<UStaticMesh>(nullptr, *P);
		TestNotNull(*P, M);
#if WITH_EDITOR
		if (M)
		{
			TestTrue(TEXT("shared industrial mesh has Nanite enabled"), M->GetNaniteSettings().bEnabled);
			UE_LOG(LogTemp, Display, TEXT("Frontier asset %s size %s"), Name, *M->GetBoundingBox().GetSize().ToString());
			TestTrue(TEXT("industrial kit uses metre-sized assets"), M->GetBoundingBox().GetSize().GetMax() < 150);
		}
#endif
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuarryAssets, "Stellar.Quarry.Assets", ExcavationFlags)
bool FQuarryAssets::RunTest(const FString&)
{
	for (int32 I = 0; I < 3; ++I)
	{
		const FString P = FString::Printf(TEXT("/Game/Visual/Meshes/SM_Quarry_Fragment%d.SM_Quarry_Fragment%d"),I,I);
		const auto* M = LoadObject<UStaticMesh>(nullptr,*P);
		TestNotNull(*P,M);
#if WITH_EDITOR
		if (M)
		{
			TestTrue(TEXT("fragment is Nanite enabled"), M->GetNaniteSettings().bEnabled);
			TestTrue(TEXT("fragment uses metre reference dimensions"), M->GetBoundingBox().GetSize().GetMax() < 110);
		}
#endif
	}
	for (const TCHAR* Name : {TEXT("M_TerrainQuarry"),TEXT("M_QuarryRock")})
		TestNotNull(Name,LoadObject<UMaterialInterface>(nullptr,*FString::Printf(TEXT("/Game/Visual/Materials/%s.%s"),Name,Name)));
	for (const TCHAR* Name : {TEXT("T_QuarryRock"),TEXT("T_QuarryRock_N")})
	{
		const auto* Texture = LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/Visual/Textures/%s.%s"),Name,Name));
		TestNotNull(Name,Texture);
		if (Texture)
		{
#if WITH_EDITORONLY_DATA
			// NullRHI has no resident texture resource; validate the imported source instead.
			TestEqual(TEXT("detail source is 512 square"),Texture->Source.GetSizeX(),int64(512));
			TestEqual(TEXT("detail source is 512 square"),Texture->Source.GetSizeY(),int64(512));
#endif
			TestFalse(TEXT("normal/mask data is linear"),Texture->SRGB);
		}
	}
	return true;
}
#endif
