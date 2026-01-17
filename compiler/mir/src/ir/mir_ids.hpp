#pragma once

#include "ast/ids.hpp"

namespace mosaic::mir {

using front::Id;
using front::List;

using BlockId = Id<struct BlockTag>;
using LocalId = Id<struct LocalTag>;
using ConstId = Id<struct ConstTag>;
using ObligationId = Id<struct ObligationTag>;

}
