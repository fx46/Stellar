#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Async/Future.h"
#include "Game/WorldSave.h"
#include "AstronautSaves.generated.h"

class AAstronautPawn;

/**
 * Saving and loading the world from the astronaut (Ctrl+S / Ctrl+L, and the automation API):
 * synchronous helpers for scripts and tests, and asynchronous saves and loads that serialize,
 * compress, write and validate on workers. What goes into a save, and how a loaded save is
 * applied, is the pawn's (AAstronautPawn::CaptureSave / ApplyLoaded); this component runs the
 * transaction and remembers a save that had to be recovered from its backup.
 */
UCLASS()
class STELLAR_API UAstronautSaves : public UActorComponent
{
	GENERATED_BODY()

public:
	UAstronautSaves();

	/** The game's save slot. */
	FString SavePath() const;

	/** Ctrl+S / Ctrl+L: refused while airborne in the walking view. */
	void SaveGame();
	void LoadGame();

	bool SaveTo(const FString &Path, FString &OutError);
	bool LoadFrom(const FString &Path, FString &OutError);
	bool BeginSaveTo(const FString &Path);
	bool BeginLoadFrom(const FString &Path);

	bool LastSucceeded() const { return bLastIOSuccess; }
	bool IsPending() const { return bQueuedSave || SaveJob.IsValid() || LoadJob.IsValid(); }
	/** An asynchronous load is reading (input is held until it is applied). */
	bool IsLoading() const { return LoadJob.IsValid(); }

	/** Start a queued save once edits settle; finish completed jobs (every frame). */
	void Poll();
	/** Ending play: write a queued save and wait for running jobs. */
	void Finish();

private:
	AAstronautPawn *Pawn() const;
	FWorldSaveContext Context() const;

	FString RecoveredSavePath;
	FString PendingIOPath;
	bool bQueuedSave = false;
	bool bLastIOSuccess = true;
	TFuture<FWorldSaveResult> SaveJob, LoadJob;
};
