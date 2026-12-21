#ifndef __GL_VEHICLEVIEW_H
#define __GL_VEHICLEVIEW_H

// [DoomZ vehicle view] Per-pass state for cabin windows bound to a live vehicle.
//
// A VehicleViewpoint (a SkyViewpoint subclass defined in game DECORATE) is placed
// at a fixed anchor inside a remote cabin. Its angle is the cabin's forward
// direction. Skybox Pickers send cabin window sectors to it as usual. Args:
//   0 vehicle TID, resolved each time the window is drawn (0 = unbound)
//   1 exterior group TID hidden with the vehicle in this pass (0 = none)
//   2 vertical eye offset in map units, added after the cabin offset
//   3 flags, see VVF_*
//   4 cabin-to-vehicle scale in percent (0 = 100)
// Args replicate to clients with SetThingSpecial and in full updates.

class AActor;

enum
{
	VVF_SHOWOWN = 1,	// do not hide the bound vehicle (mirror or comparison runs)
	VVF_CENTRE = 2,		// ignore the viewer's cabin offset: eye at vehicle origin + arg 2
};

struct DZVehicleViewPass
{
	AActor *excludeActor;	// owning vehicle hidden in this pass, or NULL
	int excludeGroup;		// attached-visual TID hidden in this pass, or 0
	AActor *vehicle;		// bound vehicle of the innermost vehicle pass, or NULL
};

extern DZVehicleViewPass dz_vvpass;

// Per-frame counters, reset in RenderView.
extern int dz_vv_scenes;		// DrawScene calls (main view plus every portal world draw)
extern int dz_vv_skypasses;		// skybox portal passes of any kind
extern int dz_vv_vpasses;		// vehicle-bound passes
extern int dz_vv_hidden;		// actors skipped by owner exclusion

#endif
