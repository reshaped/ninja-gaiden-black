#include "file/install.h"
#include "file/partition.h"

void install_record_set(short archive, unsigned char copied)
{
    install_record.copied[archive] = copied;
    install_record_write((char *)&install_record, sizeof(install_record));
}

int install_archive_copy(short archive)
{
    if (archive >= INSTALL_ARCHIVES) {
        return 1;
    }
    archive_install_start(archive);
    return 0;
}

int install_archive_use_disc(short archive)
{
    if (archive >= INSTALL_ARCHIVES) {
        return 1;
    }
    archive_read_from_disc(archive, 0);
    return 0;
}

int install_archive_remove(short archive, int wait)
{
    if (archive >= INSTALL_ARCHIVES) {
        return 1;
    }
    if (install_record.copied[archive]) {
        archive_read_from_disc(archive, wait);
        install_record_set(archive, 0);
    }
    return 0;
}

void install_archive_finish(short archive)
{
    if (archive >= INSTALL_ARCHIVES) {
        return;
    }
    install_record_set(archive, 1);
    archive_read_from_copy(archive);
}

void install_record_prune(void)
{
    for (short archive = 0; archive < INSTALL_ARCHIVES; archive++) {
        // @hack redundant: archive < INSTALL_ARCHIVES, which the loop tests
        if (!archive_stays_on_disc_inline(archive) &&
            archive < INSTALL_ARCHIVES && install_record.copied[archive] &&
            !archive_copy_exists(archive)) {
            install_record_set(archive, 0);
        }
    }
}
