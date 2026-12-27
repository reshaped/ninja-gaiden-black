#include "arm_math.h"

#undef sin
#undef cos
#undef tan
#undef asin
#undef acos
#undef atan
#undef atan2
#undef log
#undef log10
#undef pow

namespace ngb
{
namespace
{
// The console's library takes both arcs from this root. Its steps are ordinary
// operations, so each rounds to 24 bits. See sdk/libcmt/math/acos.asm.
double other_leg(double leg)
{
    const float above = float(1.0 + leg), below = float(1.0 - leg);
    return std::sqrt(above * below);
}
} // namespace

Extended sine(double radians)
{
    return {std::sin(radians)};
}

Extended cosine(double radians)
{
    return {std::cos(radians)};
}

Extended tangent(double radians)
{
    return {std::tan(radians)};
}

Extended arc_sine(double sine)
{
    return {std::atan2(sine, other_leg(sine))};
}

Extended arc_cosine(double cosine)
{
    return {std::atan2(other_leg(cosine), cosine)};
}

Extended arc_tangent(double slope)
{
    return {std::atan(slope)};
}

Extended arc_tangent(double y, double x)
{
    return {std::atan2(y, x)};
}

Extended natural_logarithm(double x)
{
    return {std::log(x)};
}

Extended common_logarithm(double x)
{
    return {std::log10(x)};
}

// The console raises 2 to the logarithm times y. It takes the whole part out
// first, so the rest and the power of the rest are each rounded. See
// sdk/libcmt/math/pow.asm and _twoToTOS in support.asm.
Extended power(double x, double y)
{
    if (!(x > 0.0) || std::isinf(x) || !std::isfinite(y)) {
        return {std::pow(x, y)};
    }
    const double exponent = y * std::log2(x);
    const double whole = std::nearbyint(exponent);
    const float rest = float(exponent - whole);
    const float grown = float(std::exp2(double(rest)));
    return {std::ldexp(double(grown), int(whole))};
}
} // namespace ngb
