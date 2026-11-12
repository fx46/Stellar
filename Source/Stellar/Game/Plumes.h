#pragma once

#include "CoreMinimal.h"
#include "Game/StandIns.h"

class AActor;
class USceneComponent;
class UInstancedStaticMeshComponent;

/**
 * Smoke and dust plumes (moodboard images 8, 9, 11: heavy machines, worn and smoking).
 *
 * A plume is one instanced component of identical camera-facing puffs at the emitter. The whole
 * life of each puff runs in the M_SmokeHQ shader: its age comes from the time and the instance's
 * random number, and the vertex shader lifts, drifts, grows and turns it to face the camera, so
 * nothing ticks on the CPU and a plume is one draw. Puffs are lit from the sky atmosphere's sun
 * illuminance, so they take the golden-hour colour and darken after sunset.
 */
namespace Plumes
{
	/**
	 * Adds a plume under Parent (a stand-in's frame: X forward, Z up, metres). WindWorld is the
	 * prevailing wind's direction in world space (unit), shared by every plume.
	 */
	STELLAR_API UInstancedStaticMeshComponent *Add(AActor *Owner, USceneComponent *Parent, const FKit::FPlume &Plume, const FVector &WindWorld);
} // namespace Plumes
