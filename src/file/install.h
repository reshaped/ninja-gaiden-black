// a worker thread copies archives to the utility drive one at a time. the game
// reads installed archives from there instead of the disc
#ifndef FILE_INSTALL_H
#define FILE_INSTALL_H

// archive numbers index both the directory and the partition table. only
// numbers below INSTALL_ARCHIVES qualify for installation
#define INSTALL_ARCHIVES 0xce
#define INSTALL_STARTUP_ARCHIVE 0x55 // copied as the game starts
#define INSTALL_PLAY_ARCHIVE 0x53 // copied before a map's others

#define INSTALL_CHAPTERS 16 // the chapters that have a list of archives
// install_extra_step skips indices at or above this limit, including the easier
// play list in map/end.cpp
#define INSTALL_EXTRA_LISTS_TAKEN 47

// the install's record, which a file on the utility drive keeps
struct InstallRecord {
    int version; // install_version, or 0 for a new record
    // 1 for an archive that has a copy, or whose copy failed to write
    unsigned char copied[INSTALL_ARCHIVES];
};

// an archive, and the chapters it stays on the utility drive for. a list ends
// at an archive of -1
struct InstallRange {
    short archive;
    char early; // nonzero to copy it before a map starts
    // the first and the last chapter_current (game/chapter.h) it stays for. a
    // chapter_low below 0 is every chapter
    char chapter_low;
    char chapter_high;
    char pad_5;
};

// the copy thread's statuses
#define INSTALL_COPY_IDLE 0
#define INSTALL_COPYING 1
#define INSTALL_COPIED 2
#define INSTALL_COPY_TIMED_OUT 3 // no whole chunk came for 5 seconds
#define INSTALL_COPY_WRITE_FAILED 4

// the commands that the copy thread takes between chunks
#define INSTALL_COPY_RUN 0
#define INSTALL_COPY_PAUSE 1
#define INSTALL_COPY_STOP 2
#define INSTALL_COPY_PAUSED (-1) // copy thread acknowledged pause

#ifdef __cplusplus
extern "C" {
#endif
// the archive of the last copy started, or INSTALL_ARCHIVES once no list needs
// one
extern short install_archive_copying;
// install_extra_step saves the index of the built-in extra list here.
// install_chapter_step finishes that list before the chapter lists, then clears
// the index. install_chapter_list_step also clears it. zero means no list, so
// install_chapter_step skips extra list 0
extern unsigned short install_extra_index;
#ifdef __cplusplus
}
#endif

extern struct InstallRecord install_record;
// the archives always read from the disc, ended by -1
extern short archives_kept_on_disc[4];
extern volatile int install_copy_command; // an INSTALL_COPY_ command
// null until the first copy, and after install_copy_stop. a thread that ends by
// itself leaves its handle here, until install_copy_stop closes it or the next
// copy writes over it
extern void *install_copy_thread_handle;
extern int install_copy_status;

#ifdef __cplusplus

// query install_record.copied with a nonnegative archive index
inline unsigned char install_record_get(short archive)
{
    if (archive < INSTALL_ARCHIVES) {
        return install_record.copied[archive];
    }
    return 0;
}

// return the copy thread's status. INSTALL_COPY_WRITE_FAILED is returned once,
// and becomes INSTALL_COPY_IDLE
inline int install_copy_status_take(void)
{
    int status = install_copy_status;
    // @bug logic: this clears the write error even if the caller only checks
    // for INSTALL_COPYING or returns early during a partition load. the next
    // pass retries the unrecorded archive
    if (install_copy_status == INSTALL_COPY_WRITE_FAILED) {
        install_copy_status = INSTALL_COPY_IDLE;
    }
    return status;
}

// whether archive is one of archives_kept_on_disc
int archive_stays_on_disc(short archive);
inline bool archive_stays_on_disc_inline(short archive)
{
    for (int i = 0; archives_kept_on_disc[i] != -1; i++) {
        if (archive == archives_kept_on_disc[i]) {
            return true;
        }
    }
    return false;
}

// read and prune the record. a version mismatch reformats the utility drive and
// starts over. use the installed copy of INSTALL_STARTUP_ARCHIVE if available
void install_record_load(void);
// read length bytes from the record. if the file fails to open, zero the buffer
// and write it as the new record
void install_record_read(char *buffer, unsigned long length);
// write length bytes of buffer as the record's file. a failure goes unsaid
void install_record_write(char *buffer, unsigned long length);
// set archive's byte of the record, and write the record. archive must be below
// INSTALL_ARCHIVES
void install_record_set(short archive, unsigned char copied);
// record each copied archive whose copy is gone as not copied. those of
// archives_kept_on_disc are left as they are
void install_record_prune(void);

// the next four functions do nothing for an archive numbered INSTALL_ARCHIVES
// or above. the three that return an int return 1 for such an archive, and 0
// for any other

int install_archive_copy(short archive); // archive_install_start
// archive_read_from_disc, without waiting
int install_archive_use_disc(short archive);
// record archive as copied, and read it from its copy
void install_archive_finish(short archive);
// if the archive was copied, switch back to disc, delete the copy and clear its
// install record. pass wait to archive_read_from_disc
int install_archive_remove(short archive, int wait);

// read every copied archive from its copy, but for archives_kept_on_disc
void install_partitions_use_copies(void);
// delete the installed copies listed in install_archives_removed
// (file/install.cpp). wait for each deletion to finish
void install_listed_remove(void);
// delete installed archives whose chapter range excludes chapter_current. wait
// for each deletion to finish
void install_chapter_lists_prune(void);

// advance one operation per call. return 1 while copying or waiting on a
// partition, 0 when done. failed writes leave the archive on disc. a stalled
// disc stops the game
//
// chapter and extra lists depend on the saved difficulty. LOADED_INSTALL_LISTS
// overrides both

int install_startup_archive_step(void); // INSTALL_STARTUP_ARCHIVE alone

// the next three functions copy the archives needed before the map can start.
// INSTALL_PLAY_ARCHIVE comes first, then the saved player's archive, then the
// early entries of a list covering chapter_current

// only indices below INSTALL_EXTRA_LISTS_TAKEN select an extra list
int install_extra_step(unsigned short index);
// the list is chapter_current's chapter list
int install_chapter_list_step(void);
// the list is map's, or none while a file of lists is loaded. map must be
// MAP_LIVE_STORY_00 (map/ids.h) or above
int install_map_list_step(unsigned short map);

// during play, copy archives whose ranges include chapter_current and remove
// copies outside those ranges.
//
// a movie or a busy load queue (file/load.h) pauses the copy. both functions
// then return 0 even if more archives remain

// work through the extra list of install_extra_index, then chapter's lists, and
// then every other chapter's. the extra list is passed over while a file of
// lists is loaded. chapter must be below INSTALL_CHAPTERS
int install_chapter_step(unsigned short chapter);
// work through the maps' lists from map's to the last, and then those before
// it. map must be MAP_LIVE_STORY_00 or above
int install_map_step(unsigned short map);

// start the copy thread on archive. an archive that won't open stops the game
// on the disc error
void archive_install_start(short archive);
// read archive from its copy, and make install_copy_status INSTALL_COPY_IDLE
void archive_read_from_copy(short archive);
// read archive from the disc, and delete its copy. a nonzero wait runs the
// partitions' loads until none is left, without ending the task's turn. no
// movie may be playing then, or the call never returns
void archive_read_from_disc(short archive, int wait);
// wait for the copy thread to stop. if it already exited, INSTALL_COPY_STOP
// persists and stops the next copy at its first chunk unless superseded
void install_copy_stop(void);

#endif

#endif
