// XPR files store game-specific blocks followed by Direct3D resources and their
// data. register each file once before walking it with XprReader
#ifndef RENDER_XPR_H
#define RENDER_XPR_H
#include <d3d8types.h>

#define XPR_MAGIC 0x30525058 // "XPR0"
#define XPR_MAGIC_REGISTERED 0x30474552 // "REG0"

// custom block header followed by its payload. size counts only payload bytes
#define XPR_BLOCK_MARK 0x80000000
#define XPR_BLOCK_HEAD_SIZE (2 * sizeof(unsigned int))
// any of these bits terminates the resource list. valid Common fields contain
// none
#define XPR_END_BITS 0xfe000000

// a file's start. its blocks follow, and then its resources. the resources'
// data starts dwHeaderSize bytes from here
struct XPR_HEADER {
    unsigned int dwMagic;
    unsigned int dwTotalSize; // of the file, in bytes
    unsigned int dwHeaderSize;
};

// initial value of the reader's at and block_at pointers
#define XPR_READER_START ((D3DResource *)-1)
#define XPR_READER_BLOCK_START ((unsigned int *)-1)

// two iterators over registered resources. both return null at the end
struct XprReader {
    XPR_HEADER *header;
    D3DResource *first;
    D3DResource *at;
    unsigned int *first_block;
    unsigned int *block_at; // the block's mark
    int valid; // 0 where the file has neither magic
};

// header size in bytes. only textures, palettes and vertex, index and push
// buffers have known sizes. a zero size stalls iteration
int xpr_resource_header_size(D3DResource *resource);
// initialise and return reader. on first registration, convert each resource's
// Data offset to an address. if neither magic value matches, set only header
// and valid
XprReader *xpr_register(XprReader *reader, XPR_HEADER *header);
// move to the next resource and return it. the first call moves to the first
D3DResource *xpr_reader_next(XprReader *reader);
// move to the next block, and return its mark. the first call moves to the
// first. the data lies XPR_BLOCK_HEAD_SIZE bytes past the mark
inline unsigned int *xpr_reader_next_block(XprReader *reader)
{
    if (!reader->block_at) {
        return 0;
    }
    if (reader->block_at == XPR_READER_BLOCK_START) {
        reader->block_at = reader->first_block;
        return reader->block_at;
    }
    reader->block_at++;
    unsigned int size = *reader->block_at;
    reader->block_at++;
    reader->block_at = (unsigned int *)((char *)reader->block_at + size);
    if (!(*reader->block_at & XPR_BLOCK_MARK)) {
        reader->block_at = 0;
    }
    return reader->block_at;
}

// an XprReader that registers its file as it is made
//
// @hack type: register the file in the base constructor
struct RegisteringXprReader : XprReader {
    RegisteringXprReader(XPR_HEADER *header)
    {
        xpr_register(this, header);
    }
};

#endif
