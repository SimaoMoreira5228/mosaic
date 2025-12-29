#pragma once

#include "ast/ids.hpp"

namespace mosaic::sema {

using DefId = front::Id<struct DefTag>;
using ModuleId = front::Id<struct ModuleTag>;

}
