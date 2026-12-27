// find the last SUDPS block in a picture's user data and read its flags
#ifndef SOFDEC_SUD_H
#define SOFDEC_SUD_H

#ifdef __cplusplus
extern "C" {
#endif

#define SUD_SUDPS_SIZE 0x23 // bytes per SUDPS block

void sud_init(void); // records the version once
// return the last tag starting in the buffer through *sudps and report
// SUD_SUDPS_SIZE bytes. both outputs are zero for a null buffer or a miss. the
// search can read seven bytes past the buffer and the returned block can extend
// past it
void sud_find_sudps(unsigned char *data, int size, unsigned char **sudps,
                    int *sudps_size);

// return 1 for a set flag, or 0 for a clear flag, null block or negative size
int sud_has_flag_d(unsigned char *sudps, int size);
int sud_has_flag_c(unsigned char *sudps, int size);
// flag I also requires a nonzero two-digit number. the parser can read past the
// digits and accept 00 if the following bytes supply more digits
int sud_has_flag_i(unsigned char *sudps, int size);

#ifdef __cplusplus
}
#endif

#endif
