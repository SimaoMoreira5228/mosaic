#pragma once

#include <string>

namespace clang {

class MacroInfo;
class Preprocessor;

}

namespace mosaic::c_import {

bool evaluate_float(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    double& value,
    bool& single
);

bool evaluate_text(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    std::string& text
);

}
