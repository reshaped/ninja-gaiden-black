#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ngb
{
using Register = std::array<float, 4>;

// Runs a vertex program from the words that the game loads into the chip. Their
// layout is public, for example in the source of the xemu emulator and of the
// compiler that nxdk uses.
class VertexProgram
{
  public:
    static constexpr unsigned inputs = 16, constants = 192, stages = 4;
    // How many vertices go through the program at once. A receiver often has a
    // thousand, and one at a time took as long as the rest of the picture.
    static constexpr unsigned lanes = 4;

    // Every register that a program can name, for each of the vertices.
    class Registers
    {
      public:
        void input(unsigned lane, unsigned which, const Register &value)
        {
            for (unsigned n = 0; n < value.size(); ++n) {
                all_[temporaries + which][n][lane] = value[n];
            }
        }
        // The vertices share the constants.
        void constant(unsigned which, const Register &value)
        {
            for (unsigned n = 0; n < value.size(); ++n) {
                all_[temporaries + inputs + which][n] = value[n];
            }
        }
        // Where the program put the vertex on the target, in pixels and steps
        // of depth. The fourth number is what it divided the others by.
        Register position(unsigned lane) const
        {
            return get(position_at, lane);
        }
        // The coordinates of a texture stage.
        Register coordinates(unsigned lane, unsigned stage = 0) const
        {
            return get(coordinates_at + stage, lane);
        }
        Register diffuse(unsigned lane) const
        {
            return get(diffuse_at, lane);
        }
        Register specular(unsigned lane) const
        {
            return get(specular_at, lane);
        }
        // The chip takes the fog's number from the first part of its output.
        float fog(unsigned lane) const
        {
            return all_[fog_at][0][lane];
        }

      private:
        friend VertexProgram;
        // The last temporary is the position, which a program can read back.
        // Only the other outputs are out of the chip's own order.
        static constexpr unsigned temporaries = 13, position_at = 12,
                                  coordinates_at =
                                      temporaries + inputs + constants,
                                  diffuse_at = coordinates_at + stages,
                                  specular_at = diffuse_at + 1,
                                  fog_at = specular_at + 1;
        // The same part of a register for all the vertices.
        using Part = float __attribute__((ext_vector_type(lanes)));
        std::array<std::array<Part, 4>, fog_at + 1> all_{};

        Register get(unsigned at, unsigned lane) const
        {
            const auto &from = all_[at];
            return {from[0][lane], from[1][lane], from[2][lane], from[3][lane]};
        }
    };

    // The program whose first instruction starts the words. It has no value if
    // an instruction does what run cannot, such as writing another output.
    static std::optional<VertexProgram> decode(std::span<const unsigned> words);
    // Whether any instruction reads this input.
    bool reads(unsigned input) const
    {
        return reads_ >> input & 1;
    }
    // Whether any instruction gives the fog a number.
    bool sets_fog() const
    {
        return sets_fog_;
    }
    // Whether any instruction gives a texture stage its coordinates.
    bool sets_coordinates(unsigned stage) const
    {
        return sets_coordinates_ >> stage & 1;
    }
    void run(Registers &registers) const;

  private:
    struct Operand {
        uint8_t at = 0;
        std::array<uint8_t, 4> parts{};
        bool negative = false;
    };
    struct Target {
        uint8_t at = 0;
        std::array<bool, 4> parts{};
    };
    // One word triple drives two units at once. Both read before either writes.
    struct Instruction {
        uint8_t vector = 0, scalar = 0;
        std::array<Operand, 3> from;
        std::array<Target, 2> vector_to, scalar_to;
    };
    std::vector<Instruction> code_;
    unsigned reads_ = 0;
    unsigned sets_coordinates_ = 0;
    bool sets_fog_ = false;
};
} // namespace ngb
