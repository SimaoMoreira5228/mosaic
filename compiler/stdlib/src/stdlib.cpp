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

const SupportFile* find_support(std::string_view name) {
    for (const SupportFile& file : support_files()) {
        if (file.name == name) {
            return &file;
        }
    }
    return nullptr;
}

}
