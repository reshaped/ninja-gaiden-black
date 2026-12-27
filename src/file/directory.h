// the directory maps file IDs to sizes, types and archives
#ifndef FILE_DIRECTORY_H
#define FILE_DIRECTORY_H

// a file's kind says how load_relocate (file/load.h) makes pointers of its
// offsets, and what file_block_unload (file/block.h) lets go of. a file of any
// other kind is loaded as it is. file/pack.h has the layout of a Pack
enum FileKind {
    FILE_CAMERA_SCRIPT = 1, // a map's camera script file (file/pack.h)
    // a unit's own file: a Pack of the UNIT_OWN_FILE_ entries (unit/unit.h)
    FILE_UNIT = 2,
    FILE_GROUPS = 5, // the AI's groups (ai/group.h)
    FILE_PACK_6 = 6, // a Pack
    FILE_MODEL = 7, // a ModelFile (model/file.h)
    // a table of key sets alone, as COMMON_MOTIONS_FILE is (file/loaded.h)
    FILE_MOTION_KEY_SETS = 11,
    // a unit's motion file: a Pack whose entry 0 is its table of key sets, and
    // entry 1 its motions' commands (motion/motion.h)
    FILE_MOTIONS = 12,
    FILE_SCENE = 13, // a scene's Pack (scene/scene.h)
    FILE_PACK_14 = 14, // a Pack. nothing tells it from FILE_PACK_6
    FILE_MAP = 17, // a map's Pack (map/file.h)
    FILE_SOUND_BANK = 18, // a SoundBank
    FILE_KIND_ANY = 20 // wildcard in file_of_kind_address
};

// a file, by its id
struct FileEntry {
    int size; // in bytes
    unsigned char kind; // a FileKind
    char pad_5[3];
};

// an archive, by its number
struct ArchiveEntry {
    short *files; // the ids of its files, sorted
    short count;
    char name[10]; // its file's name, without the extension
};

// before relocation, header offsets are relative to the header. archive offsets
// are relative to their own entries
struct FileDirectory {
    FileEntry *files;
    int unk_4;
    ArchiveEntry *archives;
    unsigned int archive_count;
};

struct LoadedDirectory {
    FileDirectory *directory;
    int size; // byte count passed to directory_load. unused
    unsigned char relocated; // nothing reads it
};

extern LoadedDirectory archive_directory;
extern LoadedDirectory *loaded_directory; // points at archive_directory

inline unsigned char file_kind(short file)
{
    return loaded_directory->directory->files[file].kind;
}

// read and relocate the entire directory. size does not cap the read. arm64
// reads into the mount's buffer and leaves buffer alone
void directory_load(void *buffer, int size);
// turn the directory's offsets into pointers, once after each read of it. the
// xbox ignores size. arm64 checks the directory against it
void directory_relocate(unsigned long size);
// the bytes file's block takes: its size, rounded up as file/block.h says
int file_block_size(short file);
short archive_count(void);
const char *archive_name(short archive);
// index of file within archive, or -1 if absent
short archive_file_index(short archive, short file);

#endif
