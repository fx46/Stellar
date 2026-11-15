#include "Game/WorldSave.h"
#include "Player/CharacterMotion.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
namespace
{
	constexpr uint32 SaveMagic = 0x524C5453;
	constexpr int32 SaveVersion = 4;
	constexpr uint32 Tag(const char (&S)[5])
	{
		return uint32(S[0]) | uint32(S[1]) << 8 | uint32(S[2]) << 16 | uint32(S[3]) << 24;
	}
} // namespace
bool StellarSave::Write(const FString &Path, const FWorldSaveContext &Context, FWorldSaveData &&Data, bool bPreserveBackup, FString &OutError)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarSaveWorker);

	OutError.Reset();

	FBufferArchive Ar;
	uint32 Magic = SaveMagic;
	int32 Version = SaveVersion;
	double Radius = Context.Radius;
	int32 Seed = Context.Seed;
	Ar << Magic << Version << Radius << Seed;

	FBufferArchive Body;
	auto Section = [&Body](uint32 Id, TFunctionRef<void(FArchive &)> Write) {
		FBufferArchive Payload;
		Write(Payload);
		int64 Size = Payload.Num();
		Body << Id << Size;
		Body.Serialize(Payload.GetData(), Payload.Num());
	};
	Section(Tag("PLYR"),
			[&Data](FArchive &A) { A << Data.Position << Data.Heading << Data.Pitch << Data.Power << Data.bGod << Data.Pace << Data.Brush; });
	Section(Tag("INVT"), [&Data](FArchive &A) {
		Data.Inventory.Serialize(A);
		Data.Credit.Serialize(A);
	});
	Section(Tag("EDIT"), [&Data](FArchive &A) {
		FTerrainEdits Copy = *Data.Edits;
		Copy.Serialize(A);
	});
	Section(Tag("STRC"), [&Data](FArchive &A) { Data.Structures.Serialize(A); });
	Section(Tag("FCTY"), [&Data](FArchive &A) { Data.Factory.Serialize(A); });
	Section(Tag("ROAD"), [&Data](FArchive &A) { Data.Roads.Serialize(A); });
	Section(Tag("HAUL"), [&Data](FArchive &A) { Data.Haulers.Serialize(A); });
	Section(Tag("FRNT"), [&Data](FArchive &A) { Data.Frontier.Serialize(A); });
	Section(Tag("XPLN"), [&Data](FArchive &A) { Data.Frontier.Plan.Serialize(A); });

	Section(Tag("YARD"), [&Data](FArchive& A) { A << Data.bStarterYard; });
	Section(Tag("SITE"), [&Data](FArchive &A) {
		bool bSite = Data.bSite;
		A << bSite;
	});

	// Compress the body (edit bricks are mostly smooth offsets: several times smaller).
	int64 RawSize = Body.Num();
	int32 Packed = FCompression::CompressMemoryBound(NAME_Oodle, int32(RawSize));
	TArray<uint8> Compressed;
	Compressed.SetNumUninitialized(Packed);
	if (!FCompression::CompressMemory(NAME_Oodle, Compressed.GetData(), Packed, Body.GetData(), int32(RawSize)))
	{
		OutError = TEXT("could not compress the save");
		return false;
	}
	Ar << RawSize << Packed;
	Ar.Serialize(Compressed.GetData(), Packed);

	// Keep the primary in place until both the new file and backup are ready.
	const FString Temp = Path + TEXT(".tmp"), Backup = Path + TEXT(".bak");
	IFileManager &FM = IFileManager::Get();
	if (!FM.MakeDirectory(*FPaths::GetPath(Path), true) || !FFileHelper::SaveArrayToFile(Ar, *Temp))
	{
		OutError = TEXT("could not write the temporary save");
		return false;
	}
	if (!bPreserveBackup && FM.FileExists(*Path) && FM.Copy(*Backup, *Path, true, true) != COPY_OK)
	{
		OutError = TEXT("could not preserve the previous save; original retained");
		FM.Delete(*Temp);
		return false;
	}
	if (!FM.Move(*Path, *Temp, true, true))
	{
		if (!FM.FileExists(*Path) && FM.FileExists(*Backup))
			FM.Copy(*Path, *Backup, true, true);
		OutError = TEXT("could not replace the save; previous save is available as .bak");
		return false;
	}

	return true;
}
static bool ReadOneSave(const FString &Path, const FWorldSaveContext &Context, FWorldSaveData &Out, FString &OutError)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarLoadWorker);

	TArray<uint8> Bytes;
	const int64 FileSize = IFileManager::Get().FileSize(*Path);
	if (FileSize < 20 || FileSize > 1024 * 1024 * 1024 || !FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		OutError = TEXT("No save to load");
		return false;
	}
	FMemoryReader Ar(Bytes);
	uint32 Magic = 0;
	int32 Version = 0, Seed = 0;
	double Radius = 0;
	Ar << Magic << Version << Radius << Seed;
	if (Magic != SaveMagic || Version < 1 || Version > SaveVersion || Radius != Context.Radius || Seed != Context.Seed)
	{
		OutError = TEXT("Save is for another planet or version");
		return false;
	}

	// Everything is read and validated before the running world changes.
	FVector3d Position = FVector3d::ZeroVector, NewHeading = FVector3d::ZeroVector;
	double NewPitch = 0, Power = 0, Pace = 1, Brush = 2.5;
	bool bGod = false;
	FInventory NewInventory;
	FMiningCredit NewCredit;
	TSharedRef<FTerrainEdits> NewEdits = MakeShared<FTerrainEdits>(Context.Spacing);
	FStructureSet NewStructures;
	FFactory NewFactory;
	FRoadSet NewRoads;
	FHaulerSet NewHaulers;
	FExcavationState NewFrontier;
	FExcavationPlan NewPlan; // v1/v2 without XPLN retain the original full-reach plan
	bool bSite = false, bStarterYard = false;
	TSet<uint32> Seen;
	auto ReadPlayer = [&](FArchive &A) { A << Position << NewHeading << NewPitch << Power << bGod << Pace << Brush; };
	if (Version == 1)
	{
		// Version 1: one fixed layout, no structures.
		ReadPlayer(Ar);
		NewInventory.Serialize(Ar);
		NewCredit.Serialize(Ar);
		NewEdits->Serialize(Ar);
	}
	else
	{
		int64 RawSize = 0;
		int32 Packed = 0;
		Ar << RawSize << Packed;
		if (Ar.IsError() || RawSize <= 0 || RawSize > 512 * 1024 * 1024 || Packed <= 0 || Packed != Ar.TotalSize() - Ar.Tell())
		{
			OutError = TEXT("Save is damaged");
			return false;
		}
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(int32(RawSize));
		if (!FCompression::UncompressMemory(NAME_Oodle, Raw.GetData(), int32(RawSize), Bytes.GetData() + Ar.Tell(), Packed))
		{
			OutError = TEXT("Save is damaged");
			return false;
		}
		FMemoryReader Body(Raw);
		while (!Body.AtEnd() && !Body.IsError())
		{
			uint32 Id = 0;
			int64 Size = 0;
			Body << Id << Size;
			if (Body.IsError() || Size < 0 || Size > Body.TotalSize() - Body.Tell() || Seen.Contains(Id))
			{
				OutError = TEXT("Save has a damaged or duplicate section");
				return false;
			}
			Seen.Add(Id);
			TArray<uint8> Payload;
			Payload.SetNumUninitialized(int32(Size));
			Body.Serialize(Payload.GetData(), Size);
			FMemoryReader Section(Payload);
			bool bKnown = true;
			if (Id == Tag("PLYR"))
				ReadPlayer(Section);
			else if (Id == Tag("INVT"))
			{
				NewInventory.Serialize(Section);
				NewCredit.Serialize(Section);
			}
			else if (Id == Tag("EDIT"))
				NewEdits->Serialize(Section);
			else if (Id == Tag("STRC"))
			{
				NewStructures.Serialize(Section);
			}
			else if (Id == Tag("FCTY"))
				NewFactory.Serialize(Section); // optional: saves before milestone 1 have none
			else if (Id == Tag("ROAD"))
				NewRoads.Serialize(Section); // optional: saves before roads have none
			else if (Id == Tag("HAUL"))
				NewHaulers.Serialize(Section); // optional: saves before haulers have none
			else if (Id == Tag("FRNT"))
				NewFrontier.Serialize(Section);
			else if (Id == Tag("XPLN"))
				NewPlan.Serialize(Section);
			else if (Id == Tag("YARD"))
				Section << bStarterYard;
			else if (Id == Tag("SITE"))
				Section << bSite;
			else
				bKnown = false; // skipped: newer sections, or the water section ("FLUD") of older saves
			if (Section.IsError() || (bKnown && !Section.AtEnd()))
			{
				OutError = TEXT("Save has a damaged section");
				return false;
			}
		}
		if (!Seen.Contains(Tag("PLYR")) || !Seen.Contains(Tag("INVT")) || !Seen.Contains(Tag("EDIT")) || !Seen.Contains(Tag("STRC")) ||
			!Seen.Contains(Tag("SITE")) || (Version >= 4 && !Seen.Contains(Tag("YARD"))))
		{
			OutError = TEXT("Save is missing a required section");
			return false;
		}
		if (Body.IsError())
		{
			OutError = TEXT("Save is damaged");
			return false;
		}
	}
	// Read independently of section order, then validate the endpoint against committed progress.
	if ((Version >= 3 && Seen.Contains(Tag("FRNT")) && !Seen.Contains(Tag("XPLN"))) || !NewPlan.IsValid(NewFrontier.Advance))
	{
		OutError = TEXT("Save has a missing or invalid excavation plan");
		return false;
	}
	if (bStarterYard && (bSite || NewFrontier.bPresent))
	{
		OutError = TEXT("Save has conflicting starting scenarios"); return false;
	}
	NewFrontier.Plan = NewPlan;
	if (Ar.IsError() || Position.ContainsNaN() || NewHeading.ContainsNaN() || !FMath::IsFinite(Power) || !FMath::IsFinite(NewPitch) ||
		FMath::Abs(NewPitch) > 1.56 || NewHeading.IsNearlyZero() || Position.Length() < Context.Radius * 0.5 || Position.Length() > 1e12 ||
		Power < 0 || Power > FSuit::MaxPower || !FMath::IsFinite(Pace) || Pace <= 0 || !FMath::IsFinite(Brush) || Brush <= 0 || Brush > 1000 ||
		!FMath::IsNearlyEqual(NewEdits->GetSpacing(), Context.Spacing) || !NewFactory.MatchesStructures(NewStructures))
	{
		OutError = TEXT("Save is damaged");
		return false;
	}

	Out.Position = Position;
	Out.Heading = NewHeading;
	Out.Pitch = NewPitch;
	Out.Power = Power;
	Out.bGod = bGod;
	Out.Pace = Pace;
	Out.Brush = Brush;
	Out.bSite = bSite;
	Out.bStarterYard = bStarterYard;
	Out.Inventory = MoveTemp(NewInventory);
	Out.Credit = NewCredit;
	Out.Edits = NewEdits;
	Out.Structures = MoveTemp(NewStructures);
	Out.Factory = MoveTemp(NewFactory);
	Out.Roads = MoveTemp(NewRoads);
	Out.Haulers = MoveTemp(NewHaulers);
	Out.Frontier = MoveTemp(NewFrontier);
	return true;
}
FWorldSaveResult StellarSave::Read(const FString &Path, const FWorldSaveContext &Context)
{
	FWorldSaveResult Result;
	Result.Data = MakeShared<FWorldSaveData>();
	if (ReadOneSave(Path, Context, *Result.Data, Result.Error))
	{
		Result.bSuccess = true;
		return Result;
	}
	const FString PrimaryError = Result.Error;
	Result.Data = MakeShared<FWorldSaveData>();
	if (ReadOneSave(Path + TEXT(".bak"), Context, *Result.Data, Result.Error))
	{
		Result.bSuccess = true;
		Result.bRecovered = true;
		Result.Error.Reset();
		return Result;
	}
	Result.Data.Reset();
	Result.Error = PrimaryError + TEXT(" (no usable backup)");
	return Result;
}
