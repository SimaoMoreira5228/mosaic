#pragma once

#include <string>
#include <string_view>

#include "ir/body.hpp"
#include "ir/env.hpp"
#include "types/print/print.hpp"

namespace mosaic::mir {

class Printer {
  public:
    Printer(const Body& body, const Env& env);

    [[nodiscard]] std::string body_text();

  private:
    void header(std::string& out);
    void block(std::string& out, BlockId id);
    void statement(std::string& out, const Statement& statement);
    void terminator(std::string& out, const Terminator& terminator);
    void callee_text(std::string& out, const Callee& callee);

    void place(std::string& out, const Place& place);
    void operand(std::string& out, const Operand& operand);
    void constant(std::string& out, const Constant& constant);
    void rvalue(std::string& out, const Rvalue& value);
    void aggregate(std::string& out, const Aggregate& value);
    void operands(std::string& out, List<Operand> list);
    void type_args(std::string& out, List<TypeArg> list);
    void def_name(std::string& out, sema::DefId def);
    void variant_name(std::string& out, sema::TypeRef type, std::uint32_t variant);
    [[nodiscard]] std::string type_text(sema::TypeRef type);

    const Body& body_;
    const Env& env_;
    sema::TypePrinter types_;
};

}
