#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

/**
 * Every key, button and mouse read the astronaut makes goes through here, so that moving to
 * Enhanced Input later means changing one place. A thin view over the player controller; it
 * reads nothing when there is no controller.
 */
struct FPlayerKeys
{
	APlayerController *PC = nullptr;

	explicit FPlayerKeys(APlayerController *InPC) : PC(InPC) {}

	bool Down(const FKey &Key) const { return PC != nullptr && PC->IsInputKeyDown(Key); }
	bool Pressed(const FKey &Key) const { return PC != nullptr && PC->WasInputKeyJustPressed(Key); }

	/** +1 while Plus is held, -1 while Minus is, 0 for both or neither. */
	double Axis(const FKey &Plus, const FKey &Minus) const { return (Down(Plus) ? 1.0 : 0.0) - (Down(Minus) ? 1.0 : 0.0); }

	bool Ctrl() const { return Down(EKeys::LeftControl) || Down(EKeys::RightControl); }
	bool Shift() const { return Down(EKeys::LeftShift) || Down(EKeys::RightShift); }
	/** Movement boosts read only the left Shift (the right one is free for other bindings). */
	bool Boost() const { return Down(EKeys::LeftShift); }
	/** Fly or swim down: left Ctrl or C. */
	bool Descend() const { return Down(EKeys::LeftControl) || Down(EKeys::C); }

	/** +1 for a wheel step up this frame, -1 for down. */
	int32 Wheel() const { return (Pressed(EKeys::MouseScrollUp) ? 1 : 0) - (Pressed(EKeys::MouseScrollDown) ? 1 : 0); }

	FVector2D MouseDelta() const
	{
		float Dx = 0, Dy = 0;
		if (PC != nullptr)
			PC->GetInputMouseDelta(Dx, Dy);
		return FVector2D(Dx, Dy);
	}

	/** The OS cursor is showing (released with Escape, or the planning view). */
	bool CursorShown() const { return PC != nullptr && PC->bShowMouseCursor; }
};
