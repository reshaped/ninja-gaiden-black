// XAPI startup and the title heap
#ifndef XAPI_INIT_H
#define XAPI_INIT_H
#include <xboxkrnl.h>

#define XAPI_DASHBOARD_TITLE_ID 0xfffe0000

// the XALLOC_ATTRIBUTES of the buffers XAPI takes from XMemAllocDefault: memory
// of the title's heap, under the allocator id 0x83
#define XAPI_ALLOC_ATTRIBUTES 0x24830000

#ifdef __cplusplus
extern "C" {
#endif

extern void *XapiProcessHeap; // null until XapiInitProcess makes it
// registers XAPI's shutdown routine, which lets the hard disk end the request
// under way and puts the kernel's code segment back
extern HAL_SHUTDOWN_REGISTRATION XapiShutdownNotificationRegistration;

// ready the title before main: its heap, its shutdown routine, the automatic
// power-down, D:, and the hard disk's drives as the image's init_flags ask. it
// boots to the dashboard when the heap, the hard disk or a drive fails, or when
// the parental control refuses the title. it doesn't return when it launches
// the title's update
void __stdcall XapiInitProcess(void);
// reboot into the dashboard with an LD_LAUNCH_DASHBOARD. reason is an
// XLD_LAUNCH_DASHBOARD_ value. when the title is the dashboard, it reboots to
// the firmware's fatal error instead. it returns only when the launch fails
void __stdcall XapiBootToDash(unsigned long reason, unsigned long parameter_1,
                              unsigned long parameter_2);

// run C runtime initializers before _cinit. this function and _cinit drop
// initializer errors
void __stdcall _rtinit(void);
// run the C initializers followed by the title's C++ initializers
void __stdcall _cinit(void);

// start the timer of the automatic power-down. as it runs out, the console
// turns off if its owner's setting asks for that
void __stdcall XapiInitAutoPowerDown(void);

#ifdef __cplusplus
}
#endif

#endif
