#include "Player/AstronautSaves.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Async/Async.h"
#include "Misc/Paths.h"

UAstronautSaves::UAstronautSaves()
{
	PrimaryComponentTick.bCanEverTick = false; // driven by the pawn, in its order
}

AAstronautPawn *UAstronautSaves::Pawn() const
{
	return CastChecked<AAstronautPawn>(GetOwner());
}

FWorldSaveContext UAstronautSaves::Context() const
{
	const APlanetTerrainActor *Terrain = Pawn()->Terrain;
	return FWorldSaveContext(Terrain->GetTerrain().Field, Terrain->Seed, Terrain->GetTerrain().LeafStride());
}

FString UAstronautSaves::SavePath() const
{
	return FPaths::ProjectSavedDir() / TEXT("SaveGames") / TEXT("stellar_save.bin");
}

void UAstronautSaves::SaveGame()
{
	AAstronautPawn *P = Pawn();
	if (P->Mode == EViewMode::Walk && !P->State.bGrounded)
	{
		P->Toast(TEXT("Save while standing on the ground"), FLinearColor(1.f, 0.6f, 0.3f));
		return;
	}
	if (BeginSaveTo(SavePath()))
		P->Toast(TEXT("Saving..."));
	else
		P->Toast(TEXT("Save/load already in progress"));
}

void UAstronautSaves::LoadGame()
{
	AAstronautPawn *P = Pawn();
	if (P->Mode == EViewMode::Walk && !P->State.bGrounded)
	{
		P->Toast(TEXT("Load while standing on the ground"), FLinearColor(1.f, 0.6f, 0.3f));
		return;
	}
	if (BeginLoadFrom(SavePath()))
		P->Toast(TEXT("Loading..."));
	else
		P->Toast(TEXT("Save/load already in progress"));
}

bool UAstronautSaves::SaveTo(const FString &Path, FString &OutError)
{
	if (IsPending())
	{
		OutError = TEXT("save/load already in progress");
		return false;
	}
	AAstronautPawn *P = Pawn();
	P->Excavation->Cancel();
	P->RobotProgram->Cancel();
	P->Terrain->FlushEdits();
	const bool Ok = StellarSave::Write(Path, Context(), P->CaptureSave(), Path == RecoveredSavePath, OutError);
	if (Ok && Path == RecoveredSavePath)
		RecoveredSavePath.Reset();
	return Ok;
}

bool UAstronautSaves::LoadFrom(const FString &Path, FString &OutError)
{
	if (IsPending())
	{
		OutError = TEXT("save/load already in progress");
		return false;
	}
	Pawn()->Excavation->Cancel();
	Pawn()->RobotProgram->Cancel();
	FWorldSaveResult Result = StellarSave::Read(Path, Context());
	OutError = Result.Error;
	if (!Result.bSuccess)
		return false;
	RecoveredSavePath = Result.bRecovered ? Path : FString();
	AAstronautPawn *P = Pawn();
	P->ApplyLoaded(*Result.Data);
	if (Result.bRecovered)
		P->Toast(TEXT("Recovered the previous save from .bak"));
	return true;
}

bool UAstronautSaves::BeginSaveTo(const FString &Path)
{
	if (IsPending())
		return false;
	Pawn()->Excavation->Cancel();
	Pawn()->RobotProgram->Cancel();
	PendingIOPath = Path;
	bLastIOSuccess = false;
	bQueuedSave = true;
	return true;
}

bool UAstronautSaves::BeginLoadFrom(const FString &Path)
{
	if (IsPending())
		return false;
	Pawn()->Excavation->Cancel();
	Pawn()->RobotProgram->Cancel();
	PendingIOPath = Path;
	bLastIOSuccess = false;
	LoadJob = Async(EAsyncExecution::ThreadPool, [C = Context(), Path]() { return StellarSave::Read(Path, C); });
	return true;
}

void UAstronautSaves::Poll()
{
	AAstronautPawn *P = Pawn();
	APlanetTerrainActor *Terrain = P->Terrain;
	// Road beds still waiting to be graded are part of the world being saved: wait for them too.
	if (bQueuedSave && !Terrain->IsEditPending() && !P->Planet->GetStructures()->IsGradingPending())
	{
		bQueuedSave = false;
		FWorldSaveData D = P->CaptureSave();
		SaveJob = Async(EAsyncExecution::ThreadPool,
						[D = MoveTemp(D), C = Context(), Path = PendingIOPath, Keep = PendingIOPath == RecoveredSavePath]() mutable {
							FWorldSaveResult R;
							R.bSuccess = StellarSave::Write(Path, C, MoveTemp(D), Keep, R.Error);
							return R;
						});
	}
	if (SaveJob.IsValid() && SaveJob.IsReady())
	{
		const FWorldSaveResult R = SaveJob.Get();
		SaveJob.Reset();
		bLastIOSuccess = R.bSuccess;
		if (R.bSuccess && PendingIOPath == RecoveredSavePath)
			RecoveredSavePath.Reset();
		P->Toast(R.bSuccess ? TEXT("Saved") : TEXT("Save failed: ") + R.Error, R.bSuccess ? FLinearColor(.6f, 1, .6f) : FLinearColor(1, .3f, .3f));
	}
	// Await terrain idle without blocking a frame; input is held while an async load is pending.
	if (LoadJob.IsValid() && LoadJob.IsReady() && !Terrain->IsJobRunning() && !Terrain->IsEditPending())
	{
		FWorldSaveResult R = LoadJob.Get();
		LoadJob.Reset();
		bLastIOSuccess = R.bSuccess;
		if (R.bSuccess)
		{
			RecoveredSavePath = R.bRecovered ? PendingIOPath : FString();
			P->ApplyLoaded(*R.Data);
			P->Toast(R.bRecovered ? TEXT("Loaded backup") : TEXT("Loaded"), FLinearColor(.6f, 1, .6f));
		}
		else
			P->Toast(TEXT("Load failed: ") + R.Error, FLinearColor(1, .3f, .3f));
	}
}

void UAstronautSaves::Finish()
{
	AAstronautPawn *P = Pawn();
	if (bQueuedSave && P->Terrain)
	{
		P->Terrain->FlushEdits();
		Poll();
	}
	if (SaveJob.IsValid())
		SaveJob.Wait();
	if (LoadJob.IsValid())
		LoadJob.Wait();
}
