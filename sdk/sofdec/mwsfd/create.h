// configure a player's input and rebuild its SFD handle
#ifndef SOFDEC_MWSFD_CREATE_H
#define SOFDEC_MWSFD_CREATE_H

#ifdef __cplusplus
extern "C" {
#endif

struct MwsfdHandle;

// if ply->supply_sj is non-null, use it as input and report any SFD error
void MWSFCRE_SetSupplySj(struct MwsfdHandle *ply);
// rebuild ply's SFD handle, unless it is stopped already, and set its error
// function and user-data buffer again. it returns 0, or -1 with the error
// reported. when SFD can't stop the handle, ply is left in use with a null
// sfd, and the server's next pass dereferences it
int MWSFCRE_ResetSfdHn(struct MwsfdHandle *ply);

#ifdef __cplusplus
}
#endif

#endif
