// sprintf and sscanf build a temporary FILE over the caller's string and mark
// it _IOSTRG. these stack-local streams need no lock
//
// other streams have a lock acquired through _lock_file or _lock_file2. the
// remaining helpers expect their caller to hold it
#ifndef LIBCMT_STDIO_STREAM_H
#define LIBCMT_STDIO_STREAM_H
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

// extra FILE._flag bits beyond <stdio.h>. the game sets only _IOCTRLZ, which
// goes unused
#define _IOYOURBUF 0x0100 // the buffer is the caller's, not the runtime's
#define _IOSETVBUF 0x0400 // the buffer's size was set, so _filbuf keeps it
#define _IOCTRLZ 0x2000 // a read of a text file has met its CTRL-Z
#define _IOCOMMIT 0x4000 // _fflush_lk commits each flush that succeeds

// whether s is open to read, to write or both
#define STREAM_IS_OPEN(s) ((s)->_flag & (_IOREAD | _IOWRT | _IORW))
// whether s has a buffer. under _IONBF it is only two bytes of s's _charbuf
#define STREAM_HAS_BUFFER(s) ((s)->_flag & (_IOMYBUF | _IONBF | _IOYOURBUF))
// whether s has a buffer other than its _charbuf. an unbuffered stream has
// none, and writes each character as it is put
#define STREAM_IS_BUFFERED(s) ((s)->_flag & (_IOMYBUF | _IOYOURBUF))

// stdin, stdout and stderr, the first entries of _iob
#define STANDARD_STREAMS 3

#define _INTERNAL_BUFSIZ 4096 // the bytes of the buffer _getbuf allocates
// a smaller _bufsiz for that buffer, for one fill alone. _filbuf then sets
// _bufsiz back to _INTERNAL_BUFSIZ. nothing in the game sets it
#define _SMALL_BUFSIZ 512

// the _cnt of a string stream that never fills
#define MAXSTR INT_MAX

// <stdio.h>'s putc is a macro, which takes no lock
#define _putc_lk(c, stream) putc(c, stream)

#ifdef __cplusplus
extern "C" {
#endif

// the table of streams, _nstream entries: _iob's, and then nulls, since nothing
// in the game opens a stream
extern void **__piob;
extern int _nstream;
extern int _cflush; // how many times _getbuf was called. nothing reads it

// take pf's lock. a stream outside _iob must have its critical section right
// after its FILE
void __cdecl _lock_file(FILE *pf);
void __cdecl _unlock_file(FILE *pf);
// the same for s, the stream at __piob[i]
void __cdecl _lock_file2(int i, void *s);
void __cdecl _unlock_file2(int i, void *s);

// empty str's buffer, writing it out first where str is writing. it returns 0,
// or EOF with _IOERR set where the write falls short. the buffer is emptied
// even then. a reading str loses what it had read ahead. a write that succeeds
// leaves an _IORW str free to read
int __cdecl _flush(FILE *str);
// give str, which must have none, a buffer from the heap. where the heap has no
// room, str is left unbuffered, with _IONBF
void __cdecl _getbuf(FILE *str);
// free the buffer that _getbuf gave stream, if stream is open and has one
void __cdecl _freebuf(FILE *stream);
// put ch where str has no room for it: write out str's buffer and start it
// again with ch, or write ch alone where str is unbuffered. it returns ch, or
// WEOF with _IOERR set where the write falls short. ch starts the buffer even
// then. it always fails for a string stream, for a str not open to write, and
// for a reading str that hasn't met its end
int __cdecl _flswbuf(int ch, FILE *str);
// push ch back onto str, to be read next. it returns ch as an unsigned char, or
// EOF where ch is EOF, str is closed or writing, or str's buffer starts with an
// unread byte. a string stream's string is never written, so it takes back only
// the bytes that getc gave, the last one first. by a shipped bug, a byte pushed
// back after getc has met the string's end is lost, though ch is returned
int __cdecl _ungetc_lk(int ch, FILE *str);
// put ch to str: as its multibyte character where str's handle is in text mode,
// and else as its two bytes. it returns ch, or WEOF where a write fails, or
// where wctomb can't convert ch, with errno EILSEQ. U+FFFF returns WEOF even
// where it is written
wint_t __cdecl _putwc_lk(wint_t ch, FILE *str);

// scan stream with format and store fields through arglist. return the number
// of assignments, excluding %n. return EOF if input ends before any conversion
// matches. literal text in format doesn't count as a conversion
//
// a scanset range ending at 0xff hangs the scan. a missing ']' lets the scan
// read past format. %I64n stores 0. if the field width ends at the leading 0 of
// %i or the 0x of %i or %x, the next character is lost. a float with a minus
// sign and more than _CVTBUFSIZE characters can overrun the stack buffer
int __cdecl _input(FILE *stream, const unsigned char *format, va_list arglist);

#ifdef __cplusplus
}
#endif

#endif
