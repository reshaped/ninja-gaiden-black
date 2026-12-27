// _inconsistency and the unhandled exception filter both call terminate
#ifndef LIBCMT_EH_HOOKS_H
#define LIBCMT_EH_HOOKS_H

// end the program over tables, records or memory that fail the runtime's
// tests. it never returns
void __cdecl _inconsistency(void);

// install the filter of last resort. the filter ends the program for a throw
// that nothing catches, and leaves any other exception to the filter it
// replaces. this is run as a C initializer, and returns 0
int __cdecl __CxxSetUnhandledExceptionFilter(void);
// put back the filter that __CxxSetUnhandledExceptionFilter replaced
void __cdecl __CxxRestoreUnhandledExceptionFilter(void);

#endif
