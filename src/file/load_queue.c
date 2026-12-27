#include "file/block.h"
#include "file/list.h"
#include "file/load.h"

struct LoadRecord load_records[LOAD_RECORDS];

struct LoadQueue load_queue;

struct FileBlock file_blocks[FILE_BLOCKS];

struct Load load_trail;

struct FileList load_list;

struct Load load_current;
