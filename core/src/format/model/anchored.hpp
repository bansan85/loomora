// Anchored nail set (anchored.json, ADR 0048): one named set of anchored rules of an image, an item
// of the project. The rules of the set are in compute.json (a later step). The item holds its
// identity.
#ifndef LOOMORA_FORMAT_MODEL_ANCHORED_HPP
#define LOOMORA_FORMAT_MODEL_ANCHORED_HPP

#include <cstdint>
#include <string>

#include "format/report.hpp"

namespace loomora {
namespace format {
namespace model {

// JSON key order of anchored.json: id, name, image.
struct AnchoredSet {
    std::uint32_t id = 0;    // unique in the project, 1 or more in a file
    std::string name;        // up to 256 bytes, unique among the sets of the same image
    std::uint32_t image = 0; // identifier of the owning image, 1 or more in a file
};

// The rules of one set that need no other item: the name is not empty and at most 256 bytes. The
// uniqueness of the name and the existence of the image are check_anchored_sets'
// (validate/validator.hpp).
void check_anchored(const AnchoredSet &set, const std::string &entry, Report &report);

} // namespace model
} // namespace format
} // namespace loomora

#endif
