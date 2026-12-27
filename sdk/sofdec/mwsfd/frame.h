// output frame planes and Sofdec header metadata
#ifndef SOFDEC_MWSFD_FRAME_H
#define SOFDEC_MWSFD_FRAME_H

#ifdef __cplusplus
extern "C" {
#endif

struct MwsfdHandle;

// a picture's planes: luma, Cb and Cr. each chroma plane is half as wide and
// half as high as the luma
typedef struct MwsfdPicturePlanes {
    unsigned char *planes[3];
    int pitches[3]; // in bytes
} MwsfdPicturePlanes;

// forget the headers of the last movies
void mwsffrm_reset_headers(struct MwsfdHandle *ply);
// register a callback on ply->sfd to save movie headers in ply->headers. the
// callback survives a rebuild. a null ply->sfd would install it on every active
// SFD handle
void mwsffrm_set_header_callback(struct MwsfdHandle *ply);
// find the planes of a width by height picture in SFD_BUFFER_PLANAR's layout
void mwsffrm_picture_planes(unsigned char *image, int width, int height,
                            MwsfdPicturePlanes *out);

#ifdef __cplusplus
}
#endif

#endif
