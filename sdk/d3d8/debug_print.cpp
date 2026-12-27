// Direct3D debugger output

#include <stdarg.h>
#include <stdio.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/section.h"

// the characters a message has room for, its terminating zero among them
#define DEBUG_MESSAGE_SIZE 0x104

void d3d_debug_print(const char *format, ...)
{
    char message[DEBUG_MESSAGE_SIZE];
    va_list arguments;
    va_start(arguments, format);
    // @bug memory: formatted text of DEBUG_MESSAGE_SIZE characters or more
    // fills message with no terminating zero, and DbgPrint reads on past
    // its end. the library's own messages are all shorter
    _vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);
    // @bug memory: message is DbgPrint's format, so a % in it reads an argument
    // that was never passed
    DbgPrint(message);
}
