// AIXD reads an AIX file from a stream joint and routes packets to one output
// joint per track. it treats other input as a single ADX track. see <sj.h>
#ifndef ADX_AIXD_H
#define ADX_AIXD_H

#include <sj.h>

#define AIXD_OBJ_MAX 4 // the demultiplexers in use at once
// the entries AixHeader has room for. nothing tests a file's counts, and one
// with more writes past its array
#define AIXD_TRACK_MAX 32
#define AIXD_SEGMENT_MAX 360
#define AIXD_UNK_MAX 4
#define AIXD_HEADER_BYTES 0x1800 // only accepted header size

// a demultiplexer's states
#define AIXD_STAT_STOP 0
// reading the header. an input under AIXD_HEADER_BYTES, even an ADX file,
// leaves it here, unreported. so does a header that doesn't end in its mark
#define AIXD_STAT_HEADER 1
#define AIXD_STAT_EXEC 2 // sending packets
// past the end packet. an ADX file has none, and never gets here
#define AIXD_STAT_END 3
// a bad header or packet, which is reported. reset sji before using it again
#define AIXD_STAT_ERROR 4

typedef struct AixTrack {
    signed char nch;
    int sfreq;
    int unk_08;
    int unk_0c;
} AixTrack;

// a part of the file that a player can repeat. ofst and size are in bytes
typedef struct AixSegment {
    int ofst;
    int size;
    // copied from the file's header. nothing reads these two
    int unk_08;
    int unk_0c;
} AixSegment;

// an entry of the table between the segments and tracks. nothing reads it
typedef struct AixUnk8 {
    // copied from the file's header, or 0, 1, 0 and 0 for an ADX file
    short unk_0;
    short unk_2;
    short unk_4;
    short unk_6;
} AixUnk8;

// a file's header, unpacked. for an ADX file it holds one segment and one
// track, each all 0
typedef struct AixHeader {
    // copied from the file's header. nothing reads these four
    char unk_00;
    char unk_01;
    int unk_04;
    float unk_08;
    signed char ntrack;
    AixTrack track[AIXD_TRACK_MAX];
    int nsegment;
    AixSegment segment[AIXD_SEGMENT_MAX];
    int nunk;
    AixUnk8 unk[AIXD_UNK_MAX];
} AixHeader;

// a demultiplexer
typedef struct Aixd {
    char used;
    signed char stat; // an AIXD_STAT_ state
    signed char nout; // the joints of sjo
    char pause; // nonzero to send nothing
    char loop; // nonzero to go on past an end packet while there is data
    int total; // the bytes taken from sji since the start. nothing reads it
    // set to 0. nothing reads these two
    int unk_0c;
    int unk_10;
    int unk_14;
    int unk_18;
    SJ_OBJ *sji;
    SJ_OBJ *sjo[AIXD_TRACK_MAX];
    AixHeader header;
    int is_adx; // 1 for an input that isn't AIX
} Aixd;

#ifdef __cplusplus
extern "C" {
#endif

// tell ADX's error function of msg
void AIXD_Error(const char *msg);
// set AIXD up, and shut it down. pairs nest. the first AIXD_Init and the last
// AIXD_Finish free every demultiplexer
void AIXD_Init(void);
void AIXD_Finish(void);
// create a stopped demultiplexer with at most AIXD_TRACK_MAX outputs. a packet
// for a track outside sjo[0..ntrack-1] fails the demultiplexer. pass a null sji
// to supply input later with AIXD_SetInSj. return null if all demultiplexers
// are busy
Aixd *AIXD_Create(int ntrack, SJ_OBJ *sji, SJ_OBJ **sjo);
// free the demultiplexer. a null aixd is ignored
void AIXD_Destroy(Aixd *aixd);
// start on a file. sji must give its header and each packet in one chunk
void AIXD_Start(Aixd *aixd);
void AIXD_Stop(Aixd *aixd);
// return the demultiplexer's AIXD_STAT_ state
int AIXD_GetStat(Aixd *aixd);
// each sets the field it names
void AIXD_SetInSj(Aixd *aixd, SJ_OBJ *sji);
void AIXD_SetPause(Aixd *aixd, int sw);
void AIXD_SetLoop(Aixd *aixd, int sw);
// advance each demultiplexer by reading the header or forwarding data. each AIX
// pass sends up to ntrack packets. a packet can request a second pass. if a
// track has no room, the next packet waits
void AIXD_ExecServer(void);

// what the file's header gives, once the state is AIXD_STAT_EXEC
int AIXD_GetNumTracks(Aixd *aixd);
int AIXD_GetSfreq(Aixd *aixd, int track);
int AIXD_GetNumChan(Aixd *aixd, int track);
int AIXD_GetNumSegments(Aixd *aixd);
// report the selected segment's offset and length. either output may be null
void AIXD_GetSegment(Aixd *aixd, int no, int *ofst, int *size);
// return 1 for an input that isn't AIX, whose bytes all go to sjo[0]
int AIXD_IsAdx(Aixd *aixd);

#ifdef __cplusplus
}
#endif

#endif
