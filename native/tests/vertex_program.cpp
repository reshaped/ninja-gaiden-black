// Run vertex programs assembled here, one property of the chip at a time.
// Synthetic. source_disc runs the game's own programs, through the picture.
#include "vertex_program.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

using ngb::Register;
using ngb::VertexProgram;

namespace
{
enum : unsigned { temporary = 1, input = 2, constant = 3 };
enum : unsigned { multiply = 2, add, multiply_add, dot_3, dot_4 = 7 };
enum : unsigned { move = 1, least = 9, greatest, less, not_less };
enum : unsigned {
    pass = 1,
    reciprocal,
    reciprocal_clamped,
    reciprocal_root,
    power
};
constexpr unsigned as_is = 0b00011011, all = 15;
constexpr unsigned position = 0, diffuse = 3, specular = 4, fog = 5,
                   coordinates = 9;

struct From {
    unsigned bank = 0, at = 0, parts = as_is, negative = 0;
};
struct Step {
    unsigned vector = 0;
    From a{}, b{}, c{};
    unsigned temporary = 0, mask = 0; // of the vector unit
    unsigned output = position, output_mask = 0;
    unsigned scalar = 0, scalar_mask = 0; // into a temporary
    unsigned scalar_output = 0; // whether the output takes the single number
    unsigned to_output = 1, indexed = 0, last = 1;
};
using Words = std::vector<unsigned>;

// Both an input and a constant have one number for all three operands.
void put(Words &to, const Step &s)
{
    unsigned in = 0, held = 0;
    for (const auto *from : {&s.a, &s.b, &s.c}) {
        (from->bank == input ? in : held) |=
            from->bank == temporary ? 0 : from->at;
    }
    auto register_of = [](const From &from) {
        return from.bank == temporary ? from.at : 0;
    };
    const unsigned c = register_of(s.c);
    to.insert(to.end(),
              {0xffffffff,
               s.scalar << 25 | s.vector << 21 | held << 13 | in << 9 |
                   s.a.negative << 8 | s.a.parts,
               register_of(s.a) << 28 | s.a.bank << 26 | s.b.negative << 25 |
                   s.b.parts << 17 | register_of(s.b) << 13 | s.b.bank << 11 |
                   s.c.negative << 10 | s.c.parts << 2 | c >> 2,
               c << 30 | s.c.bank << 28 | s.mask << 24 | s.temporary << 20 |
                   s.scalar_mask << 16 | s.output_mask << 12 |
                   s.to_output << 11 | s.output << 3 | s.scalar_output << 2 |
                   s.indexed << 1 | s.last});
}

constexpr Register first{1, -2, 3, -4}, second{0.5F, 4, -1, 2},
    fixed{10, 20, 30, 40};

struct Result {
    Register position, coordinates, diffuse, specular;
};

Result run(std::initializer_list<Step> steps)
{
    Words words;
    size_t left = steps.size();
    for (auto step : steps) {
        step.last = --left == 0;
        put(words, step);
    }
    // Whatever follows the end belongs to another program.
    put(words, {.vector = 15});
    const auto program = VertexProgram::decode(words);
    assert(program);
    VertexProgram::Registers registers;
    registers.constant(191, fixed);
    for (unsigned lane = 0; lane < VertexProgram::lanes; ++lane) {
        registers.input(lane, 1, first);
        registers.input(lane, 2, second);
    }
    // The last vertex of a group stands for all of them here.
    program->run(registers);
    constexpr unsigned lane = VertexProgram::lanes - 1;
    return {registers.position(lane), registers.coordinates(lane),
            registers.diffuse(lane), registers.specular(lane)};
}

// One step of the vector unit, into the position.
Register one(Step step)
{
    step.output_mask = all;
    return run({step}).position;
}

void check_operations()
{
    const From a{input, 1}, c{constant, 191};
    assert((one({.vector = multiply, .a = a, .b = c}) ==
            Register{10, -40, 90, -160}));
    // An addition reads its third operand in place of the second.
    assert((one({.vector = add, .a = a, .b = a, .c = c}) ==
            Register{11, 18, 33, 36}));
    assert((one({.vector = multiply_add, .a = a, .b = a, .c = c}) ==
            Register{11, 24, 39, 56}));
    assert(
        (one({.vector = dot_3, .a = a, .b = c}) == Register{60, 60, 60, 60}));
    assert((one({.vector = dot_4, .a = a, .b = c}) ==
            Register{-100, -100, -100, -100}));
    assert((one({.vector = greatest,
                 .a = {input, 1, 0b00000000},
                 .b = {input, 1}}) == Register{1, 1, 3, 1}));
    assert(
        (one({.vector = least, .a = {input, 1, 0b00000000}, .b = {input, 1}}) ==
         Register{1, -2, 1, -4}));
    assert((one({.vector = move, .a = {input, 1, as_is, 1}}) ==
            Register{-1, 2, -3, 4}));
    // Equal numbers are not less.
    assert(
        (one({.vector = less, .a = {input, 1, 0b00000000}, .b = {input, 1}}) ==
         Register{0, 0, 1, 0}));
    assert((one({.vector = not_less,
                 .a = {input, 1, 0b00000000},
                 .b = {input, 1}}) == Register{1, 1, 0, 1}));
    // Any part can stand in the place of any other, and lose its sign.
    assert((one({.vector = add,
                 .a = {input, 1, 0b11100100, 1},
                 .c = {input, 1, 0b01010101}}) == Register{2, -5, 0, -3}));
}

void check_registers()
{
    // A mask leaves the other parts alone, and temporaries start as zero.
    auto r = run({{.vector = add,
                   .a = {constant, 191},
                   .c = {temporary, 3},
                   .temporary = 5,
                   .mask = all},
                  {.vector = add,
                   .a = {input, 1},
                   .c = {temporary, 3},
                   .temporary = 5,
                   .mask = 0b1010},
                  {.vector = add,
                   .a = {temporary, 5},
                   .c = {constant, 191},
                   .output = coordinates,
                   .output_mask = 0b1101}});
    assert((r.coordinates == Register{11, 40, 0, 80}));
    assert(r.position == Register{});
    // The position can be read back as the thirteenth temporary.
    r = run({{.vector = add,
              .a = {input, 2},
              .c = {temporary, 0},
              .output_mask = all},
             {.vector = multiply,
              .a = {temporary, 12},
              .b = {temporary, 12, 0b11111111},
              .output_mask = 0b1110}});
    assert((r.position == Register{1, 8, -2, 2}));
    // Two units work at once. The single number goes to the second temporary,
    // and both read what the registers held before.
    r = run({{.vector = add,
              .a = {input, 2},
              .c = {temporary, 0},
              .temporary = 0,
              .mask = all},
             {.vector = multiply,
              .a = {input, 1},
              .b = {input, 1},
              .c = {temporary, 0, 0b11111111},
              .temporary = 0,
              .mask = all,
              .scalar = reciprocal_clamped,
              .scalar_mask = 0b1000},
             {.vector = add,
              .a = {temporary, 0},
              .c = {temporary, 1, 0},
              .output_mask = all}});
    assert((r.position == Register{1.5F, 4.5F, 9.5F, 16.5F}));
    r = run({{.vector = add,
              .a = {input, 2},
              .c = {temporary, 0},
              .temporary = 1,
              .mask = all},
             {.vector = multiply,
              .a = {temporary, 1},
              .b = {temporary, 1},
              .c = {input, 2, 0b01010101},
              .output_mask = all,
              .scalar = reciprocal_clamped,
              .scalar_mask = all}});
    assert((r.position == Register{0.25F, 16, 1, 4}));
    // Alone, it goes where the step says, or to an output.
    r = run({{.c = {input, 2, 0b01010101},
              .temporary = 7,
              .scalar = reciprocal_clamped,
              .scalar_mask = 0b0100},
             {.vector = add,
              .a = {temporary, 7},
              .c = {temporary, 7},
              .output_mask = all}});
    assert((r.position == Register{0, 0.5F, 0, 0}));
    r = run({{.c = {input, 2},
              .output = coordinates,
              .output_mask = 0b0011,
              .scalar = reciprocal_clamped,
              .scalar_output = 1}});
    assert((r.coordinates == Register{0, 0, 2, 2}));
}

// A program that leaves a part of an output alone leaves it at 0, 0, 0 and 1.
void check_outputs()
{
    auto r = run({{.vector = move,
                   .a = {input, 1},
                   .output = diffuse,
                   .output_mask = 0b1100}});
    assert((r.diffuse == Register{1, -2, 0, 1}));
    assert((r.specular == Register{0, 0, 0, 1}));
    assert((r.coordinates == Register{0, 0, 0, 1}));
    r = run({{.vector = move,
              .a = {input, 2},
              .output = specular,
              .output_mask = all}});
    assert(r.specular == second);
    assert((r.diffuse == Register{0, 0, 0, 1}));

    // Each stage has its own coordinates, and the fog has one number.
    Words words;
    for (unsigned stage = 0; stage < VertexProgram::stages; ++stage) {
        put(words, {.vector = move,
                    .a = {input, 1, stage * 0b01010101},
                    .output = coordinates + stage,
                    .output_mask = 0b1100,
                    .last = 0});
    }
    auto numbers = words;
    put(words, {.vector = move, .a = {input, 2}, .last = 1});
    assert(!VertexProgram::decode(words).value().sets_fog());
    put(numbers, {.vector = move,
                  .a = {input, 2, 0b01010101},
                  .output = fog,
                  .output_mask = all});
    const auto program = VertexProgram::decode(numbers).value();
    assert(program.sets_fog());
    VertexProgram::Registers registers;
    for (unsigned lane = 0; lane < VertexProgram::lanes; ++lane) {
        registers.input(lane, 1, first);
        registers.input(lane, 2, {0, float(lane), 0, 0});
    }
    program.run(registers);
    for (unsigned lane = 0; lane < VertexProgram::lanes; ++lane) {
        for (unsigned stage = 0; stage < VertexProgram::stages; ++stage) {
            const auto at = registers.coordinates(lane, stage);
            assert((at == Register{first[stage], first[stage], 0, 1}));
        }
        assert(registers.fog(lane) == float(lane));
    }
}

// The operations on one number, from the second input's first part.
void check_scalars()
{
    // This one takes all four numbers.
    const auto moved = one(
        {.c = {input, 2, 0b11100100, 1}, .scalar = pass, .scalar_output = 1});
    assert((moved == Register{-2, 1, -4, -0.5F}));
    auto of = [](unsigned operation, unsigned part, unsigned negative) {
        return one({.c = {input, 2, part * 0b01010101, negative},
                    .scalar = operation,
                    .scalar_output = 1});
    };
    assert((of(reciprocal, 1, 1) == Register{-0.25F, -0.25F, -0.25F, -0.25F}));
    // The root takes no notice of the sign.
    assert((of(reciprocal_root, 1, 1) == Register{0.5F, 0.5F, 0.5F, 0.5F}));
    assert((of(power, 3, 0) == Register{4, 0, 4, 1}));
    const auto less_than_none = of(power, 0, 1);
    assert((less_than_none == Register{0.5F, 0.5F, std::exp2(-0.5F), 1}));
}

void check_reciprocal()
{
    const Step step{.c = {input, 2},
                    .output_mask = all,
                    .scalar = reciprocal_clamped,
                    .scalar_output = 1};
    Words words;
    put(words, step);
    const auto program = VertexProgram::decode(words).value();
    assert(program.reads(2) && !program.reads(1));
    constexpr float endless = std::numeric_limits<float>::infinity();
    constexpr std::pair<float, float> answers[]{
        {4, 0.25F},           {-0.5F, -2},         {0, 0x1p64F},
        {-0.0F, -0x1p64F},    {0x1p-80F, 0x1p64F}, {endless, 0x1p-64F},
        {-endless, -0x1p-64F}};
    // Each vertex of a group brings its own number, and has its own answer.
    for (size_t i = 0; i + VertexProgram::lanes <= std::size(answers); ++i) {
        VertexProgram::Registers registers;
        for (unsigned lane = 0; lane < VertexProgram::lanes; ++lane) {
            registers.input(lane, 2, {answers[i + lane].first, 9, 9, 9});
        }
        program.run(registers);
        for (unsigned lane = 0; lane < VertexProgram::lanes; ++lane) {
            const float to = answers[i + lane].second;
            assert((registers.position(lane) == Register{to, to, to, to}));
        }
    }
}

void check_refusals()
{
    auto refused = [](const Step &step) {
        Words words;
        put(words, step);
        return !VertexProgram::decode(words);
    };
    const Step good{.vector = multiply,
                    .a = {input, 1},
                    .b = {constant, 191},
                    .output_mask = all};
    assert(!refused(good));
    auto with = [&](auto change) {
        Step step = good;
        change(step);
        return refused(step);
    };
    assert(with([](Step &s) { s.vector = 6; }));
    assert(with([](Step &s) { s.vector = 15; }));
    assert(with([](Step &s) { s.scalar = 6; }));
    assert(with([](Step &s) { s.output = 6; })); // the size of a point
    assert(with([](Step &s) { s.to_output = 0; })); // a constant
    assert(with([](Step &s) { s.indexed = 1; }));
    assert(with([](Step &s) { s.b.at = 192; }));
    assert(with([](Step &s) { s.a = {}; }));
    assert(with([](Step &s) { s.a = {temporary, 13}; }));
    assert(with([](Step &s) { s.temporary = 12, s.mask = all; }));
    // The words run out before the program ends.
    assert(with([](Step &s) { s.last = 0; }));
    assert(!VertexProgram::decode({}));
}
} // namespace

int main()
{
    check_operations();
    check_registers();
    check_outputs();
    check_scalars();
    check_reciprocal();
    check_refusals();
    std::puts("Synthetic vertex programs ran");
}
