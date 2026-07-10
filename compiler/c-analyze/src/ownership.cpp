#include "ownership.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "summary.hpp"

#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/Stmt.h"
#include "clang/Analysis/CFG.h"
#include "clang/Basic/SourceManager.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/Casting.h"

namespace mosaic::c_analyze {

namespace {

constexpr unsigned owned = 1U;
constexpr unsigned released = 2U;
constexpr unsigned unknown_path = 4U;

constexpr std::string_view leak_code = "CA100";
constexpr std::string_view double_free_code = "CA101";
constexpr std::string_view use_after_free_code = "CA102";

using State = llvm::DenseMap<const clang::VarDecl*, unsigned>;

struct Location {
    std::string file;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

const clang::Expr* unwrap(const clang::Expr* expression) {
    while (expression != nullptr) {
        if (const auto* parens = llvm::dyn_cast<clang::ParenExpr>(expression)) {
            expression = parens->getSubExpr();
            continue;
        }
        if (const auto* cast = llvm::dyn_cast<clang::CastExpr>(expression)) {
            expression = cast->getSubExpr();
            continue;
        }
        if (const auto* cleanups = llvm::dyn_cast<clang::ExprWithCleanups>(expression)) {
            expression = cleanups->getSubExpr();
            continue;
        }
        break;
    }
    return expression;
}

const clang::VarDecl* referenced_variable(const clang::Expr* expression) {
    expression = unwrap(expression);
    if (expression == nullptr) {
        return nullptr;
    }
    const auto* reference = llvm::dyn_cast<clang::DeclRefExpr>(expression);
    if (reference == nullptr) {
        return nullptr;
    }
    return llvm::dyn_cast<clang::VarDecl>(reference->getDecl());
}

const clang::VarDecl* dereferenced_variable(const clang::Expr* expression) {
    expression = unwrap(expression);
    if (expression == nullptr) {
        return nullptr;
    }
    if (const auto* unary = llvm::dyn_cast<clang::UnaryOperator>(expression)) {
        if (unary->getOpcode() == clang::UO_Deref) {
            return referenced_variable(unary->getSubExpr());
        }
        return nullptr;
    }
    if (const auto* subscript = llvm::dyn_cast<clang::ArraySubscriptExpr>(expression)) {
        return referenced_variable(subscript->getBase());
    }
    if (const auto* member = llvm::dyn_cast<clang::MemberExpr>(expression)) {
        if (member->isArrow()) {
            return referenced_variable(member->getBase());
        }
    }
    return nullptr;
}

bool is_allocation(const clang::FunctionDecl* callee) {
    if (callee == nullptr) {
        return false;
    }
    return callee->getName() == "malloc" || callee->getName() == "calloc" ||
        callee->getName() == "realloc";
}

const clang::CallExpr* allocation_call(const clang::Expr* expression) {
    expression = unwrap(expression);
    if (expression == nullptr) {
        return nullptr;
    }
    const auto* call = llvm::dyn_cast<clang::CallExpr>(expression);
    if (call == nullptr || !is_allocation(call->getDirectCallee())) {
        return nullptr;
    }
    return call;
}

const clang::VarDecl* argument_variable(const clang::CallExpr& call, unsigned index) {
    if (index >= call.getNumArgs()) {
        return nullptr;
    }
    return referenced_variable(call.getArg(index));
}

bool is_pointer_valued(const clang::Stmt& statement) {
    const auto* expression = llvm::dyn_cast<clang::Expr>(&statement);
    return expression != nullptr && expression->getType()->isPointerType();
}

void escape_aliases(const clang::Stmt* statement, State& state);

void escape_declaration(const clang::Expr* expression, State& state) {
    if (const clang::VarDecl* variable = referenced_variable(expression)) {
        state.erase(variable);
    }
}

void escape_aliases(const clang::Stmt* statement, State& state) {
    if (statement == nullptr) {
        return;
    }
    if (const auto* reference = llvm::dyn_cast<clang::DeclRefExpr>(statement)) {
        if (const auto* variable = llvm::dyn_cast<clang::VarDecl>(reference->getDecl())) {
            state.erase(variable);
        }
        return;
    }
    if (const auto* cast = llvm::dyn_cast<clang::CastExpr>(statement)) {
        escape_aliases(cast->getSubExpr(), state);
        return;
    }
    if (const auto* parens = llvm::dyn_cast<clang::ParenExpr>(statement)) {
        escape_aliases(parens->getSubExpr(), state);
        return;
    }
    if (const auto* cleanups = llvm::dyn_cast<clang::ExprWithCleanups>(statement)) {
        escape_aliases(cleanups->getSubExpr(), state);
        return;
    }
    if (const auto* unary = llvm::dyn_cast<clang::UnaryOperator>(statement)) {
        if (unary->getOpcode() == clang::UO_AddrOf) {
            escape_declaration(unary->getSubExpr(), state);
            return;
        }
        if (unary->getOpcode() == clang::UO_Deref) {
            return;
        }
        if (unary->isIncrementDecrementOp()) {
            escape_declaration(unary->getSubExpr(), state);
        }
        return;
    }
    if (llvm::isa<clang::MemberExpr>(statement) ||
        llvm::isa<clang::ArraySubscriptExpr>(statement)) {
        return;
    }
    if (const auto* conditional = llvm::dyn_cast<clang::ConditionalOperator>(statement)) {
        escape_aliases(conditional->getTrueExpr(), state);
        escape_aliases(conditional->getFalseExpr(), state);
        return;
    }
    if (const auto* binary = llvm::dyn_cast<clang::BinaryOperator>(statement)) {
        if (binary->getOpcode() == clang::BO_Comma || binary->isAssignmentOp()) {
            escape_aliases(binary->getRHS(), state);
            return;
        }
        if (is_pointer_valued(*binary)) {
            escape_aliases(binary->getLHS(), state);
            escape_aliases(binary->getRHS(), state);
        }
        return;
    }
    if (llvm::isa<clang::CallExpr>(statement)) {
        return;
    }
    for (const clang::Stmt* child : statement->children()) {
        escape_aliases(child, state);
    }
}

bool same_state(const State& left, const State& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (const auto& entry : left) {
        const auto found = right.find(entry.first);
        if (found == right.end() || found->second != entry.second) {
            return false;
        }
    }
    return true;
}

void merge_states(State& merged, const llvm::SmallVectorImpl<const State*>& sources) {
    for (const State* source : sources) {
        for (const auto& entry : *source) {
            merged[entry.first] |= entry.second;
        }
    }
    for (auto& entry : merged) {
        for (const State* source : sources) {
            if (source->find(entry.first) == source->end()) {
                entry.second |= unknown_path;
                break;
            }
        }
    }
}

class Flow {
  public:
    Flow(
        const clang::FunctionDecl& function,
        clang::ASTContext& context,
        std::string_view fallback_file,
        std::vector<Finding>& findings
    ) :
        function_(function), context_(context), sources_(context.getSourceManager()),
        fallback_file_(fallback_file), findings_(findings) {
    }

    void run();

  private:
    void transfer_block(const clang::CFGBlock& block, State& state, bool report);
    void transfer_statement(const clang::Stmt* statement, State& state, bool report);
    void transfer_expression(const clang::Stmt* statement, State& state, bool report);
    void handle_initializer(
        const clang::VarDecl& variable,
        const clang::Expr& initializer,
        State& state,
        bool report
    );
    void handle_assignment(const clang::BinaryOperator& assignment, State& state, bool report);
    void handle_call(const clang::CallExpr& call, State& state, bool report);
    void check_use(const clang::Expr* expression, const State& state, bool report);
    void
    release(const clang::VarDecl& variable, const clang::CallExpr& call, State& state, bool report);
    void transfer_ownership(const clang::VarDecl& variable, State& state);
    void add_finding(
        std::string_view code,
        FindingSeverity severity,
        EvidenceClass evidence,
        clang::SourceLocation location,
        std::string message
    );
    [[nodiscard]] Location locate(clang::SourceLocation location) const;

    const clang::FunctionDecl& function_;
    clang::ASTContext& context_;
    const clang::SourceManager& sources_;
    std::string_view fallback_file_;
    std::vector<Finding>& findings_;
    llvm::SmallPtrSet<const clang::Expr*, 8> reported_uses_;
};

Location Flow::locate(clang::SourceLocation location) const {
    Location result;
    result.file = std::string(fallback_file_);
    if (location.isInvalid()) {
        return result;
    }
    const clang::PresumedLoc presumed = sources_.getPresumedLoc(sources_.getExpansionLoc(location));
    if (presumed.isInvalid()) {
        return result;
    }
    if (presumed.getFilename() != nullptr) {
        result.file = presumed.getFilename();
    }
    result.line = presumed.getLine();
    result.column = presumed.getColumn();
    return result;
}

void Flow::add_finding(
    std::string_view code,
    FindingSeverity severity,
    EvidenceClass evidence,
    clang::SourceLocation location,
    std::string message
) {
    const Location where = locate(location);
    Finding finding;
    finding.function = function_.getNameAsString();
    finding.file = where.file;
    finding.code = std::string(code);
    finding.message = std::move(message);
    finding.line = where.line;
    finding.column = where.column;
    finding.severity = severity;
    finding.evidence = evidence;
    findings_.push_back(std::move(finding));
}

void Flow::check_use(const clang::Expr* expression, const State& state, bool report) {
    if (!report) {
        return;
    }
    expression = unwrap(expression);
    const clang::VarDecl* variable = dereferenced_variable(expression);
    if (variable == nullptr) {
        return;
    }
    const auto found = state.find(variable);
    if (found == state.end() || (found->second & released) == 0U) {
        return;
    }
    if (!reported_uses_.insert(expression).second) {
        return;
    }
    const bool definite = found->second == released;
    const std::string name = variable->getNameAsString();
    add_finding(
        use_after_free_code,
        definite ? FindingSeverity::Error : FindingSeverity::Warning,
        definite ? EvidenceClass::Proved : EvidenceClass::Potential,
        expression->getBeginLoc(),
        definite ? std::string("pointer '") + name + "' is dereferenced after it is released"
                 : std::string("pointer '") + name + "' may be dereferenced after it is released"
    );
}

void Flow::release(
    const clang::VarDecl& variable,
    const clang::CallExpr& call,
    State& state,
    bool report
) {
    const auto found = state.find(&variable);
    if (found == state.end()) {
        return;
    }
    const unsigned value = found->second;
    if ((value & released) != 0U) {
        if (report) {
            const bool definite = value == released;
            const std::string name = variable.getNameAsString();
            add_finding(
                double_free_code,
                FindingSeverity::Error,
                definite ? EvidenceClass::Proved : EvidenceClass::Potential,
                call.getBeginLoc(),
                definite ? std::string("pointer '") + name + "' is released more than once"
                         : std::string("pointer '") + name + "' may be released more than once"
            );
        }
        found->second = (value & unknown_path) | released;
        return;
    }
    if ((value & owned) != 0U) {
        found->second = (value & unknown_path) | released;
    }
}

void Flow::transfer_ownership(const clang::VarDecl& variable, State& state) {
    const auto found = state.find(&variable);
    if (found == state.end()) {
        return;
    }
    if ((found->second & (owned | released)) != 0U) {
        found->second = (found->second & unknown_path) | released;
    }
}

void Flow::handle_initializer(
    const clang::VarDecl& variable,
    const clang::Expr& initializer,
    State& state,
    bool report
) {
    if (const clang::CallExpr* call = allocation_call(&initializer)) {
        if (call->getDirectCallee()->getName() == "realloc") {
            const clang::VarDecl* source = argument_variable(*call, 0);
            if (source != nullptr && source != &variable) {
                transfer_ownership(*source, state);
            }
        }
        state[&variable] = owned;
        return;
    }
    escape_aliases(&initializer, state);
    transfer_expression(&initializer, state, report);
}

void Flow::handle_assignment(const clang::BinaryOperator& assignment, State& state, bool report) {
    const clang::Expr* left = assignment.getLHS();
    const clang::Expr* right = assignment.getRHS();
    check_use(left, state, report);
    check_use(right, state, report);
    const clang::VarDecl* target = referenced_variable(left);
    const clang::CallExpr* allocation = allocation_call(right);

    if (target != nullptr && allocation != nullptr) {
        if (allocation->getDirectCallee()->getName() == "realloc") {
            const clang::VarDecl* source = argument_variable(*allocation, 0);
            if (source != nullptr && source != target) {
                transfer_ownership(*source, state);
            }
        }
        state[target] = owned;
        return;
    }

    if (target != nullptr) {
        const clang::VarDecl* source = referenced_variable(right);
        if (source == target) {
            transfer_expression(right, state, report);
            return;
        }
        escape_aliases(right, state);
        state.erase(target);
        transfer_expression(right, state, report);
        return;
    }

    escape_aliases(right, state);
    transfer_expression(right, state, report);
}

void Flow::handle_call(const clang::CallExpr& call, State& state, bool report) {
    const clang::FunctionDecl* callee = call.getDirectCallee();
    if (callee != nullptr) {
        if (callee->getName() == "free") {
            const clang::VarDecl* variable = argument_variable(call, 0);
            if (variable != nullptr) {
                release(*variable, call, state, report);
            }
            return;
        }
        if (callee->getName() == "realloc") {
            const clang::VarDecl* variable = argument_variable(call, 0);
            if (variable != nullptr) {
                transfer_ownership(*variable, state);
            }
            for (unsigned index = 1; index < call.getNumArgs(); ++index) {
                transfer_expression(call.getArg(index), state, report);
            }
            return;
        }
    }

    for (const clang::Expr* argument : call.arguments()) {
        escape_aliases(argument, state);
        transfer_expression(argument, state, report);
    }
    if (callee == nullptr) {
        escape_aliases(call.getCallee(), state);
        transfer_expression(call.getCallee(), state, report);
    }
}

void Flow::transfer_expression(const clang::Stmt* statement, State& state, bool report) {
    if (statement == nullptr) {
        return;
    }
    if (const auto* expression = llvm::dyn_cast<clang::Expr>(statement)) {
        check_use(expression, state, report);
    }
    if (const auto* call = llvm::dyn_cast<clang::CallExpr>(statement)) {
        handle_call(*call, state, report);
        return;
    }
    if (const auto* assignment = llvm::dyn_cast<clang::BinaryOperator>(statement)) {
        if (assignment->getOpcode() == clang::BO_Assign) {
            handle_assignment(*assignment, state, report);
            return;
        }
    }
    if (const auto* unary = llvm::dyn_cast<clang::UnaryOperator>(statement)) {
        if (unary->getOpcode() == clang::UO_AddrOf) {
            escape_declaration(unary->getSubExpr(), state);
            return;
        }
    }
    for (const clang::Stmt* child : statement->children()) {
        transfer_expression(child, state, report);
    }
}

void Flow::transfer_statement(const clang::Stmt* statement, State& state, bool report) {
    if (statement == nullptr) {
        return;
    }
    if (const auto* declaration = llvm::dyn_cast<clang::DeclStmt>(statement)) {
        for (const clang::Decl* decl : declaration->decls()) {
            const auto* variable = llvm::dyn_cast<clang::VarDecl>(decl);
            if (variable == nullptr) {
                continue;
            }
            if (const clang::Expr* initializer = variable->getInit()) {
                handle_initializer(*variable, *initializer, state, report);
            }
        }
        return;
    }
    if (const auto* returned = llvm::dyn_cast<clang::ReturnStmt>(statement)) {
        escape_aliases(returned->getRetValue(), state);
        transfer_expression(returned->getRetValue(), state, report);
        return;
    }
    if (llvm::isa<clang::IfStmt>(statement) || llvm::isa<clang::ForStmt>(statement) ||
        llvm::isa<clang::WhileStmt>(statement) || llvm::isa<clang::DoStmt>(statement) ||
        llvm::isa<clang::SwitchStmt>(statement) || llvm::isa<clang::CompoundStmt>(statement)) {
        return;
    }
    transfer_expression(statement, state, report);
}

void Flow::transfer_block(const clang::CFGBlock& block, State& state, bool report) {
    for (const clang::CFGElement& element : block) {
        const std::optional<clang::CFGStmt> statement = element.getAs<clang::CFGStmt>();
        if (!statement) {
            continue;
        }
        transfer_statement(statement->getStmt(), state, report);
    }
}

void Flow::run() {
    clang::CFG::BuildOptions options;
    const std::unique_ptr<clang::CFG> cfg =
        clang::CFG::buildCFG(&function_, function_.getBody(), &context_, options);
    if (!cfg) {
        return;
    }

    const std::size_t count = cfg->getNumBlockIDs();
    std::vector<State> in(count);
    std::vector<State> out(count);
    std::vector<char> reachable(count, 0);

    const clang::CFGBlock& entry = cfg->getEntry();
    reachable[entry.getBlockID()] = 1;

    const std::size_t rounds = (count + 1) * 8;
    for (std::size_t round = 0; round < rounds; ++round) {
        bool changed = false;
        for (const clang::CFGBlock* block : *cfg) {
            const unsigned id = block->getBlockID();
            if (block != &entry) {
                llvm::SmallVector<const State*, 4> sources;
                for (const auto& adjacent : block->preds()) {
                    const clang::CFGBlock* parent = adjacent.getReachableBlock();
                    if (parent == nullptr || reachable[parent->getBlockID()] == 0) {
                        continue;
                    }
                    sources.push_back(&out[parent->getBlockID()]);
                }
                if (sources.empty()) {
                    continue;
                }
                State merged;
                merge_states(merged, sources);
                reachable[id] = 1;
                if (!same_state(in[id], merged)) {
                    in[id] = std::move(merged);
                    changed = true;
                }
            }

            State state = in[id];
            transfer_block(*block, state, false);
            if (!same_state(out[id], state)) {
                out[id] = std::move(state);
                changed = true;
            }
        }
        if (!changed) {
            break;
        }
    }

    for (const clang::CFGBlock* block : *cfg) {
        if (reachable[block->getBlockID()] == 0) {
            continue;
        }
        State state = in[block->getBlockID()];
        transfer_block(*block, state, true);
    }

    const clang::CFGBlock& exit = cfg->getExit();
    if (reachable[exit.getBlockID()] == 0) {
        return;
    }
    for (const auto& entry_state : in[exit.getBlockID()]) {
        const unsigned value = entry_state.second;
        if ((value & owned) == 0U) {
            continue;
        }
        const clang::VarDecl* variable = entry_state.first;
        const bool definite = value == owned;
        const std::string name = variable->getNameAsString();
        add_finding(
            leak_code,
            FindingSeverity::Warning,
            definite ? EvidenceClass::Proved : EvidenceClass::Potential,
            variable->getLocation(),
            definite ? std::string("pointer '") + name + "' is never released before function exit"
                     : std::string("pointer '") + name + "' may leak on some exit paths"
        );
    }
}

}

void analyze_ownership(
    const clang::FunctionDecl& function,
    clang::ASTContext& context,
    std::string_view fallback_file,
    std::vector<Finding>& findings
) {
    Flow flow(function, context, fallback_file, findings);
    flow.run();
}

}
