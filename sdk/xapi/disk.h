// partition volumes and drive letter mappings for title directories
#ifndef XAPI_DISK_H
#define XAPI_DISK_H
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern STRING XapiDDrive; // the object name of D:
extern STRING XapiTitleDataPath; // holds each title's directory of data
extern STRING XapiUserDataPath; // holds each title's directory of saves

// the buffer size for a title's directory name, its id in eight hex digits
#define TITLE_DIRECTORY_SIZE 12

// check that partition holds a volume with clusters of bytes_per_cluster. it
// returns STATUS_UNRECOGNIZED_VOLUME for clusters of another size, or the
// failure of the open or the query
NTSTATUS __stdcall XapiValidateDiskPartitionEx(STRING *partition,
                                               unsigned long bytes_per_cluster);
// call XapiValidateDiskPartitionEx for clusters of 16 KB
NTSTATUS __stdcall XapiValidateDiskPartition(STRING *partition);
// write an empty FATX volume over the partition called volume, and dismount
// what was there. bytes_per_cluster must be a multiple of 4 KB, and fewer than
// 256 sectors. it returns FALSE with the last error set, which is
// ERROR_DISK_FULL for a partition too small. a failed write leaves the volume
// unfinished
BOOL __stdcall XapiFormatFATVolumeEx(STRING *volume,
                                     unsigned long bytes_per_cluster);

// link the letter whose object name is drive to the directory called title in
// root. a missing root is made. a missing directory is made only when create is
// set. root->Length loses a closing backslash. root->Buffer must end in a zero,
// and the directory's path must fit in MAX_PATH, both unchecked. touch sets the
// directory's last write time to now.
//
// when title_name isn't null, the title's metadata and images are also written
// to the directory, from the executable's sections. a file already there is
// kept unless it is empty. title_name stands in for a missing section of
// metadata.
//
// it returns the first failure's status, and a failure leaves the letter as it
// was. a letter that is linked already is a failure
NTSTATUS __stdcall XapiMapLetterToDirectory(STRING *drive, STRING *root,
                                            const char *title, BOOL create,
                                            const WCHAR *title_name,
                                            BOOL touch);
// delete the directory path and everything in it, read-only files too. path is
// under the open directory root, or a whole object name when root is null. it
// returns a failure's status when anything is left
NTSTATUS __stdcall XapiNukeDirectory(const char *path, void *root);

#ifdef __cplusplus
}
#endif

#endif
