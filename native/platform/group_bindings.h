#pragma once

struct GroupSetup;

namespace ngb
{
void bind_groups(void *block, int bytes);
GroupSetup **group_setups(void *block);
void release_groups(void *block);
} // namespace ngb
