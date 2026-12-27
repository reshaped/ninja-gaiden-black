#ifndef MAP_MARK_BOX_H
#define MAP_MARK_BOX_H

// a box of the map, turned about its corner
struct MapMarkBox {
    float corner[4];
    float size[4]; // along the box's own axes
    float angles[4]; // in degrees, turned about y, then x, then z
    unsigned short id;
    char unk_32[0xe];
};
// one of MAP_SECTION_MARK_BOXES's lists
struct MapMarkBoxList {
    MapMarkBox *boxes;
    unsigned short count;
    char pad_6[2];
};

#endif
