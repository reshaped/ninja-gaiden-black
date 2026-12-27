#include <string.h>
#include "file/install.h"
#include "file/slots.h"
#include "file/install_read/text.inc"

// the record's file is read here whole, whatever its size. the game writes
// sizeof(InstallRecord) bytes
char install_record_buffer[0x810];

void install_record_read(char *buffer, unsigned long length)
{
    int number = file_open_read(INSTALL_RECORD_PATH_TEXT);
    if (number >= 1) {
        file_read(number, install_record_buffer, file_size(number));
        file_close(number);
        memcpy(buffer, install_record_buffer, length);
    } else {
        memset(buffer, 0, length);
        install_record_write(buffer, length);
    }
}
