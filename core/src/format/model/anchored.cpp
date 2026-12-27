#include "format/model/anchored.hpp"

#include "format/model/common.hpp"

namespace loomora {
namespace format {
namespace model {

void check_anchored(const AnchoredSet &set, const std::string &entry, Report &report) {
    if (set.name.empty())
        add_error(report, "schema.missing", entry, kItemAnchored, set.id, "name is empty");
    check_length(report, entry, kItemAnchored, set.id, "name", set.name, kMaxNameBytes);
}

} // namespace model
} // namespace format
} // namespace loomora
