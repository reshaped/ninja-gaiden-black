#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include "libcmt/stdio/stream.h"

// close stream, whose lock the caller holds. it returns 0, or EOF where stream
// isn't open, its flush fails or its handle won't close. stream is closed
// either way
int _fclose_lk(FILE *stream)
{
    int result = EOF;

    if (STREAM_IS_OPEN(stream)) {
        result = _flush(stream);
        _freebuf(stream);

        if (_close(stream->_file) < 0) {
            result = EOF;
        } else if (stream->_tmpfname != NULL) {
            free(stream->_tmpfname);
            stream->_tmpfname = NULL;
        }
    }

    stream->_flag = 0;
    return result;
}

// it returns EOF for a string stream, which it only marks closed
int fclose(FILE *stream)
{
    int result = EOF;

    if (stream->_flag & _IOSTRG) {
        stream->_flag = 0;
    } else {
        _lock_file(stream);
        __try {
            result = _fclose_lk(stream);
        } __finally {
            _unlock_file(stream);
        }
    }

    return result;
}
