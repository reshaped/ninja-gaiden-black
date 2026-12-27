#pragma once

#include "frame/frame.h"
#include <d3d8types.h>
#include <array>

namespace ngb
{
using Vec = std::array<float, 3>;

// sdk/d3d8/send/lighting.cpp tells the chip which lights, material and matrices
// a draw uses. What the chip then does with a vertex is here, in the camera's
// space. Both classes read the states of the current draw once, and stop the
// picture at a state they do not translate.

// How much each of the first world matrices moves a vertex. Together they
// are 1.
constexpr unsigned most_bones = 3;
using Shares = std::array<float, most_bones>;

// Turns a model's normals into the camera's space.
class EyeNormals
{
  public:
    // Each vertex is shared by this many of the first world matrices.
    explicit EyeNormals(unsigned bones);
    Vec turn(const Vec &normal, const Shares &shares) const;

  private:
    std::array<D3DMATRIX, most_bones> inverses_;
    unsigned bones_;
    bool normalize_;
};

// The direction in which the view of a vertex leaves it again, as a mirror with
// this normal sends it.
Vec reflection(const Vec &eye, const Vec &normal);

// The two colors of a vertex. The second is added after the textures.
struct VertexColors {
    frame::Color diffuse, specular;
};

// Gives a vertex the colors that the game's lights and material make of it.
class VertexLight
{
  public:
    VertexLight();
    // Without a light the colors depend on no normal.
    bool reads_normals() const
    {
        return lamp_count_;
    }
    VertexColors shade(const Vec &eye, const Vec &normal,
                       const VertexColors &vertex) const;

  private:
    struct Lamp {
        bool local; // at a place, and not from a direction
        Vec to; // the place, or the direction to the light
        Vec half; // between the directions to the light and to the camera
        float range;
        Vec fade; // over 1, over the distance and over its square
        Vec ambient, diffuse, specular;
    };
    // Where the material takes a color from. The vertex can stand in for it.
    struct Source {
        unsigned from; // 0 for the material, then the vertex's two colors
        frame::Color material;

        const frame::Color &pick(const VertexColors &vertex) const
        {
            return !from ? material
                         : (from == 1 ? vertex.diffuse : vertex.specular);
        }
        // The SDK multiplies a light by the material's color before the chip
        // gets it. The chip multiplies the sum of the lights by the vertex's.
        Vec sent(const D3DCOLORVALUE &light) const;
        float finish(float sum, const VertexColors &vertex, unsigned i) const;
    };
    static Source source(unsigned state, const D3DCOLORVALUE &material);
    void add(unsigned slot);
    float highlight(float x) const;

    bool lit_, shiny_;
    Source ambient_, diffuse_, specular_, emissive_;
    Vec curve_{};
    Vec scene_;
    std::array<Lamp, 8> lamps_;
    unsigned lamp_count_ = 0;
};
} // namespace ngb
