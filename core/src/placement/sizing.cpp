#include "placement/sizing.hpp"

#include <cmath>

namespace loomora {
namespace placement {

double target_size_um(double rho, std::int64_t spacing_um) {
    const double s = static_cast<double>(spacing_um);
    const double floored = rho < kSizingRhoFloor ? kSizingRhoFloor : rho;
    const double size = s / std::sqrt(floored);
    const double cap = kSizingCapFactor * s;
    return size < cap ? size : cap;
}

} // namespace placement
} // namespace loomora
