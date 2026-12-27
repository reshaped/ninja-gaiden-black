// an object's info: what is copied, with its Unit, to make the object again
#ifndef OBJECT_INFO_H
#define OBJECT_INFO_H

#define OBJECTS 32 // the most objects at once

// the info of one object, at object_infos[Unit.record]
struct ObjectInfo {
    unsigned char used; // 1 while an object has the record
    // its ObjectPlacement.info_byte. nothing reads it but to copy it
    unsigned char info_byte;
    unsigned char part_count; // its ObjectState.part_count
};

extern ObjectInfo object_infos[OBJECTS];

#endif
