// SFH reads the Sofdec header from a private packet in the MPEG system stream

#include "sofdec/mps/mps.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/mps_track.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfh/header.h"
#include "sofdec/uty.h"

// SFD_COND_HEADER_CALLBACK's function
typedef void (*SfdHeaderHook)(void *object, const unsigned char *data,
                              int size);

#define SFD_SFH_HANDLES 32

SfhHandle sfd_sfh_handles[SFD_SFH_HANDLES] = {0};

void SFHDS_Init(void)
{
    SFH_Init(SFD_SFH_HANDLES, sfd_sfh_handles);
}

void SFHDS_InitFhd(SfdFileHeader *header)
{
    header->valid = 0;
    header->major = 0;
    header->minor = 0;
    header->byte_rate = 0;
    header->raw_size = 0;
}

void SFHDS_FinishFhd(SfdFileHeader *header)
{
    header->valid = 0;
    header->byte_rate = 0;
    header->raw_size = 0;
}

// return 1 where the size bytes at data begin with a Sofdec header, else 0. it
// is 0 too when SFH has no handle free
int sfd_is_sofdec_header(const SfhHeader *data, int size)
{
    int is_sfd;
    SfhHandle *h = SFH_Create(data, size);
    if (h == 0) {
        return 0;
    }
    if (SFH_IsSfdHeader(h, &is_sfd) == 0) {
        is_sfd = 0;
    }
    SFH_Destroy(h);
    return is_sfd;
}

// return the first stream id from first to last that the header lists, or 0
static int sfd_header_first_stream(SfhHandle *h, int first, int last)
{
    int id;
    int found;
    for (id = first; id <= last; id++) {
        if (SFH_IsExistStmId(h, id, &found) != 0 && found != 0) {
            return id;
        }
    }
    return 0;
}

int SFHDS_GetMuxVerNum(SfdHandle *sfd)
{
    if (sfd->header.valid == 0) {
        return 0;
    }
    return SFH_VERSION(sfd->header.major, sfd->header.minor);
}

int SFHDS_GetColType(SfdHandle *sfd)
{
    if (sfd->header.valid == 0) {
        return SFD_NO_COLOR_TYPE;
    }
    if (sfd->header.video.has_features == 0) {
        return SFD_NO_COLOR_TYPE;
    }
    return sfd->header.video.color;
}

static void sfd_header_read_mux(SfhHandle *h, SfdFileHeader *header)
{
    int value;
    header->header_size =
        SFH_AnlyHdrSiz(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    header->pack_type =
        SFH_AnlyPackType(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    header->length_bytes =
        SFH_AnlyPketSizLen(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    if (header->length_bytes == SFD_HEADER_UNREAD) {
        header->length_bytes = MPS_LENGTH_BYTES;
    }
    header->pack_size =
        SFH_AnlyPackSiz(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
}

static void sfd_header_read_streams(SfhHandle *h, SfdHeaderStreams *streams)
{
    int value;
    streams->elements =
        SFH_AnlyNumElemTot(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    streams->counts.audio =
        SFH_AnlyNumElemAud(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    streams->counts.video =
        SFH_AnlyNumElemVid(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    streams->counts.private_streams =
        SFH_AnlyNumElemPrv(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    streams->max_audio_length =
        SFH_AnlyMaxPlyLenAud(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    streams->max_video_length =
        SFH_AnlyMaxPlyLenVid(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
    streams->max_frames =
        SFH_AnlyMaxFrmNum(h, &value) == 0 ? SFD_HEADER_UNREAD : value;
}

static void sfd_header_read_audio(SfhHandle *h, int id, SfdAudioHeader *audio)
{
    int value;
    if (id == 0) {
        return;
    }
    audio->codec =
        SFH_AnlyElemCodecAud(h, id, &value) == 0 ? SFD_HEADER_UNREAD : value;
    audio->layer =
        SFH_AnlyElemLayer(h, id, &value) == 0 ? SFD_HEADER_UNREAD : value;
    audio->channels =
        SFH_AnlyElemChNum(h, id, &value) == 0 ? SFD_HEADER_UNREAD : value;
    audio->sample_rate =
        SFH_AnlyElemSmpHz(h, id, &value) == 0 ? SFD_HEADER_UNREAD : value;
}

// declare value for query and store it in the destination. if query returns 0,
// store SFD_HEADER_UNREAD instead
#define READ_VIDEO(to, query)                                                  \
    {                                                                          \
        int value;                                                             \
        to = (query) == 0 ? SFD_HEADER_UNREAD : value;                         \
    }

static void sfd_header_read_video(SfhHandle *h, int id, SfdVideoHeader *video)
{
    int has_features;
    READ_VIDEO(video->codec, SFH_AnlyElemCodecVid(h, id, &value));
    READ_VIDEO(video->bit_rate, SFH_AnlyElemBitRate(h, id, &value));
    if (SFH_AnlyElemPicSz(h, id, &video->width, &video->height) == 0) {
        video->width = SFD_HEADER_UNREAD;
        video->height = SFD_HEADER_UNREAD;
    }
    READ_VIDEO(video->picture_rate, SFH_AnlyElemPicRate(h, id, &value));
    if (SFH_IsEffFtrInf(h, id, &has_features) == 0) {
        has_features = 0;
    }
    video->has_features = has_features != 0;
    if (has_features == 0) {
        return;
    }
    READ_VIDEO(video->color, SFH_AnlyFtrColType(h, id, &value));
    READ_VIDEO(video->picture_type, SFH_AnlyFtrPicType(h, id, &value));
    READ_VIDEO(video->fixed, SFH_AnlyFtrFixFlg(h, id, &value));
    READ_VIDEO(video->fixed_shc, SFH_AnlyFtrShcFixFlg(h, id, &value));
    READ_VIDEO(video->expand, SFH_AnlyFtrExpand(h, id, &value));
    READ_VIDEO(video->gop_n, SFH_AnlyFtrGopN(h, id, &value));
    READ_VIDEO(video->gop_m, SFH_AnlyFtrGopM(h, id, &value));
}

static void sfd_header_read(SfhHandle *h, SfdFileHeader *header)
{
    int is_sfd;
    int major;
    int minor;
    int version;
    int byte_rate;
    if (SFH_IsSfdHeader(h, &is_sfd) == 0) {
        return;
    }
    // @hack redundant: is_sfd, which says the same as the result
    if (is_sfd == 0) {
        return;
    }
    if (SFH_AnlyHdrToolVer(h, &major, &minor) == 0) {
        major = 0;
        minor = 0;
    }
    header->major = major;
    header->minor = minor;
    version = SFH_VERSION(major, minor);
    if (SFH_AnlyByteRate(h, &byte_rate) == 0) {
        byte_rate = 0;
    }
    // SFH reads no byte rate below SFH_VERSION_FEATURES, so this negates 0
    if (version < SFH_VERSION_FEATURES) {
        byte_rate = -byte_rate;
    }
    header->byte_rate = byte_rate;
    sfd_header_read_mux(h, header);
    sfd_header_read_streams(h, &header->streams);
    header->private1_id =
        sfd_header_first_stream(h, MPS_STREAM_PRIVATE_1, MPS_STREAM_PRIVATE_1);
    header->private2_id =
        sfd_header_first_stream(h, MPS_STREAM_PRIVATE_2, MPS_STREAM_PRIVATE_2);
    header->audio_id = sfd_header_first_stream(h, MPS_STREAM_AUDIO_FIRST,
                                               MPS_STREAM_AUDIO_LAST);
    header->video_id = sfd_header_first_stream(h, MPS_STREAM_VIDEO_FIRST,
                                               MPS_STREAM_VIDEO_LAST);
    sfd_header_read_audio(h, header->audio_id, &header->audio);
    sfd_header_read_video(h, header->video_id, &header->video);
    header->valid = 1;
}

// return the first movie's saved header, or null after a join or if there is no
// information block
static SfdFileHeader *sfd_header_kept(SfdHandle *sfd)
{
    if (sfd->info.info == 0) {
        return 0;
    }
    if (sfd_mps_joins(sfd) > 0) {
        return 0;
    }
    return &sfd->info.info->header;
}

static void sfd_header_copy_counts(SfdStreamCounts *to,
                                   const SfdStreamCounts *from)
{
    to->audio = from->audio;
    to->video = from->video;
    to->private_streams = from->private_streams;
}

static void sfd_header_parse(SfdFileHeader *header)
{
    SfhHandle *h = SFH_Create((const SfhHeader *)header->raw, header->raw_size);
    if (h != 0) {
        sfd_header_read(h, header);
        SFH_Destroy(h);
    }
}

// tell the hook of the header at data, and keep it where sfd has none. it
// returns 1 where sfd kept it, else 0
static int sfd_header_take(SfdHandle *sfd, const unsigned char *data, int size)
{
    SfdHeaderHook hook =
        (SfdHeaderHook)SFSET_GetCond(sfd, SFD_COND_HEADER_CALLBACK);
    void *object = (void *)SFSET_GetCond(sfd, SFD_COND_HEADER_OBJECT);
    SfdFileHeader *header;
    SfdFileHeader *kept;
    if (hook != 0) {
        hook(object, data, size);
    }
    header = &sfd->header;
    if (header->valid != 0) {
        return 0;
    }
    if (size >= SFH_HEADER_SIZE) {
        size = SFH_HEADER_SIZE;
    }
    UTY_MemcpyByte(header->raw, data, size);
    header->raw_size = size;
    sfd_header_parse(&sfd->header);
    sfd_header_copy_counts(&sfd->movie.counts, &sfd->header.streams.counts);
    kept = sfd_header_kept(sfd);
    if (kept != 0) {
        *kept = *header;
    }
    return 1;
}

void SFHDS_ReprocessHdr(SfdHandle *sfd)
{
    SfdFileHeader *kept = sfd_header_kept(sfd);
    if (kept == 0) {
        return;
    }
    sfd->header = *kept;
    sfd_header_parse(&sfd->header);
    sfd_header_copy_counts(&sfd->movie.counts, &sfd->header.streams.counts);
}

static unsigned int sfd_read_be32(const unsigned char *p)
{
    unsigned int value = *p;
    value = (value << 8) | *++p;
    value = (value << 8) | *++p;
    value = (value << 8) | *++p;
    return value;
}

// the MpsPacket.channel of private stream 2
#define PRIVATE_2_CHANNEL 2
#define START_CODE_PREFIX 0x000001 // the start code's bytes before its id
#define PRIVATE_2_START_CODE (START_CODE_PREFIX << 8 | MPS_STREAM_PRIVATE_2)
// the length field's bytes unless MpsHandle.length_bytes is MPS_LENGTH_BYTES
#define LONG_LENGTH_BYTES 4

// a Sofdec header occupies one pack containing one private stream 2 packet.
// data points to the payload after the pack header, packet start code and
// length field
int SFHDS_SetHdr(SfdHandle *sfd, int channel, const unsigned char *data,
                 int size, int *kept)
{
    *kept = 0;
    if (channel != PRIVATE_2_CHANNEL) {
        return 0;
    }
    data -= MPS_START_CODE_BYTES + MPS_LENGTH_BYTES;
    size += MPS_START_CODE_BYTES + MPS_LENGTH_BYTES;
    if (sfd_read_be32(data) != PRIVATE_2_START_CODE) {
        data -= LONG_LENGTH_BYTES - MPS_LENGTH_BYTES;
        size += LONG_LENGTH_BYTES - MPS_LENGTH_BYTES;
        if (sfd_read_be32(data) != PRIVATE_2_START_CODE) {
            return 0;
        }
    }
    data -= MPS_PACK_BYTES;
    size += MPS_PACK_BYTES;
    if (sfd_is_sofdec_header((const SfhHeader *)data, size) == 0) {
        return 0;
    }
    *kept = sfd_header_take(sfd, data, size);
    return 1;
}
