// MPEG start code classification

#include "sofdec/mps/mps.h"

// the last byte of a start code. a packet's is its stream id
#define END_CODE_BYTE 0xb9
#define PACK_CODE_BYTE 0xba
#define SYSTEM_CODE_BYTE 0xbb

int MPSDEL_CheckDelim(const unsigned char *data)
{
    if (data[0] == 0 && data[1] == 0 && data[2] == 1) {
        switch (data[3]) {
        case END_CODE_BYTE:
            return MPS_END;
        case PACK_CODE_BYTE:
            return MPS_PACK;
        case SYSTEM_CODE_BYTE:
            return MPS_SYSTEM;
        default:
            if (data[3] >= MPS_STREAM_FIRST) {
                return MPS_PACKET;
            }
            break;
        }
    }
    return 0;
}
