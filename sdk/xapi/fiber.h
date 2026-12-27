// fiber state and per-thread pointers to the running fiber and the original
// thread fiber
#ifndef XAPI_FIBER_H
#define XAPI_FIBER_H

// CreateFiber places this record at the top of the new fiber's stack
typedef struct XapiFiber {
    void *parameter; // what the fiber's routine is passed
    void *stack_base; // the stack's top, which it grows down from
    void *stack_limit; // its bottom, or null for a thread's own fiber
    void *stack_pointer; // saved as the fiber stops running
} XapiFiber;

#ifdef __cplusplus
extern "C" {
#endif

// the running fiber, or null before ConvertThreadToFiber
extern __declspec(thread) XapiFiber *XapiCurrentFiber;
// the fiber ConvertThreadToFiber makes of the thread
extern __declspec(thread) XapiFiber XapiThreadFiber;

#ifdef __cplusplus
}
#endif

#endif
