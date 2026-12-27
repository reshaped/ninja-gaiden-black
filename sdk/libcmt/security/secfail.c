#include <excpt.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include "libcmt/internal.h"
#include "libcmt/security/secfail/text.inc"

// the most characters of the program's line, with the separator after it
#define MAX_PROGRAM_LINE 60

// nothing sets it
_secerr_handler_func user_handler;

void __cdecl __security_error_handler(int code, void *data)
{
    if (user_handler) {
        __try {
            user_handler(code, data);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    } else {
        char program_name[MAX_PATH + 1];
        char *name;
        char *message;
        const char *heading;
        const char *body;
        size_t texts_size;

        switch (code) {
        case _SECERR_BUFFER_OVERRUN:
            heading = BUFFER_OVERRUN_HEADING_TEXT;
            body = BUFFER_OVERRUN_BODY_TEXT;
            texts_size = sizeof(BUFFER_OVERRUN_HEADING_TEXT) +
                         sizeof(BUFFER_OVERRUN_BODY_TEXT);
            break;
        default:
            heading = UNKNOWN_FAILURE_HEADING_TEXT;
            body = UNKNOWN_FAILURE_BODY_TEXT;
            texts_size = sizeof(UNKNOWN_FAILURE_HEADING_TEXT) +
                         sizeof(UNKNOWN_FAILURE_BODY_TEXT);
            break;
        }

        // @hack redundant: a NUL at program_name's end, which nothing reads
        program_name[MAX_PATH] = '\0';
        strcpy(program_name, UNKNOWN_PROGRAM_NAME_TEXT);

        // @hack redundant: UNKNOWN_PROGRAM_NAME_TEXT fits in program_name, so
        // the extra name buffer and truncation are unnecessary
        name = program_name;
        if (sizeof(PROGRAM_LABEL_TEXT) - 1 + strlen(program_name) +
                sizeof(SEPARATOR_TEXT) - 1 >
            MAX_PROGRAM_LINE) {
            name += sizeof(PROGRAM_LABEL_TEXT) - 1 + strlen(program_name) +
                    sizeof(SEPARATOR_TEXT) - 1 - MAX_PROGRAM_LINE;
            strncpy(name, CUT_MARK_TEXT, sizeof(CUT_MARK_TEXT) - 1);
        }

        // the heading, body, both separators, label, name and one NUL
        message = _alloca(texts_size - 1 + 2 * (sizeof(SEPARATOR_TEXT) - 1) +
                          sizeof(PROGRAM_LABEL_TEXT) - 1 + strlen(name));
        strcpy(message, heading);
        strcat(message, SEPARATOR_TEXT);
        strcat(message, PROGRAM_LABEL_TEXT);
        strcat(message, name);
        strcat(message, SEPARATOR_TEXT);
        strcat(message, body);
        // @bug logic: nothing shows message, so the program ends in silence
    }

    _exit(SECURITY_FAILURE_EXIT_CODE);
}
