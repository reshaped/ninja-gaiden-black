#include "vertex_program.h"
#include <algorithm>
#include <cmath>

namespace ngb
{
namespace
{
// The operations of the unit that works on whole vectors, and of the one that
// works on a single number.
enum : uint8_t {
    vector_none = 0,
    vector_move = 1,
    vector_multiply = 2,
    vector_add = 3,
    vector_multiply_add = 4,
    vector_dot_3 = 5,
    vector_dot_4 = 7,
    vector_least = 9,
    vector_greatest = 10,
    vector_less = 11,
    vector_not_less = 12
};
enum : uint8_t {
    scalar_none = 0,
    scalar_move = 1, // of all four, unlike the rest
    scalar_reciprocal = 2,
    scalar_reciprocal_clamped = 3,
    scalar_reciprocal_root = 4,
    scalar_power_of_two = 5
};

// Which of the three operands each vector operation reads. An operation that
// run does not know has no answer.
std::optional<unsigned> operands(unsigned operation)
{
    switch (operation) {
    case vector_none:
        return 0;
    case vector_move:
        return 0b001;
    case vector_multiply:
    case vector_dot_3:
    case vector_dot_4:
    case vector_least:
    case vector_greatest:
    case vector_less:
    case vector_not_less:
        return 0b011;
    case vector_add:
        return 0b101;
    case vector_multiply_add:
        return 0b111;
    }
    return {};
}

enum : unsigned { bank_temporary = 1, bank_input = 2, bank_constant = 3 };
enum : unsigned {
    output_position = 0,
    output_diffuse = 3,
    output_specular = 4,
    output_fog = 5,
    output_coordinates = 9 // of the first stage. those of the others follow
};
} // namespace

std::optional<VertexProgram>
VertexProgram::decode(std::span<const unsigned> words)
{
    using R = Registers;
    VertexProgram program;
    // The first of an instruction's four words is never read.
    for (; words.size() >= 4; words = words.subspan(4)) {
        auto field = [&](unsigned word, unsigned at, unsigned bits) {
            return words[word] >> at & ((1U << bits) - 1);
        };
        Instruction next;
        next.vector = uint8_t(field(1, 21, 4));
        next.scalar = uint8_t(field(1, 25, 3));
        const auto read = operands(next.vector);
        if (!read || next.scalar > scalar_power_of_two) {
            return {};
        }
        const unsigned used = *read | (next.scalar ? 0b100U : 0U);
        const unsigned input = field(1, 9, 4), constant = field(1, 13, 8);
        struct Place {
            unsigned bank, temporary, negative, parts;
        };
        const Place places[]{
            {field(2, 26, 2), field(2, 28, 4), field(1, 8, 1), field(1, 0, 8)},
            {field(2, 11, 2), field(2, 13, 4), field(2, 25, 1),
             field(2, 17, 8)},
            {field(3, 28, 2), field(2, 0, 2) << 2 | field(3, 30, 2),
             field(2, 10, 1), field(2, 2, 8)}};
        // A constant can also be named through a register.
        const bool indexed = field(3, 1, 1);
        for (unsigned i = 0; i < std::size(places); ++i) {
            if (!(used >> i & 1)) {
                continue;
            }
            const auto &place = places[i];
            auto &from = next.from[i];
            from.negative = place.negative;
            for (unsigned n = 0; n < 4; ++n) {
                from.parts[n] = place.parts >> (6 - 2 * n) & 3;
            }
            if (place.bank == bank_temporary &&
                place.temporary < R::temporaries) {
                from.at = uint8_t(place.temporary);
            } else if (place.bank == bank_input) {
                from.at = uint8_t(R::temporaries + input);
                program.reads_ |= 1U << input;
            } else if (place.bank == bank_constant && constant < constants &&
                       !indexed) {
                from.at = uint8_t(R::temporaries + inputs + constant);
            } else {
                return {};
            }
        }
        auto write = [&](Target &to, unsigned at, unsigned mask) {
            to.at = uint8_t(at);
            for (unsigned n = 0; n < 4; ++n) {
                to.parts[n] = mask >> (3 - n) & 1;
            }
        };
        const unsigned temporary = field(3, 20, 4);
        const unsigned vector_mask = field(3, 24, 4);
        const unsigned scalar_mask = field(3, 16, 4);
        const unsigned output_mask = field(3, 12, 4);
        if ((vector_mask || scalar_mask) && temporary >= R::position_at) {
            return {};
        }
        write(next.vector_to[0], temporary, vector_mask);
        // Beside a vector the single number always goes to the second register.
        write(next.scalar_to[0], next.vector == vector_none ? temporary : 1,
              scalar_mask);
        if (output_mask) {
            // The rest are constants that a program sets, and other outputs.
            const bool is_output = field(3, 11, 1);
            const unsigned named = field(3, 3, 8);
            unsigned output;
            switch (named) {
            case output_position:
                output = R::position_at;
                break;
            case output_diffuse:
                output = R::diffuse_at;
                break;
            case output_specular:
                output = R::specular_at;
                break;
            case output_fog:
                output = R::fog_at;
                program.sets_fog_ |= is_output;
                break;
            case output_coordinates:
            case output_coordinates + 1:
            case output_coordinates + 2:
            case output_coordinates + 3:
                output = R::coordinates_at + named - output_coordinates;
                program.sets_coordinates_ |= 1U << (named - output_coordinates);
                break;
            default:
                return {};
            }
            if (!is_output) {
                return {};
            }
            const bool scalar = field(3, 2, 1);
            write((scalar ? next.scalar_to : next.vector_to)[1], output,
                  output_mask);
        }
        program.code_.push_back(next);
        if (field(3, 0, 1)) {
            return program;
        }
    }
    return {};
}

void VertexProgram::run(Registers &registers) const
{
    using Part = Registers::Part;
    auto &all = registers.all_;
    std::fill_n(all.begin(), Registers::temporaries, std::array<Part, 4>{});
    // A program can leave an output or a part of one alone. OpenGL's extension
    // for this chip, NV_vertex_program, starts each at these numbers.
    std::fill(all.begin() + Registers::coordinates_at, all.end(),
              std::array<Part, 4>{0, 0, 0, 1});
    for (const auto &step : code_) {
        std::array<std::array<Part, 4>, 3> v;
        for (unsigned i = 0; i < v.size(); ++i) {
            const auto &from = step.from[i];
            const auto &source = all[from.at];
            for (unsigned n = 0; n < 4; ++n) {
                const Part part = source[from.parts[n]];
                v[i][n] = from.negative ? -part : part;
            }
        }
        const auto &[a, b, c] = v;
        std::array<Part, 4> result{};
        auto each = [&](auto operation) {
            for (unsigned n = 0; n < 4; ++n) {
                result[n] = operation(a[n], b[n], c[n]);
            }
        };
        // The chip takes anything times zero as zero. That differs only for a
        // number without an end. The one known source of those is a shadow view
        // without a width. It leaves the coordinates without an end as well,
        // and the caller drops such a draw.
        const Part dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        switch (step.vector) {
        case vector_move:
            result = a;
            break;
        case vector_multiply:
            each([](Part x, Part y, Part) { return x * y; });
            break;
        case vector_add:
            each([](Part x, Part, Part z) { return x + z; });
            break;
        case vector_multiply_add:
            each([](Part x, Part y, Part z) { return x * y + z; });
            break;
        case vector_dot_3:
            result.fill(dot);
            break;
        case vector_dot_4:
            result.fill(dot + a[3] * b[3]);
            break;
        case vector_least:
            each([](Part x, Part y, Part) { return x < y ? x : y; });
            break;
        case vector_greatest:
            each([](Part x, Part y, Part) { return x > y ? x : y; });
            break;
        case vector_less:
            each(
                [](Part x, Part y, Part) { return x < y ? Part(1) : Part(0); });
            break;
        case vector_not_less:
            each([](Part x, Part y, Part) {
                return x >= y ? Part(1) : Part(0);
            });
            break;
        }
        auto single = c;
        for (unsigned lane = 0; step.scalar > scalar_move && lane < lanes;
             ++lane) {
            const float x = c[0][lane];
            auto all_parts = [&](float value) {
                for (auto &part : single) {
                    part[lane] = value;
                }
            };
            switch (step.scalar) {
            case scalar_reciprocal:
                all_parts(1 / x);
                break;
            case scalar_reciprocal_clamped:
                all_parts(std::copysign(
                    std::clamp(std::fabs(1 / x), 0x1p-64F, 0x1p64F), 1 / x));
                break;
            case scalar_reciprocal_root:
                all_parts(1 / std::sqrt(std::fabs(x)));
                break;
            case scalar_power_of_two:
                // The power of the whole part, what is left, and the power.
                single[0][lane] = std::exp2(std::floor(x));
                single[1][lane] = x - std::floor(x);
                single[2][lane] = std::exp2(x);
                single[3][lane] = 1;
                break;
            }
        }
        auto store = [&](const Target &to, auto value) {
            for (unsigned n = 0; n < 4; ++n) {
                if (to.parts[n]) {
                    all[to.at][n] = value(n);
                }
            }
        };
        for (const auto &to : step.vector_to) {
            store(to, [&](unsigned n) { return result[n]; });
        }
        for (const auto &to : step.scalar_to) {
            store(to, [&](unsigned n) { return single[n]; });
        }
    }
}
} // namespace ngb
