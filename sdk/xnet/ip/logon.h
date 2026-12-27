// the challenge from the logon server to a logon, and the answer from the
// logon. logon_poll works the challenge out
#ifndef XNET_IP_LOGON_H
#define XNET_IP_LOGON_H
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

#include "xboxkrnl/crypto.h"
#include "xnet/ip/keyex.h"

#define CDROM_SECTOR_SIZE 0x800

// the answer, as SEC_MSG_CHALLENGE_ANSWER carries it
#pragma pack(push, 1)
struct XnLogonAnswer {
    union {
        // the SHA-1 digest of the sector from hash_offset to its end, or zeros
        // where hash_offset lies past the sector
        BYTE hash[XC_SERVICE_DIGEST_SIZE];
        // in place of hash when the sector's read failed
        struct {
            BYTE error; // LOGON_ANSWER_READ_FAILED
            NTSTATUS status; // the read's status
        };
    };
    // the bytes from data_offset, or zeros if they would pass the sector
    BYTE sector_data[20];
    // what the code computed. its first byte is LOGON_ANSWER_BAD_SIGNATURE
    // where the code's signature failed
    BYTE code_output[0x100];
};
#pragma pack(pop)

#define LOGON_ANSWER_BAD_SIGNATURE 'S'
#define LOGON_ANSWER_READ_FAILED 'E'

// the challenge, and logon_poll's work on it. the logon server sends the part
// up to the end of the code
struct XnLogonChallenge {
    XnSecMsgHeader header; // its length says where the code ends
    // the disc's sector to answer for. with 0 the answer is for zeros
    DWORD sector;
    WORD hash_offset; // where in the sector hash begins
    WORD data_offset; // where in the sector sector_data begins
    BYTE unk_c[0x10]; // nothing reads it
    // the code's signature, which the code writes its output over
    BYTE signature[0x100];
    // the server's code. logon_poll runs it, then reads the sector over it
    BYTE code[CDROM_SECTOR_SIZE];
    BYTE unk_91c[4]; // cleared with the answer. nothing reads it
    XnLogonAnswer answer;
    IO_STATUS_BLOCK io_status; // of the sector's read
    // the disc's device, referenced while the read runs, or null
    void *device;
};

#endif
