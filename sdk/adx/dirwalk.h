// WXFIC enumerates files below a directory to populate its cache. only one walk
// can run at a time because all walks share the same callback
#ifndef ADX_DIRWALK_H
#define ADX_DIRWALK_H

// a file that the walk found
typedef struct DirWalkFile {
    char *path; // full path valid until the callback returns
    unsigned long size_high;
    unsigned long size_low;
    int unk_0c; // never set
} DirWalkFile;

// called for each file. a negative result ends the walk
typedef int (*DirWalkFunc)(DirWalkFile *file, void *obj);

#ifdef __cplusplus
extern "C" {
#endif

// set the function that walks call. it returns 0
int dirwalk_set_func(DirWalkFunc func, void *obj);
// walk the files under path, descending at most depth levels. a negative depth
// allows unlimited recursion. skip directories beginning with a dot and treat
// inaccessible directories as empty. if count is nonnull, *count receives the
// number of files found
//
// path must be nonempty. each full name must fit in MAX_PATH bytes. directory
// names need room for two extra characters. neither limit is checked
//
// return 0 on success, -1 for a null path or the negative callback result that
// stopped the walk. early exit from the callback leaks a search handle for
// each directory still open
int dirwalk_path(const char *path, int depth, int *count);

#ifdef __cplusplus
}
#endif

#endif
