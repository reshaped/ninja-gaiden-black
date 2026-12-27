#pragma once

#include <cstddef>

void check_file_capacity(const void *script, int bytes);
void mount_test_archive(unsigned short file, const void *script, size_t length,
                        bool held_at_reset = false);
void check_scene_input(bool finished);
void wait_for_scene_read(bool menu);
void unmount_test_archive();
