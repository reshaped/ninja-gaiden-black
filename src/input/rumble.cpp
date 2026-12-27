#include <d3d8types.h>
#include <math.h>
#include <string.h>
#include <xinput.h>
#include "character/move.h"
#include "game/mode.h"
#include "game/play.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/map.h"
#include "math/float_word.h"
#include "math/vector.h"
#include "movie/player.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "ui/results.h"
#include "unit/unit.h"

// each beat holds both motors at fixed speeds. the final beat's steps field
// signals a stop or loop
struct RumbleBeat {
    unsigned short steps;
    unsigned short right;
    unsigned short left;
};

#define PATTERN_END 0xffff
#define PATTERN_AGAIN 0xfffe

// the rows of rumble_requests
#define FOREGROUND_ROW 0
#define BACKGROUND_ROW 1
#define REQUEST_ROWS 2

// reset sets kind and kind_pattern to this empty pattern
#define EMPTY_PATTERN 0x11c
#define NO_PATTERN (-1) // pattern after RUMBLE_REQUEST_END

// one entry per kind with distance falloff
#define FALLOFFS 34

// airborne multiplier for rumble from a world position
#define ALOFT_SCALE 0.5F

struct RumbleRequest {
    const RumbleBeat *next; // next beat
    const float *position; // world position or null for full speed
    int pattern; // index for looping
    int owner; // unit index or RUMBLE_NO_OWNER
    unsigned short steps_left; // excludes this step
    unsigned short right; // current beat
    unsigned short left;
    unsigned short kind;
    unsigned char playing;
    unsigned char pad_19;
    unsigned short kind_pattern; // unused copy of pattern on start
    unsigned char priority;
    unsigned char unk_1d; // always zero, unread
    char pad_1e[2];
};

// full speed through near, then a linear fade to zero at far
struct RumbleFalloff {
    unsigned short kind;
    float near;
    float far;
};

struct RumbleSpeeds {
    unsigned short right;
    unsigned short left;
};

struct RumblePort {
    RumbleSpeeds now; // requested motor speeds this step
    // last speeds processed, even if the controller lacks rumble
    RumbleSpeeds given;
};

extern const RumbleBeat rumble_pattern_23[2] = {
#include "input/rumble/rumble_pattern_23.inc"
};

extern const RumbleBeat rumble_pattern_24[2] = {
#include "input/rumble/rumble_pattern_24.inc"
};

extern const RumbleBeat rumble_pattern_25[2] = {
#include "input/rumble/rumble_pattern_25.inc"
};

extern const RumbleBeat rumble_pattern_26[2] = {
#include "input/rumble/rumble_pattern_26.inc"
};

extern const RumbleBeat rumble_pattern_27[2] = {
#include "input/rumble/rumble_pattern_27.inc"
};

extern const RumbleBeat rumble_pattern_28[2] = {
#include "input/rumble/rumble_pattern_28.inc"
};

extern const RumbleBeat rumble_pattern_29[2] = {
#include "input/rumble/rumble_pattern_29.inc"
};

extern const RumbleBeat rumble_pattern_30[2] = {
#include "input/rumble/rumble_pattern_30.inc"
};

extern const RumbleBeat rumble_pattern_31[2] = {
#include "input/rumble/rumble_pattern_31.inc"
};

extern const RumbleBeat rumble_pattern_32[2] = {
#include "input/rumble/rumble_pattern_32.inc"
};

extern const RumbleBeat rumble_pattern_33[2] = {
#include "input/rumble/rumble_pattern_33.inc"
};

extern const RumbleBeat rumble_pattern_34[2] = {
#include "input/rumble/rumble_pattern_34.inc"
};

extern const RumbleBeat rumble_pattern_35[3] = {
#include "input/rumble/rumble_pattern_35.inc"
};

extern const RumbleBeat rumble_pattern_36[2] = {
#include "input/rumble/rumble_pattern_36.inc"
};

extern const RumbleBeat rumble_pattern_37[3] = {
#include "input/rumble/rumble_pattern_37.inc"
};

extern const RumbleBeat rumble_pattern_38[6] = {
#include "input/rumble/rumble_pattern_38.inc"
};

extern const RumbleBeat rumble_pattern_39[2] = {
#include "input/rumble/rumble_pattern_39.inc"
};

extern const RumbleBeat rumble_pattern_40[3] = {
#include "input/rumble/rumble_pattern_40.inc"
};

extern const RumbleBeat rumble_pattern_41[40] = {
#include "input/rumble/rumble_pattern_41.inc"
};

extern const RumbleBeat rumble_pattern_42[5] = {
#include "input/rumble/rumble_pattern_42.inc"
};

extern const RumbleBeat rumble_pattern_43[3] = {
#include "input/rumble/rumble_pattern_43.inc"
};

extern const RumbleBeat rumble_pattern_44[2] = {
#include "input/rumble/rumble_pattern_44.inc"
};

extern const RumbleBeat rumble_pattern_45[3] = {
#include "input/rumble/rumble_pattern_45.inc"
};

extern const RumbleBeat rumble_pattern_46[3] = {
#include "input/rumble/rumble_pattern_46.inc"
};

extern const RumbleBeat rumble_pattern_47[20] = {
#include "input/rumble/rumble_pattern_47.inc"
};

extern const RumbleBeat rumble_pattern_48[3] = {
#include "input/rumble/rumble_pattern_48.inc"
};

extern const RumbleBeat rumble_pattern_49[2] = {
#include "input/rumble/rumble_pattern_49.inc"
};

extern const RumbleBeat rumble_pattern_50[4] = {
#include "input/rumble/rumble_pattern_50.inc"
};

extern const RumbleBeat rumble_pattern_51[4] = {
#include "input/rumble/rumble_pattern_51.inc"
};

extern const RumbleBeat rumble_pattern_52[40] = {
#include "input/rumble/rumble_pattern_52.inc"
};

extern const RumbleBeat rumble_pattern_53[50] = {
#include "input/rumble/rumble_pattern_53.inc"
};

extern const RumbleBeat rumble_pattern_54[4] = {
#include "input/rumble/rumble_pattern_54.inc"
};

extern const RumbleBeat rumble_pattern_55[23] = {
#include "input/rumble/rumble_pattern_55.inc"
};

extern const RumbleBeat rumble_pattern_56[3] = {
#include "input/rumble/rumble_pattern_56.inc"
};

extern const RumbleBeat rumble_pattern_57[10] = {
#include "input/rumble/rumble_pattern_57.inc"
};

extern const RumbleBeat rumble_pattern_58[3] = {
#include "input/rumble/rumble_pattern_58.inc"
};

extern const RumbleBeat rumble_pattern_59[8] = {
#include "input/rumble/rumble_pattern_59.inc"
};

extern const RumbleBeat rumble_pattern_60[5] = {
#include "input/rumble/rumble_pattern_60.inc"
};

extern const RumbleBeat rumble_pattern_61[20] = {
#include "input/rumble/rumble_pattern_61.inc"
};

extern const RumbleBeat rumble_pattern_62[6] = {
#include "input/rumble/rumble_pattern_62.inc"
};

extern const RumbleBeat rumble_pattern_63[47] = {
#include "input/rumble/rumble_pattern_63.inc"
};

extern const RumbleBeat rumble_pattern_64[7] = {
#include "input/rumble/rumble_pattern_64.inc"
};

extern const RumbleBeat rumble_pattern_65[39] = {
#include "input/rumble/rumble_pattern_65.inc"
};

extern const RumbleBeat rumble_pattern_66[52] = {
#include "input/rumble/rumble_pattern_66.inc"
};

extern const RumbleBeat rumble_pattern_67[50] = {
#include "input/rumble/rumble_pattern_67.inc"
};

extern const RumbleBeat rumble_pattern_68[68] = {
#include "input/rumble/rumble_pattern_68.inc"
};

extern const RumbleBeat rumble_pattern_69[7] = {
#include "input/rumble/rumble_pattern_69.inc"
};

extern const RumbleBeat rumble_pattern_70[5] = {
#include "input/rumble/rumble_pattern_70.inc"
};

extern const RumbleBeat rumble_pattern_71[2] = {
#include "input/rumble/rumble_pattern_71.inc"
};

extern const RumbleBeat rumble_pattern_72[97] = {
#include "input/rumble/rumble_pattern_72.inc"
};

extern const RumbleBeat rumble_pattern_73[54] = {
#include "input/rumble/rumble_pattern_73.inc"
};

extern const RumbleBeat rumble_pattern_74[86] = {
#include "input/rumble/rumble_pattern_74.inc"
};

extern const RumbleBeat rumble_pattern_75[4] = {
#include "input/rumble/rumble_pattern_75.inc"
};

extern const RumbleBeat rumble_pattern_76[65] = {
#include "input/rumble/rumble_pattern_76.inc"
};

extern const RumbleBeat rumble_pattern_77[27] = {
#include "input/rumble/rumble_pattern_77.inc"
};

extern const RumbleBeat rumble_pattern_78[28] = {
#include "input/rumble/rumble_pattern_78.inc"
};

extern const RumbleBeat rumble_pattern_79[5] = {
#include "input/rumble/rumble_pattern_79.inc"
};

extern const RumbleBeat rumble_pattern_80[8] = {
#include "input/rumble/rumble_pattern_80.inc"
};

extern const RumbleBeat rumble_pattern_81[9] = {
#include "input/rumble/rumble_pattern_81.inc"
};

extern const RumbleBeat rumble_pattern_82[51] = {
#include "input/rumble/rumble_pattern_82.inc"
};

extern const RumbleBeat rumble_pattern_83[3] = {
#include "input/rumble/rumble_pattern_83.inc"
};

extern const RumbleBeat rumble_pattern_4[2] = {
#include "input/rumble/rumble_pattern_4.inc"
};

extern const RumbleBeat rumble_pattern_20[2] = {
#include "input/rumble/rumble_pattern_20.inc"
};

extern const RumbleBeat rumble_pattern_21[2] = {
#include "input/rumble/rumble_pattern_21.inc"
};

extern const RumbleBeat rumble_pattern_22[5] = {
#include "input/rumble/rumble_pattern_22.inc"
};

extern const RumbleBeat rumble_pattern_84[4] = {
#include "input/rumble/rumble_pattern_84.inc"
};

extern const RumbleBeat rumble_pattern_85[6] = {
#include "input/rumble/rumble_pattern_85.inc"
};

extern const RumbleBeat rumble_pattern_86[4] = {
#include "input/rumble/rumble_pattern_86.inc"
};

extern const RumbleBeat rumble_pattern_87[27] = {
#include "input/rumble/rumble_pattern_87.inc"
};

extern const RumbleBeat rumble_pattern_88[16] = {
#include "input/rumble/rumble_pattern_88.inc"
};

extern const RumbleBeat rumble_pattern_89[11] = {
#include "input/rumble/rumble_pattern_89.inc"
};

extern const RumbleBeat rumble_pattern_90[14] = {
#include "input/rumble/rumble_pattern_90.inc"
};

extern const RumbleBeat rumble_pattern_91[3] = {
#include "input/rumble/rumble_pattern_91.inc"
};

extern const RumbleBeat rumble_pattern_92[6] = {
#include "input/rumble/rumble_pattern_92.inc"
};

extern const RumbleBeat rumble_pattern_93[7] = {
#include "input/rumble/rumble_pattern_93.inc"
};

extern const RumbleBeat rumble_pattern_94[38] = {
#include "input/rumble/rumble_pattern_94.inc"
};

extern const RumbleBeat rumble_pattern_95[17] = {
#include "input/rumble/rumble_pattern_95.inc"
};

extern const RumbleBeat rumble_pattern_96[28] = {
#include "input/rumble/rumble_pattern_96.inc"
};

extern const RumbleBeat rumble_pattern_97[6] = {
#include "input/rumble/rumble_pattern_97.inc"
};

extern const RumbleBeat rumble_pattern_98[10] = {
#include "input/rumble/rumble_pattern_98.inc"
};

extern const RumbleBeat rumble_pattern_99[23] = {
#include "input/rumble/rumble_pattern_99.inc"
};

extern const RumbleBeat rumble_pattern_100[25] = {
#include "input/rumble/rumble_pattern_100.inc"
};

extern const RumbleBeat rumble_pattern_101[19] = {
#include "input/rumble/rumble_pattern_101.inc"
};

extern const RumbleBeat rumble_pattern_102[11] = {
#include "input/rumble/rumble_pattern_102.inc"
};

extern const RumbleBeat rumble_pattern_103[4] = {
#include "input/rumble/rumble_pattern_103.inc"
};

extern const RumbleBeat rumble_pattern_104[21] = {
#include "input/rumble/rumble_pattern_104.inc"
};

extern const RumbleBeat rumble_pattern_105[42] = {
#include "input/rumble/rumble_pattern_105.inc"
};

extern const RumbleBeat rumble_pattern_106[15] = {
#include "input/rumble/rumble_pattern_106.inc"
};

extern const RumbleBeat rumble_pattern_107[36] = {
#include "input/rumble/rumble_pattern_107.inc"
};

extern const RumbleBeat rumble_pattern_108[18] = {
#include "input/rumble/rumble_pattern_108.inc"
};

extern const RumbleBeat rumble_pattern_109[22] = {
#include "input/rumble/rumble_pattern_109.inc"
};

extern const RumbleBeat rumble_pattern_110[4] = {
#include "input/rumble/rumble_pattern_110.inc"
};

extern const RumbleBeat rumble_pattern_111[25] = {
#include "input/rumble/rumble_pattern_111.inc"
};

extern const RumbleBeat rumble_pattern_112[11] = {
#include "input/rumble/rumble_pattern_112.inc"
};

extern const RumbleBeat rumble_pattern_113[4] = {
#include "input/rumble/rumble_pattern_113.inc"
};

extern const RumbleBeat rumble_pattern_114[26] = {
#include "input/rumble/rumble_pattern_114.inc"
};

extern const RumbleBeat rumble_pattern_115[5] = {
#include "input/rumble/rumble_pattern_115.inc"
};

extern const RumbleBeat rumble_pattern_116[4] = {
#include "input/rumble/rumble_pattern_116.inc"
};

extern const RumbleBeat rumble_pattern_117[15] = {
#include "input/rumble/rumble_pattern_117.inc"
};

extern const RumbleBeat rumble_pattern_118[19] = {
#include "input/rumble/rumble_pattern_118.inc"
};

extern const RumbleBeat rumble_pattern_119[3] = {
#include "input/rumble/rumble_pattern_119.inc"
};

extern const RumbleBeat rumble_pattern_120[3] = {
#include "input/rumble/rumble_pattern_120.inc"
};

extern const RumbleBeat rumble_pattern_121[4] = {
#include "input/rumble/rumble_pattern_121.inc"
};

extern const RumbleBeat rumble_pattern_122[4] = {
#include "input/rumble/rumble_pattern_122.inc"
};

extern const RumbleBeat rumble_pattern_123[5] = {
#include "input/rumble/rumble_pattern_123.inc"
};

extern const RumbleBeat rumble_pattern_124[4] = {
#include "input/rumble/rumble_pattern_124.inc"
};

extern const RumbleBeat rumble_pattern_125[34] = {
#include "input/rumble/rumble_pattern_125.inc"
};

extern const RumbleBeat rumble_pattern_126[6] = {
#include "input/rumble/rumble_pattern_126.inc"
};

extern const RumbleBeat rumble_pattern_127[29] = {
#include "input/rumble/rumble_pattern_127.inc"
};

extern const RumbleBeat rumble_pattern_128[36] = {
#include "input/rumble/rumble_pattern_128.inc"
};

extern const RumbleBeat rumble_pattern_129[41] = {
#include "input/rumble/rumble_pattern_129.inc"
};

extern const RumbleBeat rumble_pattern_130[6] = {
#include "input/rumble/rumble_pattern_130.inc"
};

extern const RumbleBeat rumble_pattern_131[14] = {
#include "input/rumble/rumble_pattern_131.inc"
};

extern const RumbleBeat rumble_pattern_132[63] = {
#include "input/rumble/rumble_pattern_132.inc"
};

extern const RumbleBeat rumble_pattern_133[5] = {
#include "input/rumble/rumble_pattern_133.inc"
};

extern const RumbleBeat rumble_pattern_134[65] = {
#include "input/rumble/rumble_pattern_134.inc"
};

extern const RumbleBeat rumble_pattern_135[25] = {
#include "input/rumble/rumble_pattern_135.inc"
};

extern const RumbleBeat rumble_pattern_136[2] = {
#include "input/rumble/rumble_pattern_136.inc"
};

extern const RumbleBeat rumble_pattern_137[11] = {
#include "input/rumble/rumble_pattern_137.inc"
};

extern const RumbleBeat rumble_pattern_138[64] = {
#include "input/rumble/rumble_pattern_138.inc"
};

extern const RumbleBeat rumble_pattern_139[57] = {
#include "input/rumble/rumble_pattern_139.inc"
};

extern const RumbleBeat rumble_pattern_140[22] = {
#include "input/rumble/rumble_pattern_140.inc"
};

extern const RumbleBeat rumble_pattern_141[43] = {
#include "input/rumble/rumble_pattern_141.inc"
};

extern const RumbleBeat rumble_pattern_142[71] = {
#include "input/rumble/rumble_pattern_142.inc"
};

extern const RumbleBeat rumble_pattern_143[10] = {
#include "input/rumble/rumble_pattern_143.inc"
};

extern const RumbleBeat rumble_pattern_144[49] = {
#include "input/rumble/rumble_pattern_144.inc"
};

extern const RumbleBeat rumble_pattern_145[9] = {
#include "input/rumble/rumble_pattern_145.inc"
};

extern const RumbleBeat rumble_pattern_146[122] = {
#include "input/rumble/rumble_pattern_146.inc"
};

extern const RumbleBeat rumble_pattern_147[10] = {
#include "input/rumble/rumble_pattern_147.inc"
};

extern const RumbleBeat rumble_pattern_148[25] = {
#include "input/rumble/rumble_pattern_148.inc"
};

extern const RumbleBeat rumble_pattern_149[26] = {
#include "input/rumble/rumble_pattern_149.inc"
};

extern const RumbleBeat rumble_pattern_150[34] = {
#include "input/rumble/rumble_pattern_150.inc"
};

extern const RumbleBeat rumble_pattern_151[12] = {
#include "input/rumble/rumble_pattern_151.inc"
};

extern const RumbleBeat rumble_pattern_152[20] = {
#include "input/rumble/rumble_pattern_152.inc"
};

extern const RumbleBeat rumble_pattern_153[11] = {
#include "input/rumble/rumble_pattern_153.inc"
};

extern const RumbleBeat rumble_pattern_154[14] = {
#include "input/rumble/rumble_pattern_154.inc"
};

extern const RumbleBeat rumble_pattern_155[4] = {
#include "input/rumble/rumble_pattern_155.inc"
};

extern const RumbleBeat rumble_pattern_156[100] = {
#include "input/rumble/rumble_pattern_156.inc"
};

extern const RumbleBeat rumble_pattern_157[27] = {
#include "input/rumble/rumble_pattern_157.inc"
};

extern const RumbleBeat rumble_pattern_158[13] = {
#include "input/rumble/rumble_pattern_158.inc"
};

extern const RumbleBeat rumble_pattern_159[69] = {
#include "input/rumble/rumble_pattern_159.inc"
};

extern const RumbleBeat rumble_pattern_160[25] = {
#include "input/rumble/rumble_pattern_160.inc"
};

extern const RumbleBeat rumble_pattern_161[37] = {
#include "input/rumble/rumble_pattern_161.inc"
};

extern const RumbleBeat rumble_pattern_162[121] = {
#include "input/rumble/rumble_pattern_162.inc"
};

extern const RumbleBeat rumble_pattern_163[20] = {
#include "input/rumble/rumble_pattern_163.inc"
};

extern const RumbleBeat rumble_pattern_164[4] = {
#include "input/rumble/rumble_pattern_164.inc"
};

extern const RumbleBeat rumble_pattern_165[50] = {
#include "input/rumble/rumble_pattern_165.inc"
};

extern const RumbleBeat rumble_pattern_166[30] = {
#include "input/rumble/rumble_pattern_166.inc"
};

extern const RumbleBeat rumble_pattern_167[60] = {
#include "input/rumble/rumble_pattern_167.inc"
};

extern const RumbleBeat rumble_pattern_168[18] = {
#include "input/rumble/rumble_pattern_168.inc"
};

extern const RumbleBeat rumble_pattern_169[75] = {
#include "input/rumble/rumble_pattern_169.inc"
};

extern const RumbleBeat rumble_pattern_170[47] = {
#include "input/rumble/rumble_pattern_170.inc"
};

extern const RumbleBeat rumble_pattern_171[122] = {
#include "input/rumble/rumble_pattern_171.inc"
};

extern const RumbleBeat rumble_pattern_172[31] = {
#include "input/rumble/rumble_pattern_172.inc"
};

extern const RumbleBeat rumble_pattern_173[103] = {
#include "input/rumble/rumble_pattern_173.inc"
};

extern const RumbleBeat rumble_pattern_174[53] = {
#include "input/rumble/rumble_pattern_174.inc"
};

extern const RumbleBeat rumble_pattern_175[18] = {
#include "input/rumble/rumble_pattern_175.inc"
};

extern const RumbleBeat rumble_pattern_176[13] = {
#include "input/rumble/rumble_pattern_176.inc"
};

extern const RumbleBeat rumble_pattern_177[28] = {
#include "input/rumble/rumble_pattern_177.inc"
};

extern const RumbleBeat rumble_pattern_178[46] = {
#include "input/rumble/rumble_pattern_178.inc"
};

extern const RumbleBeat rumble_pattern_179[51] = {
#include "input/rumble/rumble_pattern_179.inc"
};

extern const RumbleBeat rumble_pattern_180[77] = {
#include "input/rumble/rumble_pattern_180.inc"
};

extern const RumbleBeat rumble_pattern_181[57] = {
#include "input/rumble/rumble_pattern_181.inc"
};

extern const RumbleBeat rumble_pattern_182[4] = {
#include "input/rumble/rumble_pattern_182.inc"
};

extern const RumbleBeat rumble_pattern_183[51] = {
#include "input/rumble/rumble_pattern_183.inc"
};

extern const RumbleBeat rumble_pattern_184[53] = {
#include "input/rumble/rumble_pattern_184.inc"
};

extern const RumbleBeat rumble_pattern_185[14] = {
#include "input/rumble/rumble_pattern_185.inc"
};

extern const RumbleBeat rumble_pattern_186[35] = {
#include "input/rumble/rumble_pattern_186.inc"
};

extern const RumbleBeat rumble_pattern_187[38] = {
#include "input/rumble/rumble_pattern_187.inc"
};

extern const RumbleBeat rumble_pattern_188[15] = {
#include "input/rumble/rumble_pattern_188.inc"
};

extern const RumbleBeat rumble_pattern_189[35] = {
#include "input/rumble/rumble_pattern_189.inc"
};

extern const RumbleBeat rumble_pattern_190[21] = {
#include "input/rumble/rumble_pattern_190.inc"
};

extern const RumbleBeat rumble_pattern_191[21] = {
#include "input/rumble/rumble_pattern_191.inc"
};

extern const RumbleBeat rumble_pattern_192[15] = {
#include "input/rumble/rumble_pattern_192.inc"
};

extern const RumbleBeat rumble_pattern_193[5] = {
#include "input/rumble/rumble_pattern_193.inc"
};

extern const RumbleBeat rumble_pattern_194[4] = {
#include "input/rumble/rumble_pattern_194.inc"
};

extern const RumbleBeat rumble_pattern_195[81] = {
#include "input/rumble/rumble_pattern_195.inc"
};

extern const RumbleBeat rumble_pattern_196[23] = {
#include "input/rumble/rumble_pattern_196.inc"
};

extern const RumbleBeat rumble_pattern_197[60] = {
#include "input/rumble/rumble_pattern_197.inc"
};

extern const RumbleBeat rumble_pattern_198[25] = {
#include "input/rumble/rumble_pattern_198.inc"
};

extern const RumbleBeat rumble_pattern_199[29] = {
#include "input/rumble/rumble_pattern_199.inc"
};

extern const RumbleBeat rumble_pattern_200[25] = {
#include "input/rumble/rumble_pattern_200.inc"
};

extern const RumbleBeat rumble_pattern_201[60] = {
#include "input/rumble/rumble_pattern_201.inc"
};

extern const RumbleBeat rumble_pattern_202[101] = {
#include "input/rumble/rumble_pattern_202.inc"
};

extern const RumbleBeat rumble_pattern_203[124] = {
#include "input/rumble/rumble_pattern_203.inc"
};

extern const RumbleBeat rumble_pattern_204[27] = {
#include "input/rumble/rumble_pattern_204.inc"
};

extern const RumbleBeat rumble_pattern_205[49] = {
#include "input/rumble/rumble_pattern_205.inc"
};

extern const RumbleBeat rumble_pattern_206[5] = {
#include "input/rumble/rumble_pattern_206.inc"
};

extern const RumbleBeat rumble_pattern_207[21] = {
#include "input/rumble/rumble_pattern_207.inc"
};

extern const RumbleBeat rumble_pattern_208[26] = {
#include "input/rumble/rumble_pattern_208.inc"
};

extern const RumbleBeat rumble_pattern_209[69] = {
#include "input/rumble/rumble_pattern_209.inc"
};

extern const RumbleBeat rumble_pattern_210[83] = {
#include "input/rumble/rumble_pattern_210.inc"
};

extern const RumbleBeat rumble_pattern_211[47] = {
#include "input/rumble/rumble_pattern_211.inc"
};

extern const RumbleBeat rumble_pattern_212[19] = {
#include "input/rumble/rumble_pattern_212.inc"
};

extern const RumbleBeat rumble_pattern_213[8] = {
#include "input/rumble/rumble_pattern_213.inc"
};

extern const RumbleBeat rumble_pattern_214[55] = {
#include "input/rumble/rumble_pattern_214.inc"
};

extern const RumbleBeat rumble_pattern_215[39] = {
#include "input/rumble/rumble_pattern_215.inc"
};

extern const RumbleBeat rumble_pattern_216[128] = {
#include "input/rumble/rumble_pattern_216.inc"
};

extern const RumbleBeat rumble_pattern_217[19] = {
#include "input/rumble/rumble_pattern_217.inc"
};

extern const RumbleBeat rumble_pattern_218[148] = {
#include "input/rumble/rumble_pattern_218.inc"
};

extern const RumbleBeat rumble_pattern_219[125] = {
#include "input/rumble/rumble_pattern_219.inc"
};

extern const RumbleBeat rumble_pattern_220[87] = {
#include "input/rumble/rumble_pattern_220.inc"
};

extern const RumbleBeat rumble_pattern_221[15] = {
#include "input/rumble/rumble_pattern_221.inc"
};

extern const RumbleBeat rumble_pattern_222[112] = {
#include "input/rumble/rumble_pattern_222.inc"
};

extern const RumbleBeat rumble_pattern_223[119] = {
#include "input/rumble/rumble_pattern_223.inc"
};

extern const RumbleBeat rumble_pattern_224[60] = {
#include "input/rumble/rumble_pattern_224.inc"
};

extern const RumbleBeat rumble_pattern_225[55] = {
#include "input/rumble/rumble_pattern_225.inc"
};

extern const RumbleBeat rumble_pattern_226[86] = {
#include "input/rumble/rumble_pattern_226.inc"
};

extern const RumbleBeat rumble_pattern_227[73] = {
#include "input/rumble/rumble_pattern_227.inc"
};

extern const RumbleBeat rumble_pattern_228[38] = {
#include "input/rumble/rumble_pattern_228.inc"
};

extern const RumbleBeat rumble_pattern_229[175] = {
#include "input/rumble/rumble_pattern_229.inc"
};

extern const RumbleBeat rumble_pattern_230[3] = {
#include "input/rumble/rumble_pattern_230.inc"
};

extern const RumbleBeat rumble_pattern_231[13] = {
#include "input/rumble/rumble_pattern_231.inc"
};

extern const RumbleBeat rumble_pattern_232[128] = {
#include "input/rumble/rumble_pattern_232.inc"
};

extern const RumbleBeat rumble_pattern_233[242] = {
#include "input/rumble/rumble_pattern_233.inc"
};

extern const RumbleBeat rumble_pattern_234[201] = {
#include "input/rumble/rumble_pattern_234.inc"
};

extern const RumbleBeat rumble_pattern_235[235] = {
#include "input/rumble/rumble_pattern_235.inc"
};

extern const RumbleBeat rumble_pattern_236[1] = {
#include "input/rumble/rumble_pattern_236.inc"
};

extern const RumbleBeat rumble_pattern_237[119] = {
#include "input/rumble/rumble_pattern_237.inc"
};

extern const RumbleBeat rumble_pattern_238[62] = {
#include "input/rumble/rumble_pattern_238.inc"
};

extern const RumbleBeat rumble_pattern_239[76] = {
#include "input/rumble/rumble_pattern_239.inc"
};

extern const RumbleBeat rumble_pattern_240[22] = {
#include "input/rumble/rumble_pattern_240.inc"
};

extern const RumbleBeat rumble_pattern_241[6] = {
#include "input/rumble/rumble_pattern_241.inc"
};

extern const RumbleBeat rumble_pattern_242[5] = {
#include "input/rumble/rumble_pattern_242.inc"
};

extern const RumbleBeat rumble_pattern_243[26] = {
#include "input/rumble/rumble_pattern_243.inc"
};

extern const RumbleBeat rumble_pattern_244[4] = {
#include "input/rumble/rumble_pattern_244.inc"
};

extern const RumbleBeat rumble_pattern_245[17] = {
#include "input/rumble/rumble_pattern_245.inc"
};

extern const RumbleBeat rumble_pattern_246[45] = {
#include "input/rumble/rumble_pattern_246.inc"
};

extern const RumbleBeat rumble_pattern_247[11] = {
#include "input/rumble/rumble_pattern_247.inc"
};

extern const RumbleBeat rumble_pattern_248[55] = {
#include "input/rumble/rumble_pattern_248.inc"
};

extern const RumbleBeat rumble_pattern_249[121] = {
#include "input/rumble/rumble_pattern_249.inc"
};

extern const RumbleBeat rumble_pattern_250[17] = {
#include "input/rumble/rumble_pattern_250.inc"
};

extern const RumbleBeat rumble_pattern_251[5] = {
#include "input/rumble/rumble_pattern_251.inc"
};

extern const RumbleBeat rumble_pattern_252[9] = {
#include "input/rumble/rumble_pattern_252.inc"
};

extern const RumbleBeat rumble_pattern_253[5] = {
#include "input/rumble/rumble_pattern_253.inc"
};

extern const RumbleBeat rumble_pattern_254[86] = {
#include "input/rumble/rumble_pattern_254.inc"
};

extern const RumbleBeat rumble_pattern_255[1] = {
#include "input/rumble/rumble_pattern_255.inc"
};

extern const RumbleBeat rumble_pattern_256[68] = {
#include "input/rumble/rumble_pattern_256.inc"
};

extern const RumbleBeat rumble_pattern_257[3] = {
#include "input/rumble/rumble_pattern_257.inc"
};

extern const RumbleBeat rumble_pattern_258[168] = {
#include "input/rumble/rumble_pattern_258.inc"
};

extern const RumbleBeat rumble_pattern_259[3] = {
#include "input/rumble/rumble_pattern_259.inc"
};

extern const RumbleBeat rumble_pattern_260[58] = {
#include "input/rumble/rumble_pattern_260.inc"
};

extern const RumbleBeat rumble_pattern_261[33] = {
#include "input/rumble/rumble_pattern_261.inc"
};

extern const RumbleBeat rumble_pattern_262[108] = {
#include "input/rumble/rumble_pattern_262.inc"
};

extern const RumbleBeat rumble_pattern_263[1] = {
#include "input/rumble/rumble_pattern_263.inc"
};

extern const RumbleBeat rumble_pattern_264[105] = {
#include "input/rumble/rumble_pattern_264.inc"
};

extern const RumbleBeat rumble_pattern_265[54] = {
#include "input/rumble/rumble_pattern_265.inc"
};

extern const RumbleBeat rumble_pattern_266[133] = {
#include "input/rumble/rumble_pattern_266.inc"
};

extern const RumbleBeat rumble_pattern_267[10] = {
#include "input/rumble/rumble_pattern_267.inc"
};

extern const RumbleBeat rumble_pattern_268[7] = {
#include "input/rumble/rumble_pattern_268.inc"
};

extern const RumbleBeat rumble_pattern_269[17] = {
#include "input/rumble/rumble_pattern_269.inc"
};

extern const RumbleBeat rumble_pattern_270[43] = {
#include "input/rumble/rumble_pattern_270.inc"
};

extern const RumbleBeat rumble_pattern_271[14] = {
#include "input/rumble/rumble_pattern_271.inc"
};

extern const RumbleBeat rumble_pattern_272[398] = {
#include "input/rumble/rumble_pattern_272.inc"
};

extern const RumbleBeat rumble_pattern_273[50] = {
#include "input/rumble/rumble_pattern_273.inc"
};

extern const RumbleBeat rumble_pattern_274[127] = {
#include "input/rumble/rumble_pattern_274.inc"
};

extern const RumbleBeat rumble_pattern_275[149] = {
#include "input/rumble/rumble_pattern_275.inc"
};

extern const RumbleBeat rumble_pattern_276[39] = {
#include "input/rumble/rumble_pattern_276.inc"
};

extern const RumbleBeat rumble_pattern_277[17] = {
#include "input/rumble/rumble_pattern_277.inc"
};

extern const RumbleBeat rumble_pattern_278[1] = {
#include "input/rumble/rumble_pattern_278.inc"
};

extern const RumbleBeat rumble_pattern_279[1] = {
#include "input/rumble/rumble_pattern_279.inc"
};

extern const RumbleBeat rumble_pattern_280[1] = {
#include "input/rumble/rumble_pattern_280.inc"
};

extern const RumbleBeat rumble_pattern_281[1] = {
#include "input/rumble/rumble_pattern_281.inc"
};

extern const RumbleBeat rumble_pattern_282[1] = {
#include "input/rumble/rumble_pattern_282.inc"
};

extern const RumbleBeat rumble_pattern_283[1] = {
#include "input/rumble/rumble_pattern_283.inc"
};

extern const RumbleBeat rumble_pattern_284[1] = {
#include "input/rumble/rumble_pattern_284.inc"
};

extern const RumbleBeat rumble_pattern_285[5] = {
#include "input/rumble/rumble_pattern_285.inc"
};

extern const RumbleBeat rumble_pattern_286[5] = {
#include "input/rumble/rumble_pattern_286.inc"
};

extern const RumbleBeat rumble_pattern_287[10] = {
#include "input/rumble/rumble_pattern_287.inc"
};

extern const RumbleBeat rumble_pattern_288[8] = {
#include "input/rumble/rumble_pattern_288.inc"
};

extern const RumbleBeat rumble_pattern_289[11] = {
#include "input/rumble/rumble_pattern_289.inc"
};

extern const RumbleBeat rumble_pattern_290[7] = {
#include "input/rumble/rumble_pattern_290.inc"
};

extern const RumbleBeat rumble_pattern_291[9] = {
#include "input/rumble/rumble_pattern_291.inc"
};

extern const RumbleBeat rumble_pattern_292[8] = {
#include "input/rumble/rumble_pattern_292.inc"
};

extern const RumbleBeat rumble_pattern_293[8] = {
#include "input/rumble/rumble_pattern_293.inc"
};

extern const RumbleBeat rumble_pattern_294[16] = {
#include "input/rumble/rumble_pattern_294.inc"
};

extern const RumbleBeat rumble_pattern_295[10] = {
#include "input/rumble/rumble_pattern_295.inc"
};

extern const RumbleBeat rumble_pattern_296[63] = {
#include "input/rumble/rumble_pattern_296.inc"
};

extern const RumbleBeat rumble_pattern_297[15] = {
#include "input/rumble/rumble_pattern_297.inc"
};

extern const RumbleBeat rumble_pattern_298[1] = {
#include "input/rumble/rumble_pattern_298.inc"
};

extern const RumbleBeat rumble_pattern_299[1] = {
#include "input/rumble/rumble_pattern_299.inc"
};

extern const RumbleBeat rumble_pattern_300[32] = {
#include "input/rumble/rumble_pattern_300.inc"
};

extern const RumbleBeat rumble_pattern_301[5] = {
#include "input/rumble/rumble_pattern_301.inc"
};

extern const RumbleBeat rumble_pattern_302[7] = {
#include "input/rumble/rumble_pattern_302.inc"
};

extern const RumbleBeat rumble_pattern_303[33] = {
#include "input/rumble/rumble_pattern_303.inc"
};

extern const RumbleBeat rumble_pattern_304[11] = {
#include "input/rumble/rumble_pattern_304.inc"
};

extern const RumbleBeat rumble_pattern_305[9] = {
#include "input/rumble/rumble_pattern_305.inc"
};

extern const RumbleBeat rumble_pattern_306[8] = {
#include "input/rumble/rumble_pattern_306.inc"
};

extern const RumbleBeat rumble_pattern_307[8] = {
#include "input/rumble/rumble_pattern_307.inc"
};

extern const RumbleBeat rumble_pattern_308[8] = {
#include "input/rumble/rumble_pattern_308.inc"
};

extern const RumbleBeat rumble_pattern_309[13] = {
#include "input/rumble/rumble_pattern_309.inc"
};

extern const RumbleBeat rumble_pattern_319[10] = {
#include "input/rumble/rumble_pattern_319.inc"
};

extern const RumbleBeat rumble_pattern_320[6] = {
#include "input/rumble/rumble_pattern_320.inc"
};

extern const RumbleBeat rumble_pattern_321[6] = {
#include "input/rumble/rumble_pattern_321.inc"
};

extern const RumbleBeat rumble_pattern_322[12] = {
#include "input/rumble/rumble_pattern_322.inc"
};

extern const RumbleBeat rumble_pattern_323[82] = {
#include "input/rumble/rumble_pattern_323.inc"
};

extern const RumbleBeat rumble_pattern_324[71] = {
#include "input/rumble/rumble_pattern_324.inc"
};

extern const RumbleBeat rumble_pattern_325[10] = {
#include "input/rumble/rumble_pattern_325.inc"
};

extern const RumbleBeat rumble_pattern_326[4] = {
#include "input/rumble/rumble_pattern_326.inc"
};

extern const RumbleBeat rumble_pattern_327[3] = {
#include "input/rumble/rumble_pattern_327.inc"
};

extern const RumbleBeat rumble_pattern_328[24] = {
#include "input/rumble/rumble_pattern_328.inc"
};

extern const RumbleBeat rumble_pattern_329[24] = {
#include "input/rumble/rumble_pattern_329.inc"
};

extern const RumbleBeat rumble_pattern_330[13] = {
#include "input/rumble/rumble_pattern_330.inc"
};

extern const RumbleBeat rumble_pattern_331[2] = {
#include "input/rumble/rumble_pattern_331.inc"
};

extern const RumbleBeat rumble_pattern_332[44] = {
#include "input/rumble/rumble_pattern_332.inc"
};

extern const RumbleBeat rumble_pattern_333[35] = {
#include "input/rumble/rumble_pattern_333.inc"
};

extern const RumbleBeat rumble_pattern_334[2] = {
#include "input/rumble/rumble_pattern_334.inc"
};

extern const RumbleBeat rumble_pattern_310[8] = {
#include "input/rumble/rumble_pattern_310.inc"
};

extern const RumbleBeat rumble_pattern_311[10] = {
#include "input/rumble/rumble_pattern_311.inc"
};

extern const RumbleBeat rumble_pattern_312[5] = {
#include "input/rumble/rumble_pattern_312.inc"
};

extern const RumbleBeat rumble_pattern_313[10] = {
#include "input/rumble/rumble_pattern_313.inc"
};

extern const RumbleBeat rumble_pattern_314[1] = {
#include "input/rumble/rumble_pattern_314.inc"
};

extern const RumbleBeat rumble_pattern_315[1] = {
#include "input/rumble/rumble_pattern_315.inc"
};

extern const RumbleBeat rumble_pattern_316[1] = {
#include "input/rumble/rumble_pattern_316.inc"
};

extern const RumbleBeat rumble_pattern_317[1] = {
#include "input/rumble/rumble_pattern_317.inc"
};

extern const RumbleBeat rumble_pattern_318[1] = {
#include "input/rumble/rumble_pattern_318.inc"
};

extern const RumbleBeat rumble_pattern_11[4] = {
#include "input/rumble/rumble_pattern_11.inc"
};

extern const RumbleBeat rumble_pattern_12[2] = {
#include "input/rumble/rumble_pattern_12.inc"
};

extern const RumbleBeat rumble_pattern_0[5] = {
#include "input/rumble/rumble_pattern_0.inc"
};

// pattern 17 is pattern 0. nothing reads this pointer to it
extern const RumbleBeat *const rumble_pattern_17 = {
#include "input/rumble/rumble_pattern_17.inc"
};

extern const RumbleBeat rumble_pattern_13[6] = {
#include "input/rumble/rumble_pattern_13.inc"
};

// pattern 14 is pattern 13. nothing reads this pointer to it
extern const RumbleBeat *const rumble_pattern_14 = {
#include "input/rumble/rumble_pattern_14.inc"
};

extern const RumbleBeat rumble_pattern_8[2] = {
#include "input/rumble/rumble_pattern_8.inc"
};

extern const RumbleBeat rumble_pattern_6[2] = {
#include "input/rumble/rumble_pattern_6.inc"
};

// pattern 7 is pattern 6. nothing reads this pointer to it
extern const RumbleBeat *const rumble_pattern_7 = {
#include "input/rumble/rumble_pattern_7.inc"
};

extern const RumbleBeat rumble_pattern_1[5] = {
#include "input/rumble/rumble_pattern_1.inc"
};

extern const RumbleBeat rumble_pattern_3[4] = {
#include "input/rumble/rumble_pattern_3.inc"
};

extern const RumbleBeat rumble_pattern_2[3] = {
#include "input/rumble/rumble_pattern_2.inc"
};

extern const RumbleBeat rumble_pattern_9[2] = {
#include "input/rumble/rumble_pattern_9.inc"
};

extern const RumbleBeat rumble_pattern_15[5] = {
#include "input/rumble/rumble_pattern_15.inc"
};

extern const RumbleBeat rumble_pattern_16[2] = {
#include "input/rumble/rumble_pattern_16.inc"
};

extern const RumbleBeat rumble_pattern_10[2] = {
#include "input/rumble/rumble_pattern_10.inc"
};

extern const RumbleBeat rumble_pattern_5[3] = {
#include "input/rumble/rumble_pattern_5.inc"
};

extern const RumbleBeat rumble_pattern_18[5] = {
#include "input/rumble/rumble_pattern_18.inc"
};

extern const RumbleBeat rumble_pattern_19[11] = {
#include "input/rumble/rumble_pattern_19.inc"
};

#define PATTERNS 335

// the patterns by number, then a null
extern const RumbleBeat *const rumble_patterns[PATTERNS + 1] = {
#include "input/rumble/rumble_patterns.inc"
};

extern const RumbleFalloff rumble_falloffs[FALLOFFS] = {
#include "input/rumble/rumble_falloffs.inc"
};

unsigned short rumble_kind_patterns[RUMBLE_KINDS] = {
#include "input/rumble/rumble_kind_patterns.inc"
};

RumblePort rumble_ports[PAD_PORTS];

// requested speeds reset to zero after each step
RumbleSpeeds rumble_speeds_asked[PAD_PORTS];

RumbleRequest rumble_requests[REQUEST_ROWS][PAD_PORTS];

// @hack link: a static function in place of this macro renumbers globals and
// changes the code for trail_haze_queue
#define RUMBLE_REQUEST_END(request)                                            \
    do {                                                                       \
        (request)->steps_left = 0;                                             \
        (request)->playing = 0;                                                \
        (request)->right = 0;                                                  \
        (request)->left = 0;                                                   \
        (request)->kind_pattern = EMPTY_PATTERN;                               \
        (request)->priority = 0;                                               \
        (request)->pattern = NO_PATTERN;                                       \
        (request)->kind = EMPTY_PATTERN;                                       \
        (request)->owner = RUMBLE_NO_OWNER;                                    \
        (request)->position = 0;                                               \
        (request)->unk_1d = 0;                                                 \
    } while (0)

void rumble_requests_reset(void)
{
    // @hack spelling: loop over rows first instead of calling
    // rumble_requests_reset_port once per port
    for (unsigned char row = 0; row < REQUEST_ROWS; row++) {
        for (unsigned char port = 0; port < PAD_PORTS; port++) {
            RumbleRequest *request = &rumble_requests[row][port];
            RUMBLE_REQUEST_END(request);
            // @hack redundant: every row clears the same motor speeds
            // for each port
            rumble_speeds_asked[port].right = 0;
            rumble_speeds_asked[port].left = 0;
        }
    }
}

// @hack spelling: here and in rumble_request_set, repeat the subscript instead
// of keeping a pointer to the request
void rumble_requests_step(void)
{
    for (unsigned char port = 0; port < PAD_PORTS; port++) {
        int background_hidden = 0;
        for (int row = 0; row < REQUEST_ROWS; row++) {
            if (rumble_requests[row][port].playing != 1) {
                continue;
            }
            // @bug logic: the foreground suppresses the background for one
            // extra step because the PATTERN_END check comes later
            if (row == FOREGROUND_ROW) {
                background_hidden = 1;
            }
            if (rumble_requests[row][port].steps_left == 0) {
                if (rumble_requests[row][port].next->steps == PATTERN_END) {
                    // unlike RUMBLE_REQUEST_END, this preserves pattern
                    rumble_requests[row][port].playing = 0;
                    rumble_requests[row][port].steps_left = 0;
                    rumble_requests[row][port].right = 0;
                    rumble_requests[row][port].left = 0;
                    rumble_requests[row][port].kind_pattern = EMPTY_PATTERN;
                    rumble_requests[row][port].priority = 0;
                    rumble_requests[row][port].kind = EMPTY_PATTERN;
                    rumble_requests[row][port].owner = RUMBLE_NO_OWNER;
                    rumble_requests[row][port].position = 0;
                    rumble_requests[row][port].unk_1d = 0;
                } else {
                    if (rumble_requests[row][port].next->steps ==
                        PATTERN_AGAIN) {
                        rumble_requests[row][port].next =
                            rumble_patterns[rumble_requests[row][port].pattern];
                    }
                    // @hack spelling: compare the bit with zero instead of
                    // testing it directly
                    if (movie_running && 0 != (present_parameters.Flags &
                                               D3DPRESENTFLAG_PROGRESSIVE)) {
                        rumble_requests[row][port].steps_left =
                            rumble_requests[row][port].next->steps * 2 - 1;
                    } else {
                        rumble_requests[row][port].steps_left =
                            rumble_requests[row][port].next->steps - 1;
                    }
                    rumble_requests[row][port].right =
                        rumble_requests[row][port].next->right;
                    rumble_requests[row][port].left =
                        rumble_requests[row][port].next->left;
                    rumble_requests[row][port].next++;
                }
            } else {
                rumble_requests[row][port].steps_left--;
            }
            if (row == BACKGROUND_ROW && background_hidden == 1) {
                continue;
            }
            const float *position = rumble_requests[row][port].position;
            if (position) {
                for (const RumbleFalloff *falloff = rumble_falloffs;
                     falloff < &rumble_falloffs[FALLOFFS]; falloff++) {
                    if (falloff->kind != rumble_requests[row][port].kind) {
                        continue;
                    }
                    Vector offset;
                    // @hack spelling: store z before y instead of last
                    offset.x = position[0] - units[0].position[0];
                    offset.z = position[2] - units[0].position[2];
                    // @hack redundant: squaring y discards its sign
                    float y = position[1] - units[0].position[1];
                    offset.y = y >= 0.0F ? y : -y;
                    float distance = sqrt(vector_dot_inline(&offset, &offset));
                    if (distance >= falloff->far) {
                        if (row == FOREGROUND_ROW) {
                            background_hidden = 0;
                        } else {
                            rumble_speeds_asked[port].right = 0;
                            rumble_speeds_asked[port].left = 0;
                        }
                    } else if (falloff->near >= distance) {
                        if (units[0].move_class == MOVE_CLASS_ALOFT) {
                            rumble_speeds_asked[port].right =
                                (unsigned short)FLOAT_WORD(
                                    (rumble_requests[row][port].right *
                                     ALOFT_SCALE));
                            rumble_speeds_asked[port].left =
                                (unsigned short)FLOAT_WORD(
                                    (rumble_requests[row][port].left *
                                     ALOFT_SCALE));
                        } else {
                            rumble_speeds_asked[port].right =
                                rumble_requests[row][port].right;
                            rumble_speeds_asked[port].left =
                                rumble_requests[row][port].left;
                        }
                    } else {
                        float scale = units[0].move_class == MOVE_CLASS_ALOFT
                                          ? ALOFT_SCALE
                                          : 1.0F;
                        float fraction = (falloff->far - distance) /
                                         (falloff->far - falloff->near) * scale;
                        rumble_speeds_asked[port].right =
                            (unsigned short)FLOAT_WORD(
                                (rumble_requests[row][port].right * fraction));
                        rumble_speeds_asked[port].left =
                            (unsigned short)FLOAT_WORD(
                                (rumble_requests[row][port].left * fraction));
                    }
                    break;
                }
            } else {
                rumble_speeds_asked[port].right =
                    rumble_requests[row][port].right;
                rumble_speeds_asked[port].left =
                    rumble_requests[row][port].left;
            }
        }
    }
}

void rumble_request_set(unsigned char port, unsigned short kind,
                        unsigned char priority, char owner,
                        const float *position)
{
    if (port != player_pads[0]) {
        return;
    }
    int row = priority == RUMBLE_BACKGROUND ? BACKGROUND_ROW : FOREGROUND_ROW;
    if (rumble_requests[row][port].playing == 1 &&
        priority > rumble_requests[row][port].priority) {
        return;
    }
    // @hack spelling: copy the index through an unsigned short instead of
    // reading it straight into an int
    unsigned short word = rumble_kind_patterns[kind];
    int pattern = word;
    rumble_requests[row][port].next = rumble_patterns[pattern];
    rumble_requests[row][port].pattern = pattern;
    rumble_requests[row][port].playing = 1;
    rumble_requests[row][port].steps_left = 0;
    rumble_requests[row][port].kind_pattern = word;
    rumble_requests[row][port].owner = owner;
    rumble_requests[row][port].priority = priority;
    rumble_requests[row][port].kind = kind;
    rumble_requests[row][port].position = position;
    rumble_requests[row][port].unk_1d = 0;
}

void rumble_requests_reset_port(unsigned char port)
{
    if (port >= PAD_PORTS) {
        return;
    }
    for (unsigned char row = 0; row < REQUEST_ROWS; row++) {
        RumbleRequest *request = &rumble_requests[row][port];
        RUMBLE_REQUEST_END(request);
        // @hack redundant: every row clears the same two motor speeds
        rumble_speeds_asked[port].right = 0;
        rumble_speeds_asked[port].left = 0;
    }
}

void rumble_requests_cancel(unsigned char port, char owner)
{
    if (port >= PAD_PORTS) {
        return;
    }
    for (int row = 0; row < REQUEST_ROWS; row++) {
        RumbleRequest *request = &rumble_requests[row][port];
        if (owner == request->owner) {
            RUMBLE_REQUEST_END(request);
            rumble_speeds_asked[port].right = 0;
            rumble_speeds_asked[port].left = 0;
        }
    }
}

void rumble_stop_all(void)
{
    memset(rumble_speeds_asked, 0, sizeof(rumble_speeds_asked));
    memset(rumble_ports, 0, sizeof(rumble_ports));
    gamepads_stop_rumble();
}

void rumble_task(void)
{
    rumble_stop_all();
    for (;;) {
        task_leave(1);
        if ((game_mode_running == MODE_PLAY ||
             game_mode_running == MODE_MISSION_PLAY) &&
            results_state == RESULTS_IDLE &&
            chapter_screen_state == CHAPTER_SCREEN_IDLE &&
            (play_hold == PLAY_TASKS_HELD || play_hold == PLAY_TASKS_3 ||
             play_menu_out == 1)) {
            gamepads_stop_rumble();
            memset(rumble_ports, 0, sizeof(rumble_ports));
        } else if (game_mode_running == MODE_ATTRACT) {
            if (mode_left != MODE_ATTRACT) {
                gamepads_stop_rumble();
                memset(rumble_ports, 0, sizeof(rumble_ports));
            }
        } else {
            rumble_requests_step();
            // @hack spelling: use a local alias for rumble_ports
            RumblePort *ports = rumble_ports;
            // @hack spelling: index by PAD_PORTS - remaining instead of port
            for (int port = 0, remaining = PAD_PORTS; port < PAD_PORTS;
                 port++, remaining--) {
                Gamepad *gamepad = &gamepads[PAD_PORTS - remaining];
                ports[port].now.right = 0;
                ports[port].now.left = 0;
                if (gamepads_connected & (1 << port)) {
                    // @hack redundant: the asked speeds needn't be tested.
                    // both destinations are already zero
                    if (system_save.vibration &&
                        (rumble_speeds_asked[port].right ||
                         rumble_speeds_asked[port].left)) {
                        ports[port].now.right = rumble_speeds_asked[port].right;
                        ports[port].now.left = rumble_speeds_asked[port].left;
                    }
                    // @hack spelling: copy right before the test and left after
                    // it instead of reading now directly
                    unsigned short right = ports[port].now.right;
                    // @bug logic: only speed changes refresh the timer.
                    // gamepads_send_rumble cuts off a steady vibration after
                    // GAMEPAD_RUMBLE_STEPS
                    if (right != ports[port].given.right ||
                        ports[port].now.left != ports[port].given.left) {
                        unsigned short left = ports[port].now.left;
                        if (gamepad_takes_rumble(gamepad)) {
                            gamepad->feedback.Rumble.wRightMotorSpeed = right;
                            gamepad->feedback.Rumble.wLeftMotorSpeed = left;
                            gamepad->rumble_steps = GAMEPAD_RUMBLE_STEPS;
                        }
                        ports[port].given.right = right;
                        ports[port].given.left = left;
                    }
                }
                rumble_speeds_asked[port].right = 0;
                rumble_speeds_asked[port].left = 0;
            }
        }
    }
}
