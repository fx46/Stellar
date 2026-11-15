#include "Misc/AutomationTest.h"
#include "Game/WorldSave.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
constexpr EAutomationTestFlags CutPlanFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
constexpr uint32 CutPlanTag(const char (&S)[5]) { return uint32(S[0]) | uint32(S[1])<<8 | uint32(S[2])<<16 | uint32(S[3])<<24; }

// Mutate the real compressed file format, including older section order / version migration.
bool RewriteCutPlan(const FString& Source, const FString& Target, int32 FileVersion, bool Remove, double Endpoint, bool PlanFirst=false)
{
	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File,*Source)) return false;
	FMemoryReader A(File);
	uint32 Magic=0; int32 Version=0, Seed=0, Packed=0; double Radius=0; int64 RawSize=0;
	A << Magic << Version << Radius << Seed << RawSize << Packed;
	TArray<uint8> Raw; Raw.SetNumUninitialized(int32(RawSize));
	if (!FCompression::UncompressMemory(NAME_Oodle,Raw.GetData(),int32(RawSize),File.GetData()+A.Tell(),Packed)) return false;
	FMemoryReader Body(Raw);
	FBufferArchive Kept, Plan;
	while (!Body.AtEnd() && !Body.IsError())
	{
		uint32 Id=0; int64 Size=0; Body << Id << Size;
		TArray<uint8> Payload; Payload.SetNumUninitialized(int32(Size)); Body.Serialize(Payload.GetData(),Size);
		if (Id == CutPlanTag("XPLN"))
		{
			if (Remove) continue;
			FBufferArchive NewPlan; int32 V=1; NewPlan << V << Endpoint; Payload=NewPlan; Size=Payload.Num();
			if (PlanFirst) { Plan << Id << Size; Plan.Serialize(Payload.GetData(),Size); continue; }
		}
		Kept << Id << Size; Kept.Serialize(Payload.GetData(),Size);
	}
	Plan.Append(Kept);
	RawSize=Plan.Num(); Packed=FCompression::CompressMemoryBound(NAME_Oodle,int32(RawSize));
	TArray<uint8> Compressed; Compressed.SetNumUninitialized(Packed);
	if (!FCompression::CompressMemory(NAME_Oodle,Compressed.GetData(),Packed,Plan.GetData(),int32(RawSize))) return false;
	FBufferArchive Out;
	Out << Magic << FileVersion << Radius << Seed << RawSize << Packed; Out.Serialize(Compressed.GetData(),Packed);
	return FFileHelper::SaveArrayToFile(Out,*Target);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCutPlanBounds,"Stellar.Excavation.PlanBounds",CutPlanFlags)
bool FCutPlanBounds::RunTest(const FString&)
{
	FExcavationPlan P;
	TestTrue(TEXT("full-reach legacy default"),P.IsValid(14));
	for (double Bad : {-1.,0.,.34,14.01,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
	{
		P.EndMetres=Bad;
		TestFalse(TEXT("invalid endpoints refused"),P.IsValid());
		FBufferArchive A; P.Serialize(A); FMemoryReader B(A); FExcavationPlan R; R.Serialize(B);
		TestTrue(TEXT("invalid serialized endpoints refused"),B.IsError());
	}
	P.EndMetres=2;
	TestFalse(TEXT("cannot shorten behind committed work"),P.IsValid(2.1));
	TestTrue(TEXT("completed short plan is valid"),P.IsValid(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCutPlanFinalStep,"Stellar.Excavation.PlanFinalStep",CutPlanFlags)
bool FCutPlanFinalStep::RunTest(const FString&)
{
	FExcavationState S; S.bPresent=S.bEnabled=true; S.Plan.EndMetres=2.;
	int32 Cuts=0; double Last=0;
	while (S.CanCut() && Cuts<10)
	{
		Last=S.NextStep();
		FEditResult R; R.Volume[int32(EGeoMaterial::IronOre)]=Last;
		S.Commit(R,Last); ++Cuts;
	}
	TestEqual(TEXT("six transactions for a two metre plan"),Cuts,6);
	TestTrue(TEXT("final feed step is only .25 m"),FMath::IsNearlyEqual(Last,.25));
	TestEqual(TEXT("no endpoint overshoot"),S.Advance,2.);
	TestFalse(TEXT("completed short plan submits no more edits"),S.CanCut());
	TestTrue(TEXT("all actual volume still credited"),FMath::IsNearlyEqual(S.RemovedVolume,2.));
	const int64 Produced=S.Produced;
	S.Plan.EndMetres=3;
	TestTrue(TEXT("extending a completed plan resumes from existing progress"),S.CanCut());
	TestEqual(TEXT("extension preserves freight"),S.Produced,Produced);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCutPlanSave,"Stellar.Excavation.PlanSaveMigration",CutPlanFlags)
bool FCutPlanSave::RunTest(const FString&)
{
	const FString Path=FPaths::ProjectSavedDir()/TEXT("Tests/cutplan.sav"), Mutated=Path+TEXT(".mutated");
	const FWorldSaveContext C(FPlanetField(1000000.,1337),1337,.25);
	FWorldSaveData D; D.Position=FVector3d(0,0,1000002); D.Heading=FVector3d(1,0,0);
	D.Edits=MakeShared<FTerrainEdits>(.25); D.Frontier.bPresent=true; D.Frontier.OreDepot=1; D.Frontier.SpoilDepot=2;
	D.Frontier.Advance=1.75; D.Frontier.Plan.EndMetres=2.;
	FString Error;
	if (!TestTrue(TEXT("write new plan save"),StellarSave::Write(Path,C,MoveTemp(D),false,Error))) return false;
	auto Loaded=StellarSave::Read(Path,C);
	TestTrue(TEXT("new plan reads"),Loaded.bSuccess);
	if (Loaded.bSuccess) TestEqual(TEXT("short endpoint survives save"),Loaded.Data->Frontier.Plan.EndMetres,2.);
	TestTrue(TEXT("move plan before progress section"),RewriteCutPlan(Path,Mutated,3,false,2.,true));
	TestTrue(TEXT("section order independent"),StellarSave::Read(Mutated,C).bSuccess);
	TestTrue(TEXT("make legacy v2 file"),RewriteCutPlan(Path,Mutated,2,true,0));
	Loaded=StellarSave::Read(Mutated,C);
	TestTrue(TEXT("legacy file reads"),Loaded.bSuccess);
	if (Loaded.bSuccess) TestEqual(TEXT("legacy target defaults to original 14 m"),Loaded.Data->Frontier.Plan.EndMetres,14.);
	TestTrue(TEXT("remove required v3 plan"),RewriteCutPlan(Path,Mutated,3,true,0));
	TestFalse(TEXT("new save cannot silently extend a missing short plan"),StellarSave::Read(Mutated,C).bSuccess);
	for (double Bad : {1.5,14.1,std::numeric_limits<double>::quiet_NaN()})
	{
		TestTrue(TEXT("write invalid plan section"),RewriteCutPlan(Path,Mutated,3,false,Bad));
		TestFalse(TEXT("invalid or behind-progress plan rejected"),StellarSave::Read(Mutated,C).bSuccess);
	}
	for (const FString& File : {Path,Path+TEXT(".bak"),Mutated,Mutated+TEXT(".bak")}) IFileManager::Get().Delete(*File);
	return true;
}
#endif
