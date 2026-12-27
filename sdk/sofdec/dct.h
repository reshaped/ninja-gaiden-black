// double-precision inverse DCT for an 8x8 MPEG block
#ifndef SOFDEC_DCT_H
#define SOFDEC_DCT_H

#ifdef __cplusplus
extern "C" {
#endif

// fill the table of cosines that dct_inverse reads
void dct_init(void);
// set out to the inverse transform of in. each is 8 rows of 8 doubles. dct_init
// must come first
void dct_inverse(double *in, double *out);
const char *dct_get_version(void);
void dct_clear(int *values); // store 0 in the four ints at values

#ifdef __cplusplus
}
#endif

#endif
