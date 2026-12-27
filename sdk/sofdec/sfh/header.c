// Sofdec header handles and field access

#include <string.h>
#include "sofdec/sfh/header.h"
#include "sofdec/sfh/header/text.inc"

#define FEATURES_HELD 1 // SfhVideoFormat.features where it holds them
// what the queries of a type, a codec, N, M and the alpha give for none
#define NO_VALUE (-1)
#define GOP_MOST 63 // the largest N or M they give

// nothing reads these two
const char sfh_version[32] = {
#include "sofdec/sfh/header/sfh_version.inc"
};
const char sfh_copyright[32] = {
#include "sofdec/sfh/header/sfh_copyright.inc"
};

// SFH_Init sets it, and nothing reads it
const char *sfh_version_text = NULL;

int sfh_init_count = 0; // 1 once SFH_Init has run

int sfh_handle_max = 0; // the handles in sfh_handles

int sfh_handle_count = 0; // those open

SfhHandle *sfh_handles = NULL;

static int sfh_is_sofdec(const SfhHandle *sfh)
{
    return sfh->stat < SFH_STAT_INVALID || sfh->stat > SFH_STAT_OPEN;
}

static int sfh_is_readable(const SfhHandle *sfh)
{
    return sfh_is_sofdec(sfh) && (sfh->version == SFH_VERSION_OLD ||
                                  sfh->version >= SFH_VERSION_FEATURES);
}

// return id's kind of stream, an SFH_STREAM_, or 0 for none
static unsigned int sfh_stream_kind(unsigned int id)
{
    if (id >= MPS_STREAM_AUDIO_FIRST && id <= MPS_STREAM_AUDIO_LAST) {
        return SFH_STREAM_AUDIO;
    }
    if (id >= MPS_STREAM_VIDEO_FIRST && id <= MPS_STREAM_VIDEO_LAST) {
        return SFH_STREAM_VIDEO;
    }
    if (id == MPS_STREAM_PRIVATE_1 || id == MPS_STREAM_PRIVATE_2) {
        return SFH_STREAM_PRIVATE;
    }
    return 0;
}

// read the number at text into *number, or 0 where there are no digits. it
// returns where they end
static const char *sfh_read_decimal(const char *text, int *number)
{
    int value = 0;
    int c = *text;
    // @hack redundant: the tests of a dot, a blank and the terminator, which
    // the digits' tests refuse too
    while (c != '.' && c != ' ' && c != '\0' && c >= '0' && c <= '9') {
        value = value * 10 + c - '0';
        c = *++text;
    }
    *number = value;
    return text;
}

// return the rate of an MPEG frame rate code, in frames per 1,000 seconds
static int sfh_picture_rate(int code)
{
    switch (code) {
    case 1:
        return 23976;
    case 2:
        return 24000;
    case 3:
        return 25000;
    case 4:
        return 29970;
    case 5:
        return 30000;
    case 6:
        return 50000;
    case 7:
        return 59940;
    case 8:
        return 60000;
    }
    return 0;
}

void SFH_Init(int count, SfhHandle *handles)
{
    int i;
    if (sfh_init_count > 0) {
        return;
    }
    sfh_init_count++;
    sfh_version_text = SFH_VERSION_TEXT;
    for (i = 0; i < count; i++) {
        handles[i].stat = SFH_STAT_FREE;
        handles[i].header = NULL;
        handles[i].size = 0;
        handles[i].version = 0;
    }
    sfh_handles = handles;
    sfh_handle_max = count;
    sfh_handle_count = 0;
}

SfhHandle *SFH_Create(const SfhHeader *header, int size)
{
    // @hack redundant: a null the loop always replaces with a free handle
    SfhHandle *sfh = NULL;
    int i;
    if (sfh_handle_count >= sfh_handle_max) {
        return NULL;
    }
    for (i = 0; i < sfh_handle_max; i++) {
        sfh = &sfh_handles[i];
        if (sfh->stat == SFH_STAT_FREE) {
            break;
        }
    }
    sfh->header = header;
    sfh->stat = SFH_STAT_OPEN;
    sfh->size = size;
    sfh_handle_count++;
    return sfh;
}

void SFH_Destroy(SfhHandle *sfh)
{
    sfh->stat = SFH_STAT_FREE;
    sfh->header = NULL;
    sfh->size = 0;
    sfh->version = 0;
    sfh_handle_count--;
}

int SFH_IsExistStmId(SfhHandle *sfh, unsigned char id, int *found)
{
    const SfhHeader *header;
    int i;
    *found = 0;
    // @hack spelling: sfh->header is read before the readability check
    header = sfh->header;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    for (i = 0; i < SFH_ELEMENTS; i++) {
        if (header->elements[i].format.id == id) {
            *found = 1;
            return 1;
        }
    }
    // @hack redundant: *found cleared again
    *found = 0;
    return 1;
}

// @hack spelling: the mux and stream queries below take the struct's
// address before the readability check. each could read the field directly
// after the check

int SFH_AnlyHdrSiz(SfhHandle *sfh, int *size)
{
    const SfhMux *mux;
    *size = 0;
    mux = &sfh->header->mux;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *size = mux->header_size;
    return 1;
}

int SFH_AnlyPackType(SfhHandle *sfh, int *type)
{
    const SfhMux *mux;
    *type = NO_VALUE;
    mux = &sfh->header->mux;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *type = mux->pack_type;
    return 1;
}

int SFH_AnlyPketSizLen(SfhHandle *sfh, int *bytes)
{
    const SfhMux *mux;
    *bytes = 0;
    mux = &sfh->header->mux;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *bytes = mux->length_bytes;
    return 1;
}

int SFH_AnlyPackSiz(SfhHandle *sfh, int *size)
{
    const SfhMux *mux;
    *size = 0;
    mux = &sfh->header->mux;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *size = mux->pack_size;
    return 1;
}

int SFH_AnlyNumElemTot(SfhHandle *sfh, int *count)
{
    const SfhStreams *streams;
    *count = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *count = streams->count;
    return 1;
}

int SFH_AnlyNumElemAud(SfhHandle *sfh, int *count)
{
    const SfhStreams *streams;
    *count = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *count = streams->audio;
    return 1;
}

int SFH_AnlyNumElemVid(SfhHandle *sfh, int *count)
{
    const SfhStreams *streams;
    *count = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *count = streams->video;
    return 1;
}

int SFH_AnlyNumElemPrv(SfhHandle *sfh, int *count)
{
    const SfhStreams *streams;
    *count = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *count = streams->private_streams;
    return 1;
}

int SFH_AnlyByteRate(SfhHandle *sfh, int *rate)
{
    const SfhStreams *streams;
    *rate = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    if (sfh->version < SFH_VERSION_FEATURES) {
        return 0;
    }
    *rate = streams->byte_rate;
    return 1;
}

int SFH_AnlyMaxPlyLenAud(SfhHandle *sfh, int *length)
{
    const SfhStreams *streams;
    *length = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *length = streams->max_audio_length;
    return 1;
}

int SFH_AnlyMaxPlyLenVid(SfhHandle *sfh, int *length)
{
    const SfhStreams *streams;
    *length = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *length = streams->max_video_length;
    return 1;
}

int SFH_AnlyMaxFrmNum(SfhHandle *sfh, int *count)
{
    const SfhStreams *streams;
    *count = 0;
    streams = &sfh->header->streams;
    if (!sfh_is_readable(sfh)) {
        return 0;
    }
    *count = streams->max_frames;
    return 1;
}

// return the element matching the stream ID, or null if the ID is absent or the
// header is unreadable
static const SfhElement *sfh_find_element(SfhHandle *sfh, unsigned int id)
{
    // @hack spelling: sfh->header is read before the readability check
    const SfhHeader *header = sfh->header;
    const SfhElement *element;
    const SfhElement *found;
    int i;
    if (!sfh_is_readable(sfh)) {
        return NULL;
    }
    found = NULL;
    for (i = 0; i < SFH_ELEMENTS; i++) {
        element = &header->elements[i];
        if (element->format.id == id) {
            found = element;
            break;
        }
    }
    return found;
}

int SFH_AnlyElemCodecAud(SfhHandle *sfh, unsigned char id, int *codec)
{
    const SfhElement *element;
    *codec = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_AUDIO) {
        return 0;
    }
    *codec = element->format.audio.codec;
    return 1;
}

#define MPEG_AUDIO 1 // for SfhAudioFormat.codec

int SFH_AnlyElemLayer(SfhHandle *sfh, unsigned char id, int *layer)
{
    const SfhElement *element;
    *layer = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_AUDIO) {
        return 0;
    }
    if (element->format.audio.codec != MPEG_AUDIO) {
        return 0;
    }
    *layer = element->format.audio.layer;
    return 1;
}

int SFH_AnlyElemChNum(SfhHandle *sfh, unsigned char id, int *channels)
{
    const SfhElement *element;
    *channels = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_AUDIO) {
        return 0;
    }
    *channels = element->format.audio.channels;
    return 1;
}

int SFH_AnlyElemSmpHz(SfhHandle *sfh, unsigned char id, int *rate)
{
    const SfhElement *element;
    *rate = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_AUDIO) {
        return 0;
    }
    *rate = element->format.audio.sample_rate;
    return 1;
}

int SFH_AnlyElemCodecVid(SfhHandle *sfh, unsigned char id, int *codec)
{
    const SfhElement *element;
    *codec = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_VIDEO) {
        return 0;
    }
    *codec = element->format.video.codec;
    return 1;
}

#define BIT_RATE_NONE 0xffff

int SFH_AnlyElemBitRate(SfhHandle *sfh, unsigned char id, int *rate)
{
    const SfhElement *element;
    int bit_rate;
    *rate = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_VIDEO) {
        return 0;
    }
    bit_rate = element->format.video.bit_rate;
    if (bit_rate == BIT_RATE_NONE) {
        bit_rate = 0;
    }
    *rate = bit_rate;
    return 1;
}

#define DIMENSION_MASK 0xfff // 12 bits
#define SHARED_BITS 4 // bits per dimension in the middle byte of picture_size

int SFH_AnlyElemPicSz(SfhHandle *sfh, unsigned char id, int *width, int *height)
{
    const SfhElement *element;
    const unsigned char *size;
    *width = 0;
    *height = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_VIDEO) {
        return 0;
    }
    size = element->format.video.picture_size;
    *width = size[0];
    *width = (*width << SHARED_BITS | size[1] >> SHARED_BITS) & DIMENSION_MASK;
    *height = size[1];
    *height = (*height << 8 | size[2]) & DIMENSION_MASK;
    return 1;
}

int SFH_AnlyElemPicRate(SfhHandle *sfh, unsigned char id, int *rate)
{
    const SfhElement *element;
    *rate = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (sfh_stream_kind(id) != SFH_STREAM_VIDEO) {
        return 0;
    }
    *rate = sfh_picture_rate(element->format.video.picture_rate);
    return 1;
}

static int sfh_audio_has_features(unsigned int id, const SfhElement *element)
{
    if (sfh_stream_kind(id) != SFH_STREAM_AUDIO) {
        return 0;
    }
    if (element->format.audio.features > FEATURES_HELD) {
        return 0;
    }
    if (element->format.audio.features == 0) {
        return 0;
    }
    return 1;
}

static int sfh_video_has_features(unsigned int id, const SfhElement *element)
{
    if (sfh_stream_kind(id) != SFH_STREAM_VIDEO) {
        return 0;
    }
    if (element->format.video.features > FEATURES_HELD) {
        return 0;
    }
    if (element->format.video.features == 0) {
        return 0;
    }
    return 1;
}

int SFH_IsEffFtrInf(SfhHandle *sfh, unsigned char id, int *has)
{
    const SfhElement *element;
    if (sfh->version < SFH_VERSION_FEATURES) {
        return 0;
    }
    switch (sfh_stream_kind(id)) {
    case SFH_STREAM_AUDIO:
        element = sfh_find_element(sfh, id);
        if (element == NULL) {
            return 0;
        }
        *has = sfh_audio_has_features(id, element);
        return 1;
    case SFH_STREAM_VIDEO:
        element = sfh_find_element(sfh, id);
        if (element == NULL) {
            return 0;
        }
        *has = sfh_video_has_features(id, element);
        return 1;
    }
    return 0;
}

// copy the header's tool to out, with a terminator. it returns 1, or 0 where
// the header isn't Sofdec's
static int sfh_copy_tool(SfhHandle *sfh, char *out)
{
    // @hack spelling: text points at the tool field before sfh_is_sofdec runs
    const char *text = sfh->header->tool;
    if (!sfh_is_sofdec(sfh)) {
        return 0;
    }
    memset(out, 0, sizeof(sfh->header->tool) + 1);
    memcpy(out, text, sizeof(sfh->header->tool));
    return 1;
}

// read the version after text's version mark. it returns 0 without a mark
static int sfh_parse_tool_version(const char *text, int *major, int *minor)
{
    text = strstr(text, VERSION_MARK_TEXT);
    if (text == NULL) {
        return 0;
    }
    text = sfh_read_decimal(text + sizeof(VERSION_MARK_TEXT) - 1, major);
    // @bug memory: if the major version ends at the terminator, ++text steps
    // past it. parsing the minor version then reads beyond the string and, for
    // a full tool field, beyond the local copy in SFH_AnlyHdrToolVer
    ++text;
    // @hack redundant: both branches yield text
    sfh_read_decimal(text ? text : text, minor);
    return 1;
}

int SFH_AnlyHdrToolVer(SfhHandle *sfh, int *major, int *minor)
{
    const SfhHeader *header;
    char text[sizeof(sfh->header->tool) + 1];
    int header_major;
    int header_minor;
    int text_major;
    int text_minor;
    *major = 0;
    *minor = 0;
    if (!sfh_copy_tool(sfh, text)) {
        return 0;
    }
    // @hack spelling: the header version is read before parsing the tool
    // version
    header = sfh->header;
    header_major = header->version_major;
    header_minor = header->version_minor;
    if (!sfh_parse_tool_version(text, &text_major, &text_minor)) {
        return 0;
    }
    if (SFH_VERSION(header_major, header_minor) >=
        SFH_VERSION(text_major, text_minor)) {
        *major = header_major;
        *minor = header_minor;
    } else {
        *major = text_major;
        *minor = text_minor;
    }
    return 1;
}

int SFH_AnlyFtrColType(SfhHandle *sfh, unsigned char id, int *type)
{
    const SfhElement *element;
    *type = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *type = element->format.video.color_type;
    return 1;
}

int SFH_AnlyFtrPicType(SfhHandle *sfh, unsigned char id, int *type)
{
    const SfhElement *element;
    *type = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *type = element->format.video.picture_type;
    return 1;
}

int SFH_AnlyFtrFixFlg(SfhHandle *sfh, unsigned char id, int *fixed)
{
    const SfhElement *element;
    *fixed = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *fixed = element->format.video.fixed;
    return 1;
}

int SFH_AnlyFtrShcFixFlg(SfhHandle *sfh, unsigned char id, int *fixed)
{
    const SfhElement *element;
    *fixed = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *fixed = element->format.video.fixed_shc;
    return 1;
}

int SFH_AnlyFtrExpand(SfhHandle *sfh, unsigned char id, int *expand)
{
    const SfhElement *element;
    *expand = 0;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *expand = element->format.video.expand;
    return 1;
}

int SFH_AnlyFtrGopN(SfhHandle *sfh, unsigned char id, int *n)
{
    const SfhElement *element;
    *n = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *n = element->format.video.gop_n;
    if (*n > GOP_MOST) {
        *n = NO_VALUE;
    }
    return 1;
}

int SFH_AnlyFtrGopM(SfhHandle *sfh, unsigned char id, int *m)
{
    const SfhElement *element;
    *m = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    *m = element->format.video.gop_m;
    if (*m > GOP_MOST) {
        *m = NO_VALUE;
    }
    return 1;
}

#define SFH_VERSION_ALPHA SFH_VERSION(2, 10) // the first to give the alpha

int sfh_get_video_alpha(SfhHandle *sfh, unsigned char id, int *alpha)
{
    const SfhElement *element;
    *alpha = NO_VALUE;
    element = sfh_find_element(sfh, id);
    if (element == NULL) {
        return 0;
    }
    if (!sfh_video_has_features(id, element)) {
        return 0;
    }
    if (sfh->version < SFH_VERSION_ALPHA) {
        return 0;
    }
    *alpha = element->format.video.alpha;
    return 1;
}

int SFH_IsSfdHeader(SfhHandle *sfh, int *is_sfd)
{
    int major;
    int minor;
    const char *name;
    *is_sfd = 0;
    // @hack spelling: name points at the header's name field before the state
    // and size checks
    name = sfh->header->name;
    if (sfh->stat == SFH_STAT_FREE) {
        return 0;
    }
    if (sfh->size < SFH_HEADER_SIZE) {
        sfh->stat = SFH_STAT_INVALID;
        return 0;
    }
    // @hack redundant: a test of name whose two arms both give name
    if (memcmp(name ? name : name, SOFDEC_NAME_TEXT,
               sizeof(sfh->header->name)) != 0) {
        sfh->stat = SFH_STAT_INVALID;
        return 0;
    }
    sfh->stat = SFH_STAT_SOFDEC;
    if (!SFH_AnlyHdrToolVer(sfh, &major, &minor)) {
        return 0;
    }
    sfh->version = SFH_VERSION(major, minor);
    *is_sfd = 1;
    return 1;
}
