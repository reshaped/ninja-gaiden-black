// 3D listener and source settings, including I3DL2. dwFlags records changes
// since the last update. dwWorkedOut remembers every value computed at least
// once
#ifndef DSOUND_DS3D_H
#define DSOUND_DS3D_H
#include <d3d8types.h>
#include <dsound.h>
#include <windef.h>
#include <winnt.h>

// a listener's bits. a source's lie above them, so one word can hold both
#define LISTENER_POSITION 0x1
#define LISTENER_VELOCITY 0x2
#define LISTENER_ORIENTATION 0x4
#define LISTENER_DISTANCE_FACTOR 0x8
#define LISTENER_ROLLOFF_FACTOR 0x10
#define LISTENER_DOPPLER_FACTOR 0x20
#define LISTENER_RIGHT 0x40 // vOrientRight, which the library works out
#define LISTENER_INPUTS 0x3f // what the title sets
#define LISTENER_ALL 0x7f

// a source's bits. from SOURCE_DIRECTION on, they mark what is worked out
#define SOURCE_POSITION 0x10000
#define SOURCE_VELOCITY 0x20000
#define SOURCE_CONE_ANGLES 0x40000 // the inside and the outside angle
#define SOURCE_CONE_ORIENTATION 0x80000
#define SOURCE_CONE_OUTSIDE_VOLUME 0x100000
#define SOURCE_DISTANCES 0x200000 // the minimum and the maximum
#define SOURCE_MODE 0x400000
#define SOURCE_DISTANCE_FACTOR 0x800000
#define SOURCE_ROLLOFF_FACTOR 0x1000000
#define SOURCE_DOPPLER_FACTOR 0x2000000
#define SOURCE_OUTPUT 0x4000000 // dwOutputFlags
#define SOURCE_DIRECTION 0x8000000
#define SOURCE_DISTANCE 0x10000000 // flDistance
#define SOURCE_ANGLES 0x20000000 // the azimuth and the elevation
#define SOURCE_CONE_ANGLE 0x40000000
#define SOURCE_DOPPLER_VELOCITY 0x80000000
#define SOURCE_INPUTS 0x7ff0000 // what the title and the library set
#define SOURCE_ALL 0xffff0000

// Source3d's dwOutputFlags
#define OUTPUT_REAR 0x1 // pan between the front and the rear speakers
// DSMIXBIN_FRONT_CENTER is the voice's fifth mix bin, and takes a share
#define OUTPUT_CENTER 0x2
#define OUTPUT_MUTE_AT_MAX 0x4 // silent from the maximum distance on

// Results3d's dwFlags
#define RESULT_DISTANCE_VOLUME 0x1
#define RESULT_CONE_VOLUME 0x2
#define RESULT_FRONT_BACK_VOLUME 0x4
#define RESULT_CENTER_VOLUME 0x8
#define RESULT_I3DL2_LEVELS 0x10
#define RESULT_DOPPLER_PITCH 0x20
#define RESULT_ANGLES 0x40
#define RESULT_FILTERS 0x80

// the members from vPosition to flDopplerFactor are DS3DLISTENER's
struct Listener3d {
    DWORD dwFlags; // LISTENER_ bits
    DWORD dwWorkedOut; // LISTENER_RIGHT, or 0
    D3DVECTOR vPosition;
    D3DVECTOR vVelocity;
    D3DVECTOR vOrientFront;
    D3DVECTOR vOrientTop;
    FLOAT flDistanceFactor;
    FLOAT flRolloffFactor;
    FLOAT flDopplerFactor;
    D3DVECTOR vOrientRight;
};

// a bit for each member of I3dl2Listener3d after dwFlags, in their order. a
// source's levels depend on these two
#define I3DL2_LISTENER_ROOM_ROLLOFF 0x4
#define I3DL2_LISTENER_HF_REFERENCE 0x800
#define I3DL2_LISTENER_ALL 0xfff

// the members after dwFlags are DSI3DL2LISTENER's
struct I3dl2Listener3d {
    DWORD dwFlags; // I3DL2_LISTENER_ bits
    LONG lRoom;
    LONG lRoomHF;
    FLOAT flRoomRolloffFactor;
    FLOAT flDecayTime;
    FLOAT flDecayHFRatio;
    LONG lReflections;
    FLOAT flReflectionsDelay;
    LONG lReverb;
    FLOAT flReverbDelay;
    FLOAT flDiffusion;
    FLOAT flDensity;
    FLOAT flHFReference;
};

// I3dl2Source3d's dwFlags until first applied. nothing sets a bit after that
#define I3DL2_SOURCE_ALL 0x7f0000

// the members after dwFlags are DSI3DL2BUFFER's
struct I3dl2Source3d {
    DWORD dwFlags; // I3DL2_SOURCE_ALL, or 0 once applied
    LONG lDirect;
    LONG lDirectHF;
    LONG lRoom;
    LONG lRoomHF;
    FLOAT flRoomRolloffFactor;
    LONG lObstructionHF;
    FLOAT flObstructionLFRatio;
    LONG lOcclusionHF;
    FLOAT flOcclusionLFRatio;
};

// the members from vPosition to flDopplerFactor are DS3DBUFFER's. those from
// vDirection on are worked out against the listener. the angles are estimates,
// exact at multiples of 45 degrees, or of 180 for flConeAngle
struct Source3d {
    DWORD dwFlags; // SOURCE_ bits
    DWORD dwWorkedOut; // SOURCE_ bits from SOURCE_DIRECTION on
    D3DVECTOR vPosition;
    D3DVECTOR vVelocity;
    DWORD dwInsideConeAngle;
    DWORD dwOutsideConeAngle;
    D3DVECTOR vConeOrientation;
    LONG lConeOutsideVolume;
    FLOAT flMinDistance;
    FLOAT flMaxDistance;
    DWORD dwMode;
    FLOAT flDistanceFactor;
    FLOAT flRolloffFactor;
    FLOAT flDopplerFactor;
    // optional amplitudes from minimum to maximum distance. this build leaves
    // the pointer null and uses the standard rolloff
    const FLOAT *pflRolloffCurve;
    DWORD dwRolloffCurveCount;
    DWORD dwOutputFlags; // OUTPUT_ bits
    D3DVECTOR vDirection; // unit vector from listener to source, or zero
    float flDistance;
    float flDopplerVelocity; // distance units/s, positive moving away
    // in degrees, up to 360: the narrowest cone about vConeOrientation that
    // holds the listener
    float flConeAngle;
    float flAzimuth; // in degrees, -180 to 180, 0 ahead and negative left
    float flElevation; // in degrees, -90 to 90, positive up
};

// what a DSBCAPS_CTRL3D voice allocates
struct Voice3d {
    Source3d Source;
    I3dl2Source3d I3dl2;
};

// what the listener hears of a source. volumes and levels are in hundredths of
// a decibel, and the voice adds them to its own
struct Results3d {
    DWORD dwFlags; // RESULT_ bits
    LONG lDistanceVolume;
    LONG lConeVolume;
    LONG lFrontVolume; // 0 without OUTPUT_REAR
    LONG lBackVolume; // DSBVOLUME_MIN without OUTPUT_REAR
    // both are 0 without OUTPUT_CENTER
    LONG lFrontPairVolume; // what the front pair loses to the center
    LONG lCenterVolume; // DSMIXBIN_FRONT_CENTER's
    // I3DL2's direct path, and its path through the room
    LONG lDirectLevel;
    LONG lRoomLevel;
    LONG lDopplerPitch; // in 4096ths of an octave
    // the source's angles, which choose its HRIRs
    float flAzimuth;
    float flElevation;
    // 16-bit low-pass coefficients for the same two paths. with OUTPUT_CENTER,
    // the room's is a copy of the direct path's
    LONG lDirectFilter;
    LONG lRoomFilter;
};

// what the listener starts with. a head-relative source's angles are always
// measured against these axes
extern DS3DLISTENER default_3d_listener;

// call DirectSoundUseFullHRTF before either calculation unless the source uses
// DS3DMODE_DISABLE (unchecked). each step marks changed values in dwFlags on
// the corresponding record. clear the flags after applying the changes.
//
// update listener and source geometry. pSource may be null
void dsound_calculate_3d_geometry(Listener3d *pListener, Source3d *pSource);
// update *pResults from the geometry. DS3DMODE_DISABLE zeroes the affected
// volumes, Doppler pitch, angles, levels and filters. if either I3DL2 pointer
// is null, leave the I3DL2 levels and filters unchanged
void dsound_calculate_3d(const Listener3d *pListener, const Source3d *pSource,
                         const I3dl2Listener3d *pI3dl2Listener,
                         const I3dl2Source3d *pI3dl2Source,
                         Results3d *pResults);

#endif
