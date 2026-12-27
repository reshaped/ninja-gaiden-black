// circular lists use a sentinel head. an empty head and an unlinked entry both
// point to themselves
#ifndef DSOUND_LIST_H
#define DSOUND_LIST_H
#include <winnt.h>

// take pEntry off its list, and return it. it may be on no list. removing the
// first entry of an empty list returns the list's head
LIST_ENTRY *dsound_list_remove(LIST_ENTRY *pEntry);
// move pEntry from its current list to the tail of the list headed by pListHead
void dsound_list_move_tail(LIST_ENTRY *pListHead, LIST_ENTRY *pEntry);

// add pEntry at the start of pListHead's list. pListHead may instead be an
// entry, which pEntry then goes just after
inline void dsound_list_insert_head(LIST_ENTRY *pListHead, LIST_ENTRY *pEntry)
{
    pEntry->Flink = pListHead->Flink;
    pEntry->Blink = pListHead;
    pEntry->Flink->Blink = pEntry;
    pEntry->Blink->Flink = pEntry;
}

// add pEntry at the end of pListHead's list. pListHead may instead be an entry,
// which pEntry then goes just before
inline void dsound_list_insert_tail(LIST_ENTRY *pListHead, LIST_ENTRY *pEntry)
{
    pEntry->Flink = pListHead;
    pEntry->Blink = pListHead->Blink;
    pEntry->Blink->Flink = pEntry;
    pEntry->Flink->Blink = pEntry;
}

#endif
