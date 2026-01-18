#include "stdlib.hpp"

namespace mosaic::stdlib {

const Module* find(std::string_view name) {
    for (const Module& module : modules()) {
        if (module.name == name) {
            return &module;
        }
    }
    return nullptr;
}

}
