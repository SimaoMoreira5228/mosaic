#include "interner.hpp"

namespace mosaic::base {

Symbol Interner::intern(std::string_view text) {
    const auto found = lookup_.find(text);
    if (found != lookup_.end()) {
        return found->second;
    }

    const Symbol symbol{static_cast<std::uint32_t>(strings_.size())};
    const std::string& stored = strings_.emplace_back(text);
    lookup_.emplace(std::string_view(stored), symbol);
    return symbol;
}

}
