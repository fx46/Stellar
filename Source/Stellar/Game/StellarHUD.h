#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "StellarHUD.generated.h"

class AStellarWorld;
class AAstronautPawn;

struct FStellarHudRow
{
	FString Text;
	FLinearColor Color = FLinearColor(.78f, .84f, .83f);
};

struct FStellarHudCardLayout
{
	TArray<FStellarHudRow> Source, Lines;
	float Width = 0, Scale = 0;
	int32 MaxLines = 0;
};

/** Restrained industrial instruments, with bounded sidebars and a clear view of the work. */
UCLASS()
class STELLAR_API AStellarHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void Label(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f);
	TArray<FString> Wrap(const FString& Text, float Width, float Scale) const;
	float Card(const FString& Title, float X, float Y, float Width, const TArray<FStellarHudRow>& Rows,
		const FLinearColor& Accent, int32 MaxLines = 12);
	void Meter(float X, float Y, float Width, double Fraction, const FLinearColor& Color);
	void DrawCutPreview(const AAstronautPawn* P);
	void DrawNetworkOverlay(const AAstronautPawn* P);
	void DrawFloorPreview(const AAstronautPawn* P);
	void DrawSpanPreview(const AAstronautPawn* P);
	void RefreshPlanning(const AAstronautPawn* P, const AStellarWorld* W);

	float UiScale = 1.f;
	/** Reused by draw order; the number of cards is bounded, regardless of changing labels. */
	TArray<FStellarHudCardLayout> CardLayouts;
	int32 CardAt = 0;
	int32 ReadoutPage = 0;
	double NextPlanningAt = 0, NextPerfAt = 0;
	uint32 CachedSelected = MAX_uint32;
	TArray<FStellarHudRow> StockRows, FleetRows, SelectedRows, PerfRows;
	/** Only collected while the optional performance instrument is visible. */
	TArray<float> Frames;
	int32 FrameAt = 0;
};
