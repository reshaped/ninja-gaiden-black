#include <stdio.h>
#include <stdlib.h>
#include "libcmt/mtdll.h"
#include "libcmt/stdio/stream.h"

// close every open stream but the standard ones, and free those past _iob. it
// returns how many closed without error
int _fcloseall(void)
{
    int count = 0;
    int i;

    _lock(_IOB_SCAN_LOCK);

    __try {
        for (i = STANDARD_STREAMS; i < _nstream; i++) {
            if (__piob[i] != NULL) {
                if (STREAM_IS_OPEN((FILE *)__piob[i])) {
                    if (fclose(__piob[i]) != EOF) {
                        count++;
                    }
                }

                if (i >= _IOB_ENTRIES) {
                    free(__piob[i]);
                    __piob[i] = NULL;
                }
            }
        }
    } __finally {
        _unlock(_IOB_SCAN_LOCK);
    }

    return count;
}
