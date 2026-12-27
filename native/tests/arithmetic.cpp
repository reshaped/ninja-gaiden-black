// The game's arithmetic against the numbers the console's instructions give.
// Everything here is synthetic. The expected numbers were worked out from the
// instructions in the retail program, which these checks do not run.
#include "arm_math.h"
#include "d3d8/math.h"
#include "camera/pose.h"
#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/kind_records.h"
#include "effect/kinds.h"
#include "empty_mesh.h"
#include "item/drop.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "screen/tint.h"
#include "system/task.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "unit/unit.h"
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <d3dx8math.h>
#include <initializer_list>
#include <memory>
#include <utility>

#undef sin
#undef cos

// The flat matrix must be rejected before the full inverse asks for a root.
float __stdcall reciprocal_sqrt(float)
{
    std::abort();
}

int subpixel_sprite_quad_fill(QuadHeader *header, QuadVertex *corners,
                              const SubpixelSprite *sprite,
                              const unsigned int *size, const float *uv);

namespace
{
const float to_radians = ANGLE_TO_RADIANS;

// The console multiplies the arc tangent before it rounds, so these directions
// fall just short of a whole eighth of a turn.
void check_directions()
{
    const struct {
        float x, z;
        int turn;
    } directions[] = {{0, 1, 0},       {1, 1, 8191},    {1, 0, 16383},
                      {1, -1, 24575},  {0, -1, 32767},  {-1, 1, -8191},
                      {-1, 0, -16383}, {-1, -1, -24575}};
    for (const auto &direction : directions) {
        CameraPose pose{};
        pose.eye.x = direction.x;
        pose.eye.z = direction.z;
        camera_pose_solve(&pose, CAMERA_POSE_ORBIT_FROM_POINTS);
        assert(pose.turn == direction.turn);
    }
}

// Every angle the game can name. A stored sine is the exact one rounded once,
// in an optimized build too.
void check_turns()
{
    for (int angle = 0; angle < ANGLE_TURN; ++angle) {
        const double radians = float(angle) * to_radians;
        const float sine = float(std::sin(radians));
        const float cosine = float(std::cos(radians));
        Matrix turned{};
        turned.m[0] = turned.m[5] = turned.m[10] = turned.m[15] = 1.0F;
        matrix_rotate_y_angle_in(&turned, angle);
        assert(turned.m[0] == cosine && turned.m[8] == sine);
        D3DXMatrixRotationZ(&turned, float(radians));
        assert(turned._11 == cosine && turned._12 == sine);
    }
}

// A sine that goes straight into a product is not rounded on the way.
void check_products()
{
    constexpr float distance = 3.3F;
    int rounded_twice = 0;
    for (int tilt = 0; tilt < ANGLE_TURN; ++tilt) {
        const double sine = std::sin(double(float(tilt) * to_radians));
        const float rise = float(sine * distance);
        rounded_twice += rise != float(sine) * distance;
        CameraPose pose{};
        pose.tilt = tilt;
        pose.distance = distance;
        camera_pose_solve(&pose, CAMERA_POSE_EYE_FROM_ORBIT);
        assert(pose.eye.y == rise);
        pose.tilt = tilt;
        pose.eye.y = 0;
        pose.target.y = 100;
        camera_pose_solve(&pose, CAMERA_POSE_TARGET_FROM_ORBIT);
        assert(pose.target.y == -rise);
    }
    assert(rounded_twice);
}

// The console's library works these out in steps of 24 bits. Rounding the exact
// result once gives a different last bit for each number here.
void check_library_steps()
{
    assert(acos_clamped(0x1.abfc68p-1F) == 0x1.2979dp-1F);
    assert(acos_clamped(0x1.852c06p-1F) == 0x1.6a26c6p-1F);
    assert(acos_clamped(-0x1.7449b2p-1F) == 0x1.314516p+1F);
    assert(acos_clamped(1.0F) == 0.0F && acos_clamped(-1.0F) == 0x1.921fb6p+1F);
    assert(float(ngb::arc_sine(0x1.cf13fep-2F)) == 0x1.e08534p-2F);
    assert(float(ngb::arc_sine(-0x1.8a9126p-1F)) == -0x1.c27abcp-1F);
    assert(float(ngb::power(0x1.cd2906p-1F, 0x1.8b739cp+0F)) == 0x1.b39f94p-1F);
    assert(float(ngb::power(0x1.d7df7p-4F, 0x1.b5db6ap+0F)) == 0x1.969a08p-6F);
    assert(float(ngb::power(2.0, 10.0)) == 1024.0F);
    assert(float(ngb::power(0.0, 1.5)) == 0.0F);
}

// How far a drop rises from the origin on one step.
float bob(unsigned int steps)
{
    const auto family = units[0].family;
    units[0].family = UNIT_ITEM;
    Drop &drop = drops[0];
    drop = {};
    drop.state = DROP_FADING;
    drop.steps = steps - 1;
    drops_step();
    assert(drop.steps == steps);
    const float height = drop.position.y;
    drop = {};
    units[0].family = family;
    return height;
}

// The game asks for doubles here. Its x87 still rounds each step to 24 bits.
void check_double_steps()
{
    const struct {
        float x, y, z;
        int angle;
    } turns[] = {{0x1.d7c422p-2F, 0x1.5c6178p-1F, 0x1.a99818p-2F, -5464},
                 {0x1.5699f4p-2F, 0x1.da9b16p-3F, -0x1.b414ap-1F, -3778},
                 {0x1.43ed18p+0F, 0x1.6772b4p-5F, 0x1.c9942ep-1F, -9963},
                 {0x1.aab2fap-1F, 0x1.1d8002p-2F, 0x1.f92974p-1F, -7118}};
    for (const auto &turn : turns) {
        Matrix matrix{};
        matrix.m[2] = turn.x;
        matrix.m[6] = turn.y;
        matrix.m[10] = turn.z;
        int angles[3];
        matrix_angle_units_xyz(angles, &matrix);
        assert(angles[1] == turn.angle);
    }

    for (const auto &[steps, height] : {std::pair{29, 0x1.db61ap-9F},
                                        {35, 0x1.8ef536p-9F},
                                        {161, -0x1.38b5f6p-9F}}) {
        assert(bob(steps) == height);
    }
}

// The products of this determinant are 2^24, 1 and -2^24. Rounded after each
// sum they come to 0, so the console calls the matrix flat and writes nothing.
void check_flat_matrix()
{
    const float rows[4][4] = {{0, 1, 0, 0},
                              {-16777216, 0, 1, 0},
                              {1, 0, 0, -1},
                              {16777216, -1, -1, 1}};
    D3DMATRIX flat, out;
    std::memcpy(&flat, rows, sizeof(flat));
    std::memset(&out, 0x5a, sizeof(out));
    const D3DMATRIX before = out;
    assert(d3d_matrix_invert(&out, &flat, 0) == -1);
    assert(!std::memcmp(&out, &before, sizeof(out)));
}

// D3DX adds alternate products and then the two sums, unlike the game's own
// routine. These four products give 1 in line and 2 in that order.
void check_product_order()
{
    Matrix rows{};
    Matrix ones{};
    const float row[] = {16777216.0F, 1.0F, -16777216.0F, 1.0F};
    for (int i = 0; i < 16; ++i) {
        rows.m[i] = row[i % 4];
        ones.m[i] = 1.0F;
    }
    for (int alias = 0; alias < 3; ++alias) {
        Matrix a = rows, b = ones, apart;
        Matrix *out = alias == 0 ? &apart : alias == 1 ? &a : &b;
        assert(D3DXMatrixMultiply(out, &a, &b) == out);
        for (const float element : out->m) {
            assert(element == 2.0F);
        }
    }
}

// The Xbox leaves these results in a register, whatever the cast on them says.
// The first arc tangent of a tilt is the one that it stores.
void check_casts()
{
    const struct {
        Vector a, b;
        float turn, tilt;
    } pairs[] = {{{0x1.0e42ap+1F, -0x1.d23994p+0F, -0x1.38a7aap+0F, 1.0F},
                  {0x1.faea8ap+0F, -0x1.4d4534p+1F, 0x1.024312p+1F, 1.0F},
                  -0x1.51b6d6p+0F,
                  0x1.a5b03ep-4F},
                 {{0x1.78073ep-1F, -0x1.5e8b3p+1F, -0x1.2ce41ep+1F, 1.0F},
                  {-0x1.7319bap-1F, -0x1.48b374p+1F, -0x1.53cbp+1F, 1.0F},
                  0x1.2382ep-1F,
                  -0x1.66820ap-4F}};
    Matrix unturned{};
    unturned.m[0] = unturned.m[5] = unturned.m[10] = unturned.m[15] = 1.0F;
    matrix_stack_reset();
    for (const auto &pair : pairs) {
        float turn, tilt;
        matrix_turn_and_tilt(&tilt, &turn, &pair.a, &pair.b, &unturned);
        assert(turn == pair.turn && tilt == pair.tilt);
    }
    assert(bob(2) == 0x1.473b1ep-8F);
    assert(bob(4) == 0x1.45e28ap-8F);
}

// The Xbox divides by a constant through its rounded reciprocal. True quotients
// give another angle or last bit for each of these.
void check_quotients()
{
    assert(radians_from_degrees(1.0F) == 0x1.1df46cp-6F);
    assert(radians_from_degrees(8.0F) == 0x1.1df46cp-3F);
    assert(angle_from_radians(0x1.b4439ep+1F) == 35549);
    assert(angle_from_radians(0x1.350928p+2F) == 50364);

    const struct {
        float along, across;
        int angle;
    } angles[] = {{0x1.d1a7eap-2F, 0x1.c7ffc2p-1F, 11460},
                  {0x1.ce8c5cp-1F, 0x1.b70efap-2F, 4622},
                  {-0x1.2e8c58p-1F, 0x1.9d0c44p-1F, 22978}};
    for (const auto &pair : angles) {
        const Vector ahead{1.0F, 0.0F, 0.0F, 0.0F};
        const Vector to{pair.along, pair.across, 0.0F, 0.0F};
        assert(vector_angle_units(&ahead, &to) == pair.angle);
    }
}

// Every sprite on the draw list gets its color here, whatever its tweens did to
// its alpha and shade.
void check_sprite_colors()
{
    const auto bank = image_banks[0];
    const auto pair = paletted_textures[0];
    const float alpha_scale = draw_list_alpha_scale;
    const float color_scale = draw_list_color_scale;
    Image image{};
    D3DResource texture{};
    image_banks[0] = {};
    image_banks[0].loaded = image_banks[0].image_count = 1;
    image_banks[0].images = &image;
    paletted_textures[0] = {&texture, nullptr};
    draw_list_alpha_scale = draw_list_color_scale = 1.0F;

    const unsigned int size[] = {1, 1};
    const float uv[4] = {};
    const auto color = [&](auto fill, auto sprite, float alpha, float shade) {
        sprite.alpha = alpha;
        sprite.shade = shade;
        sprite.color = 0xffff8040;
        QuadHeader header{};
        QuadVertex corners[4]{};
        assert(fill(&header, corners, &sprite, size, uv));
        return corners[0].color;
    };
    const float below = -20.166F / 255.0F;
    assert(color(sprite_quad_fill, Sprite{}, 1.0F, 1.0F) == 0xffff8040);
    assert(color(sprite_quad_fill, Sprite{}, below, below) == 0xececf6fb);
    assert(color(subpixel_sprite_quad_fill, SubpixelSprite{}, below, below) ==
           0xececf6fb);

    image_banks[0] = bank;
    paletted_textures[0] = pair;
    draw_list_alpha_scale = alpha_scale;
    draw_list_color_scale = color_scale;
}

// A float below zero becomes an unsigned number by its low bits. A fade counts
// down with these, and a channel below zero reaches the packed color.
void check_conversions()
{
    screen_tints_reset();
    screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 255, 0, 0);
    screen_tint_fade_to(0, 4, 0);
    for (const int alpha : {255, 192, 128, 64, 0}) {
        screen_tints_step();
        assert(screen_tints[0].alpha == alpha);
    }
    screen_tint_stop(0);
    screen_tints_reset();

    const float color[] = {-20.166F, 300.0F, 0.5F, 128.0F};
    assert(color_pack(color) == 0x80ec2c00);

    assert(FLOAT_WORD(-1.0F) == 0xffffffff);
    assert(FLOAT_WORD(4294967040.0F) == 0xffffff00);
    assert(FLOAT_WORD(0x1.8p32F) == 0x80000000);
    for (const float unheld :
         {0x1p63F, -0x1.000002p63F, HUGE_VALF, -HUGE_VALF, NAN}) {
        assert(FLOAT_WORD(unheld) == 0);
    }
    unsigned short word = 5;
    FLOAT_WORD_SCALE(word, -1.5F);
    assert(word == 0xfff9);
}

// A tank's jets outlive the table that slows them. The console then scales the
// velocity by an address on its stack, about -2^33 as a float. It draws the
// particle once more where it was, and never again near enough to be seen.
void check_tank_jets()
{
    for (const short life : {20, 23, 29, 34, 75, 94}) {
        Particle particle{};
        particle_reset(&particle);
        particle.kind = EFFECT_TANK;
        particle.variant = EFFECT_TANK_REAR_JETS;
        particle.life = life;
        particle.velocity_scale = {1, 1, 1, 1};
        const unsigned last = life / 10 * 10;
        for (unsigned age = 1; age < unsigned(life); ++age) {
            particle.age = age;
            particle.velocity = {8, 8, -8, 0};
            particle_step_slow_banded(nullptr, &particle);
            const Vector &velocity = particle.velocity;
            assert(particle.visible == (age <= last));
            assert(velocity.y == velocity.x && velocity.z == -velocity.x);
            assert(age < last ? velocity.x > 0 && velocity.x <= 8
                              : velocity.x == 0);
        }
    }
}

// The height that a stretching mesh has at each age, or none. A life that is
// not a multiple of 4 runs past the four heights at its end.
void check_stretching_mesh()
{
    EmptyMesh storage;
    Model model{};
    model.file = storage.file();
    const auto held = std::make_unique<Unit>(units[1]);
    const Matrix rotation = camera_matrices.rotation;
    const Matrix base = matrix_base, current = matrix_current;
    const int steps = tasks_steps, steps_made = tasks_steps_made;
    matrix_identity(&camera_matrices.rotation);
    matrix_identity(&matrix_base);
    // With another step to come this frame, the mesh is placed but not queued.
    tasks_steps = 3;
    tasks_steps_made = 0;
    units[1].model = &model;
    units[1].shown = 1;
    for (const short life : {51, 52, 70}) {
        Effect effect{};
        effect.unit = &units[1];
        effect.life = life;
        for (int age = 1; age < life; ++age) {
            effect.age = age;
            matrix_current.m[5] = -1;
            effect_3b_draw(&effect);
            const int quarter = age / (life / 4);
            const float stretch = age * (1.0F / life) * 10.0F;
            const float heights[] = {0.1F, 0.2F, 0.3F, 0.4F};
            assert(matrix_current.m[5] ==
                   (quarter < 4 ? heights[quarter] * stretch : -1));
        }
    }
    units[1] = *held;
    camera_matrices.rotation = rotation;
    matrix_base = base;
    matrix_current = current;
    tasks_steps = steps;
    tasks_steps_made = steps_made;
}
} // namespace

void check_arithmetic()
{
    check_directions();
    check_turns();
    check_products();
    check_library_steps();
    check_double_steps();
    check_flat_matrix();
    check_product_order();
    check_casts();
    check_quotients();
    check_conversions();
    check_sprite_colors();
    check_tank_jets();
    check_stretching_mesh();
    std::puts("Directions, 65536 turns and the arcs kept the console's "
              "rounding, and floats below zero their low bits");
}
