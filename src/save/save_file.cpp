// save files. a file is a signature of what follows, the seed of a twister and
// a body. the body is save_prefix and the contents, as range_compress codes
// them, or as they are after a byte of RANGE_STORED. it is enciphered under a
// key of the twister's first words, then masked with the next

#include <cri_adxf.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include "arm_save_text.h"
#include "profile.h"
#include "save/save_list.h"
#endif
#include "file/partition.h"
#include "save/blowfish.h"
#include "save/byte_stream.h"
#include "save/range_coder.h"
#include "save/save_file.h"
#include "save/twister.h"
#include "system/heap.h"
#include "save/save_file/text.inc"

// the signature and the seed, which come before a file's body
#define SAVE_HEADER_SIZE (XCALCSIG_SIGNATURE_SIZE + sizeof(unsigned long))
#define SAVE_PREFIX_SIZE 42
#define STORED_MARK_SIZE 1 // RANGE_STORED's byte, ahead of a stored body
#define SAVE_KEY_SIZE 56
// the drive the other title's save games are mounted on
#define OTHER_TITLE_SAVES_ROOT "X:\\"

// sign size bytes of data into the XCALCSIG_SIGNATURE_SIZE bytes of
// signature. only this console can make the signature again, unless roamable
// is true. it returns false when the signing fails
typedef bool (*SaveSigner)(const unsigned char *data, unsigned long size,
                           bool roamable, unsigned char *signature);

int save_contents_write(const char *path, void *data, unsigned int size,
                        SaveCheck check);
int save_contents_read(const char *path, void *data, unsigned int size,
                       SaveCheck check, SaveSigner sign);
bool save_sign(const unsigned char *data, unsigned long size, bool roamable,
               unsigned char *signature);
bool save_sign_other_title(const unsigned char *data, unsigned long size,
                           bool roamable, unsigned char *signature);
char *save_game_find(char *path, const WCHAR *name);
unsigned int save_seed_make(void);
void twister_fill(Twister *twister, unsigned long *to, unsigned int size);
bool save_encipher(unsigned long *from, unsigned long *to, unsigned int size,
                   unsigned char *key, int keybytes);
bool save_decipher(unsigned long *from, unsigned long *to, unsigned int size,
                   unsigned char *key, int keybytes);
void twister_mask(void *to, const void *from, unsigned int size,
                  Twister *twister);
static inline unsigned int cipher_blocks_size(unsigned int size)
{
    return (size + BLOWFISH_BLOCK - 1) & ~(BLOWFISH_BLOCK - 1);
}
// file bytes requested for a payload of size bytes
static inline unsigned int save_file_size(unsigned int size)
{
    return cipher_blocks_size(STORED_MARK_SIZE + SAVE_PREFIX_SIZE + size) +
           SAVE_HEADER_SIZE;
}
// create save_heap in work. if work is null, allocate SAVE_WORK_SIZE bytes.
// leave save_heap null on failure. return whether save_work_release must free
// the allocation
static __forceinline int save_heap_make(void *&work, unsigned int &work_size)
{
    int owned = 0;
    if (!work) {
        owned = 1;
        work = new char[SAVE_WORK_SIZE];
        work_size = SAVE_WORK_SIZE;
    }
    save_heap = work ? heap_create(work, work_size) : 0;
    return owned;
}
static inline void save_work_release(void *work, int owned)
{
    if (owned) {
        delete[] (char *)work;
    }
}

// reads verify the prefix. writes use its initial bytes to pad the final block
extern const unsigned char save_prefix[SAVE_PREFIX_SIZE] = {
#include "save/save_file/save_prefix.inc"
};

extern const char saves_root[] = SAVES_ROOT_TEXT;

extern const char save_game_file_name[] = SAVE_GAME_FILE_NAME_TEXT;

// filenames for the system save and the other title's own file
extern const char title_file_name[] = TITLE_FILE_NAME_TEXT;

extern const char title_root[] = TITLE_ROOT_TEXT;

// a pointer to save_prefix
extern const unsigned char *const unread_3fbe94 = {
#include "save/save_file/unread_3fbe94.inc"
};

extern const WCHAR other_title_save_name_format[17] = {
#include "save/save_file/other_title_save_name_format.inc"
};

Heap *save_heap = 0;

int save_write(int which, const WCHAR *name, void *data, unsigned int size,
               SaveCheck check, void *work, unsigned int work_size)
{
    char directory[MAX_PATH];
    char path[MAX_PATH];
    const char *file_name;
    switch (which) {
    case SAVE_FILE_GAME:
        // @hack redundant: the copy of saves_root, which nothing reads
        strcpy(directory, saves_root);
        file_name = save_game_file_name;
        if (XCreateSaveGame(saves_root, name, OPEN_ALWAYS, XSAVEGAME_NOCOPY,
                            directory, MAX_PATH) != ERROR_SUCCESS) {
            return SAVE_NOT_OPENED;
        }
        break;
    case SAVE_FILE_TITLE:
#ifdef NGB_ARM64
        return ngb::write_settings(data, size, check);
#else
        strcpy(directory, title_root);
        file_name = title_file_name;
        break;
#endif
    default:
        return SAVE_NOT_FOUND;
    }
    strcpy(path, directory);
    strcat(path, file_name);
    int owned = save_heap_make(work, work_size);
    if (!save_heap) {
        save_work_release(work, owned);
        return SAVE_NO_MEMORY;
    }
    int result = save_contents_write(path, data, size, check);
    save_heap = 0;
    save_work_release(work, owned);
    return result;
}

int save_game_write(char *directory, const WCHAR *name, void *data,
                    unsigned int size, SaveCheck check, void *work,
                    unsigned int work_size)
{
#ifdef NGB_ARM64
    return ngb::write_game(directory, name, data, size, check);
#else
    char path[MAX_PATH];
    strcpy(directory, saves_root);
    if (XCreateSaveGame(saves_root, name, OPEN_ALWAYS, XSAVEGAME_NOCOPY,
                        directory, MAX_PATH) != ERROR_SUCCESS) {
        return SAVE_NOT_OPENED;
    }
    strcpy(path, directory);
    strcat(path, save_game_file_name);
    int owned = save_heap_make(work, work_size);
    if (!save_heap) {
        save_work_release(work, owned);
        return SAVE_NO_MEMORY;
    }
    int result = save_contents_write(path, data, size, check);
    save_heap = 0;
    save_work_release(work, owned);
    return result;
#endif
}

// save_write to the file at path, on save_heap
int save_contents_write(const char *path, void *data, unsigned int size,
                        SaveCheck check)
{
    if (check && !check(data)) {
        return SAVE_REFUSED;
    }
    unsigned long seed = save_seed_make();
    unsigned int capacity = save_file_size(size);
    unsigned char *file = save_heap_new<unsigned char>(capacity);
    if (!file) {
        return SAVE_NO_MEMORY;
    }
    // build the file from the payload outward. start and size track the bytes
    // assembled so far
    unsigned char *start = file + SAVE_HEADER_SIZE + STORED_MARK_SIZE;
    memcpy(start, save_prefix, sizeof(save_prefix));
    memcpy(start + sizeof(save_prefix), data, size);
    size += sizeof(save_prefix);
    unsigned char *compressed = save_heap_new<unsigned char>(size + 1);
    int count;
    if (compressed) {
        ByteStream in = {start, start, start + size};
        ByteStream out = {compressed, compressed, compressed + size + 1};
        // past out's end lies the header of file's heap block. what
        // range_compress writes there, heap_free reads when it frees file
        count = range_compress(&out, &in, size);
    } else {
        count = 0;
    }
    start -= STORED_MARK_SIZE;
    if (!count) {
        start[0] = RANGE_STORED;
        size += STORED_MARK_SIZE;
    } else {
        // @bug logic: the write omits STORED_MARK_SIZE from size. if size is a
        // multiple of BLOWFISH_BLOCK the file is a block short and the read
        // returns SAVE_WRONG_SIZE. a compressed stream of size + 1 bytes loses
        // its last byte
        memcpy(start, compressed, count);
        save_heap_free(compressed);
    }
    Twister *twister = save_heap_new<Twister>(1);
    if (!twister) {
        save_heap_free(file);
        return SAVE_NO_MEMORY;
    }
    unsigned char key[SAVE_KEY_SIZE];
    twister_seed(twister, seed);
    twister_fill(twister, (unsigned long *)key, sizeof(key));
    unsigned int padding = cipher_blocks_size(size) - size;
    if (padding) {
        memcpy(start + size, save_prefix, padding);
        size += padding;
    }
    // @bug logic: save_encipher's result is not tested. when the save heap
    // has no room for the cipher's context, the body goes out unenciphered
    // with SAVE_OK. a read that has the room refuses it
    save_encipher((unsigned long *)start, (unsigned long *)start, size, key,
                  sizeof(key));
    twister_mask(start, start, size, twister);
    start -= sizeof(seed);
    *(unsigned long *)start = seed;
    size += sizeof(seed);
    if (!save_sign(start, size, false, start - XCALCSIG_SIGNATURE_SIZE)) {
        save_heap_free(file);
        return SAVE_REFUSED;
    }
    size += XCALCSIG_SIGNATURE_SIZE;
    adx_fic_disable_file(root_file_cache, path);
    void *handle = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_ARCHIVE, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        save_heap_free(file);
        return SAVE_NOT_OPENED;
    }
    int result;
    if (SetFilePointer(handle, size, 0, FILE_BEGIN) !=
            INVALID_SET_FILE_POINTER &&
        SetEndOfFile(handle) &&
        SetFilePointer(handle, 0, 0, FILE_BEGIN) != INVALID_SET_FILE_POINTER) {
        unsigned long written;
        BOOL succeeded = WriteFile(handle, file, size, &written, 0);
        save_heap_free(file);
        if (succeeded && written == size) {
            result = SAVE_OK;
        } else {
            result = SAVE_IO_FAILED;
        }
    } else {
        result = SAVE_IO_FAILED;
    }
    CloseHandle(handle);
    return result;
}

int save_read(int which, const WCHAR *name, void *data, unsigned int size,
              SaveCheck check, void *work, unsigned int work_size)
{
    char path[MAX_PATH];
    WCHAR save_name[MAX_GAMENAME];
    char root[MAX_PATH];
    const char *directory;
    const char *file_name;
    switch (which) {
    case SAVE_FILE_TITLE:
#ifdef NGB_ARM64
        return ngb::read_settings(data, size, check);
#else
        directory = title_root;
        file_name = title_file_name;
        break;
#endif
    case SAVE_FILE_GAME:
        strcpy(root, saves_root);
        // @hack redundant: save_name duplicates name
#ifdef NGB_ARM64
        save_name_copy(save_name, name, MAX_GAMENAME);
        directory = save_game_find(root, save_name);
        // another session can store a different game under the same name. go
        // on only with the save that the list shows
        if (directory && !save_list_shows(save_name, directory)) {
            save_list_update_rows();
            return SAVE_IO_FAILED;
        }
        return save_game_read(directory, data, size, check, work, work_size);
#else
        lstrcpyW(save_name, name);
        directory = save_game_find(root, save_name);
        file_name = save_game_file_name;
        break;
#endif
    default:
        directory = 0;
        file_name = 0;
        break;
    }
    int result;
    // @hack spelling: 0 == directory spells out the !directory test
    if (0 == directory) {
        result = SAVE_NOT_FOUND;
    } else {
        strcpy(path, directory);
        strcat(path, file_name);
        int owned = save_heap_make(work, work_size);
        if (!save_heap) {
            save_work_release(work, owned);
            return SAVE_NO_MEMORY;
        }
        result = save_contents_read(path, data, size, check, save_sign);
        save_heap = 0;
        save_work_release(work, owned);
    }
    return result;
}

// @hack link: __declspec(nothrow) on top of the header's plain declaration.
// without it, save/save_list.cpp's unlocks_from_other_title keeps its exception
// state round each call
__declspec(nothrow) int save_read_other_title(int which, int index, void *data,
                                              unsigned int size,
                                              SaveCheck check, void *work,
                                              unsigned int work_size)
{
    char path[MAX_PATH];
    char root[MAX_PATH];
    WCHAR save_name[MAX_GAMENAME];
    char numbered_name[MAX_PATH];
    const char *directory;
    const char *file_name;
    switch (which) {
    case SAVE_FILE_TITLE:
        directory = OTHER_TITLE_OWN_ROOT_TEXT;
        file_name = title_file_name;
        break;
    case SAVE_FILE_GAME:
        strcpy(root, OTHER_TITLE_SAVES_ROOT);
#ifdef NGB_ARM64
        save_name_format(save_name, MAX_GAMENAME, other_title_save_name_format,
                         index + 1);
#else
        swprintf(save_name, other_title_save_name_format, index + 1);
#endif
        directory = save_game_find(root, save_name);
        sprintf(numbered_name, OTHER_TITLE_SAVE_FILE_NAME_FORMAT_TEXT, index);
        file_name = numbered_name;
        break;
    default:
        directory = 0;
        file_name = 0;
        break;
    }
    int result;
    // @hack spelling: 0 == directory spells out the !directory test
    if (0 == directory) {
        result = SAVE_NOT_FOUND;
    } else {
        strcpy(path, directory);
        strcat(path, file_name);
        int owned = save_heap_make(work, work_size);
        if (!save_heap) {
            save_work_release(work, owned);
            return SAVE_NO_MEMORY;
        }
        result =
            save_contents_read(path, data, size, check, save_sign_other_title);
        save_heap = 0;
        save_work_release(work, owned);
    }
    return result;
}

int save_game_read(const char *directory, void *data, unsigned int size,
                   SaveCheck check, void *work, unsigned int work_size)
{
#ifdef NGB_ARM64
    int result = ngb::read_game(directory, data, size, check);
    if (!directory || result == SAVE_CHANGED) {
        save_list_update_rows();
    }
    return result == SAVE_CHANGED ? SAVE_IO_FAILED : result;
#else
    char path[MAX_PATH];
    int result;
    if (!directory) {
        result = SAVE_NOT_FOUND;
    } else {
        strcpy(path, directory);
        strcat(path, save_game_file_name);
        int owned = save_heap_make(work, work_size);
        if (!save_heap) {
            save_work_release(work, owned);
            return SAVE_NO_MEMORY;
        }
        result = save_contents_read(path, data, size, check, save_sign);
        save_heap = 0;
        save_work_release(work, owned);
    }
    return result;
#endif
}

// read the file at path using save_heap. sign must reproduce the stored
// signature from the rest of the file
int save_contents_read(const char *path, void *data, unsigned int size,
                       SaveCheck check, SaveSigner sign)
{
    adx_fic_disable_file(root_file_cache, path);
    void *handle = CreateFileA(path, GENERIC_READ, 0, 0, OPEN_EXISTING,
                               FILE_ATTRIBUTE_ARCHIVE, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        WIN32_FIND_DATAA found;
        void *find = FindFirstFileA(path, &found);
        if (find == INVALID_HANDLE_VALUE) {
            // @hack redundant: the close of a search that opened nothing
            CloseHandle(find);
            return SAVE_NOT_FOUND;
        }
        CloseHandle(find);
        return SAVE_NOT_OPENED;
    }
    LARGE_INTEGER file_size;
    if (!GetFileSizeEx(handle, &file_size)) {
        CloseHandle(handle);
        return SAVE_IO_FAILED;
    }
    if (file_size.QuadPart != save_file_size(size)) {
        CloseHandle(handle);
        return SAVE_WRONG_SIZE;
    }
    unsigned int length = file_size.u.LowPart;
    unsigned char *file = save_heap_new<unsigned char>(length);
    if (!file) {
        // @bug logic: handle is left open. it shares nothing, so no later
        // write or read can open the file
        return SAVE_NO_MEMORY;
    }
    unsigned long read;
    BOOL succeeded = ReadFile(handle, file, length, &read, 0);
    CloseHandle(handle);
    if (!succeeded || read != length) {
        save_heap_free(file);
        return SAVE_IO_FAILED;
    }
    unsigned char signature[XCALCSIG_SIGNATURE_SIZE];
    unsigned char *start = file + XCALCSIG_SIGNATURE_SIZE;
    length -= XCALCSIG_SIGNATURE_SIZE;
    int differs;
    // @hack redundant: the test uses the assignment result. nothing reads this
    // value of differs again
    if (!sign(start, length, false, signature) ||
        (differs = memcmp(signature, file, XCALCSIG_SIGNATURE_SIZE)) != 0) {
        save_heap_free(file);
        return SAVE_REFUSED;
    }
    unsigned long seed = *(unsigned long *)start;
    start += sizeof(seed);
    length -= sizeof(seed);
    Twister *twister = save_heap_new<Twister>(1);
    if (!twister) {
        save_heap_free(file);
        return SAVE_NO_MEMORY;
    }
    unsigned char key[SAVE_KEY_SIZE];
    twister_seed(twister, seed);
    twister_fill(twister, (unsigned long *)key, sizeof(key));
    twister_mask(start, start, length, twister);
    save_heap_free(twister);
    // @bug logic: save_decipher's result is not tested. when the save heap
    // has no room for the cipher's context, a good file gets SAVE_REFUSED,
    // not SAVE_NO_MEMORY
    save_decipher((unsigned long *)start, (unsigned long *)start, length, key,
                  sizeof(key));
    unsigned int plain_size = sizeof(save_prefix) + size;
    // @bug logic: a stored body keeps its padding. any padding makes the body
    // too large for out, so the read returns SAVE_REFUSED
    ByteStream in = {start, start, start + length};
    unsigned char *plain = save_heap_new<unsigned char>(plain_size);
    if (!plain) {
        return SAVE_NO_MEMORY;
    }
    ByteStream out = {plain, plain, plain + plain_size};
    if (plain_size != range_decompress(&in, &out, plain_size)) {
        save_heap_free(file);
        save_heap_free(plain);
        return SAVE_REFUSED;
    }
    save_heap_free(file);
    differs = memcmp(plain, save_prefix, sizeof(save_prefix));
    if (differs) {
        save_heap_free(plain);
        return SAVE_REFUSED;
    }
    unsigned char *contents = plain + sizeof(save_prefix);
    int result;
    if (check && !check(contents)) {
        result = SAVE_REFUSED;
    } else {
        memcpy(data, contents, size);
        result = SAVE_OK;
    }
    save_heap_free(plain);
    return result;
}

bool save_sign(const unsigned char *data, unsigned long size, bool roamable,
               unsigned char *signature)
{
    bool result = false;
    if (signature) {
        void *context = XCalculateSignatureBegin(
            roamable ? XCALCSIG_FLAG_SAVE_GAME : XCALCSIG_FLAG_NON_ROAMABLE);
        if (context != INVALID_HANDLE_VALUE) {
            if (data) {
                result = XCalculateSignatureUpdate(context, data, size) ==
                         ERROR_SUCCESS;
            } else {
                result = true;
            }
            result &=
                XCalculateSignatureEnd(context, signature) == ERROR_SUCCESS;
        }
    }
    return result;
}

bool save_sign_other_title(const unsigned char *data, unsigned long size,
                           bool roamable, unsigned char *signature)
{
    bool result = false;
    if (signature) {
        void *context = XCalculateSignatureBeginEx(
            roamable ? XCALCSIG_FLAG_SAVE_GAME : XCALCSIG_FLAG_NON_ROAMABLE,
            OTHER_TITLE_ID);
        if (context != INVALID_HANDLE_VALUE) {
            if (data) {
                result = XCalculateSignatureUpdate(context, data, size) ==
                         ERROR_SUCCESS;
            } else {
                result = true;
            }
            result &=
                XCalculateSignatureEnd(context, signature) == ERROR_SUCCESS;
        }
    }
    return result;
}

int save_game_count(void)
{
    XGAME_FIND_DATA data;
    void *handle = XFindFirstSaveGame(saves_root, &data);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    int count = 0;
    do {
        count++;
    } while (XFindNextSaveGame(handle, &data));
    XFindClose(handle);
    return count;
}

// replace the drive root in path with the directory of the named save. the
// buffer must hold MAX_PATH bytes. return path, or null if the save does not
// exist
char *save_game_find(char *path, const WCHAR *name)
{
    XGAME_FIND_DATA data;
    void *handle = XFindFirstSaveGame(path, &data);
    char *found = 0;
    if (handle == INVALID_HANDLE_VALUE) {
        *path = 0;
    } else {
        // @hack spelling: a goto skips emptying path, though a break and a test
        // of found could skip it too
        do {
#ifdef NGB_ARM64
            if (save_name_equal(name, data.szSaveGameName, MAX_GAMENAME)) {
#else
            if (lstrcmpW(name, data.szSaveGameName) == 0) {
#endif
                strcpy(path, data.szSaveGameDirectory);
                found = path;
                goto done;
            }
        } while (XFindNextSaveGame(handle, &data));
        *path = 0;
    done:
        XFindClose(handle);
    }
    return found;
}

// the time, the tick count and a signature only this console makes, mixed
unsigned int save_seed_make(void)
{
    FILETIME time;
    unsigned char signature[XCALCSIG_SIGNATURE_SIZE];
    GetSystemTimeAsFileTime(&time);
    unsigned int seed =
        GetTickCount() ^ time.dwLowDateTime ^ time.dwHighDateTime;
    bool made = true;
    void *context = XCalculateSignatureBegin(XCALCSIG_FLAG_NON_ROAMABLE);
    if (context == INVALID_HANDLE_VALUE) {
        made = false;
    } else {
        made &= XCalculateSignatureEnd(context, signature) == ERROR_SUCCESS;
    }
    if (made) {
        unsigned int i = 0;
        do {
            seed ^= ((unsigned int *)signature)[i];
            i++;
        } while (i < XCALCSIG_SIGNATURE_SIZE / sizeof(unsigned int));
    }
    return seed;
}

// fill size bytes at to with the twister's next words
void twister_fill(Twister *twister, unsigned long *to, unsigned int size)
{
    unsigned int words = size / sizeof(unsigned long);
    unsigned int rest = size % sizeof(unsigned long);
    for (unsigned int i = 0; i < words; i++) {
        *to++ = twister_next(twister);
    }
    if (rest > 0) {
        unsigned long last = twister_next(twister);
        memcpy(to, &last, rest);
    }
}

// encipher size bytes in place, under key. to must be from, as
// blowfish_buffer_cipher asks. it returns false when the save heap has no room
// for the cipher's context, which it otherwise keeps
bool save_encipher(unsigned long *from, unsigned long *to, unsigned int size,
                   unsigned char *key, int keybytes)
{
    BlowfishContext *context = save_heap_new<BlowfishContext>(1);
    if (!context) {
        return false;
    }
    blowfish_init(context, key, keybytes);
    blowfish_buffer_cipher(context, from, to, size);
    return true;
}

// undo save_encipher. return false if context allocation fails. the context
// stays on the save heap
bool save_decipher(unsigned long *from, unsigned long *to, unsigned int size,
                   unsigned char *key, int keybytes)
{
    BlowfishContext *context = save_heap_new<BlowfishContext>(1);
    if (!context) {
        return false;
    }
    blowfish_init(context, key, keybytes);
    blowfish_buffer_decipher(context, from, to, size);
    return true;
}

// write size bytes of from to `to`, exclusive-ored with twister's next words
void twister_mask(void *to, const void *from, unsigned int size,
                  Twister *twister)
{
    unsigned long *out = (unsigned long *)to;
    unsigned int words = size / sizeof(unsigned long);
    unsigned int rest = size % sizeof(unsigned long);
    const unsigned long *in = (const unsigned long *)from;
    for (unsigned int i = 0; i < words; i++) {
        unsigned long word = *in;
        *out = twister_next(twister) ^ word;
        in++;
        out++;
    }
    if (rest > 0) {
        unsigned long last = 0;
        memcpy(&last, in, rest);
        last ^= twister_next(twister);
        memcpy(out, &last, rest);
    }
}
