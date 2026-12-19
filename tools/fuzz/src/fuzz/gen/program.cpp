#include "fuzz/gen/program.hpp"

#include "fuzz/gen/body.hpp"
#include "fuzz/gen/emitter.hpp"
#include "fuzz/gen/pool_function.hpp"
#include "fuzz/gen/prelude.hpp"
#include "fuzz/gen/rng.hpp"
#include "fuzz/gen/state.hpp"
#include "fuzz/gen/vec_function.hpp"

namespace mosaic::fuzz {

namespace {

std::string type_text(Kind kind) {
    switch (kind) {
    case Kind::Pair:
        return "Pair";
    case Kind::SharedRef:
        return "&Token";
    case Kind::MutRef:
        return "&mut Token";
    default:
        return "Token";
    }
}

std::string return_text(ReturnKind kind) {
    switch (kind) {
    case ReturnKind::Token:
        return " -> Token";
    case ReturnKind::View:
        return " -> View";
    case ReturnKind::Result:
        return " -> Result<void, Fail>";
    default:
        return "";
    }
}

FunctionSignature random_signature(Rng& rng, int index) {
    FunctionSignature signature;
    signature.name = "f" + std::to_string(index);
    signature.returns = static_cast<ReturnKind>(rng.weighted({4, 3, 2, 3}));

    if (signature.returns == ReturnKind::View) {
        signature.params.push_back(Kind::SharedRef);
        return signature;
    }

    const std::vector<Kind> choices = {Kind::Token, Kind::Pair, Kind::SharedRef, Kind::MutRef};
    const int count = rng.between(signature.returns == ReturnKind::Unit ? 1 : 0, 2);
    for (int i = 0; i < count; ++i) {
        signature.params.push_back(choices[rng.weighted({4, 2, 3, 3})]);
    }
    return signature;
}

bool emit_function(
    Rng& rng,
    Emitter& out,
    ProgramState& program,
    const FunctionSignature& signature,
    int misuse_percent
) {
    std::string header = "fn " + signature.name + "(";
    for (std::size_t i = 0; i < signature.params.size(); ++i) {
        header += i == 0 ? "" : ", ";
        header += "p" + std::to_string(i) + ": " + type_text(signature.params[i]);
    }
    if (signature.returns == ReturnKind::Result) {
        header += signature.params.empty() ? "ok: bool" : ", ok: bool";
    }
    header += ")" + return_text(signature.returns) + " {";

    BodySettings settings;
    settings.misuse_percent = misuse_percent;
    settings.returns = signature.returns;

    out.open(header);
    BodyBuilder builder(rng, out, program, settings);
    for (std::size_t i = 0; i < signature.params.size(); ++i) {
        builder.add_parameter("p" + std::to_string(i), signature.params[i]);
    }

    builder.build_statements(rng.between(2, 10));
    const std::string last = builder.return_statement();
    builder.finish_scope(0);
    if (!last.empty()) {
        out.line(last);
    }
    out.close();
    out.blank();
    return builder.misuse_taken();
}

}

GeneratedProgram generate_program(std::uint64_t seed, const GeneratorSettings& settings) {
    Rng rng(seed);
    ProgramState program;
    Emitter out;

    int misuse_percent = 0;
    if (!rng.chance(settings.clean_percent)) {
        misuse_percent = rng.between(3, settings.max_misuse_percent);
    }

    bool misused = false;
    const bool use_vec = rng.chance(25);
    if (use_vec) {
        misused = emit_vec_function(rng, out, program, "exercise_vec", misuse_percent);
    }

    const bool use_pool = rng.chance(20);
    if (use_pool) {
        misused = emit_pool_function(rng, out, program, "exercise_pool", misuse_percent) || misused;
    }

    const bool use_thread = rng.chance(15);

    const int helpers = rng.between(0, 3);
    for (int i = 0; i < helpers; ++i) {
        const FunctionSignature signature = random_signature(rng, i);
        misused = emit_function(rng, out, program, signature, misuse_percent) || misused;
        program.functions.push_back(signature);
    }

    FunctionSignature entry;
    entry.name = "main";
    out.open("fn main() {");
    BodySettings entry_settings;
    entry_settings.misuse_percent = misuse_percent;
    BodyBuilder builder(rng, out, program, entry_settings);
    if (use_vec) {
        out.line("exercise_vec();");
    }
    if (use_pool) {
        out.line("exercise_pool();");
    }
    out.line("print(6900 + detached_roundtrip(1));");
    if (use_thread) {
        out.line("let fuzz_handle: thread.JoinHandle<i32> = thread.spawn() move {");
        out.line("    print(6903);");
        out.line("    6904");
        out.line("}.unwrap();");
        out.line("print(fuzz_handle.join());");
    }
    builder.build_statements(rng.between(6, 30));
    builder.finish_scope(0);
    misused = builder.misuse_taken() || misused;
    out.close();

    GeneratedProgram result;
    result.lines = prelude_lines(use_vec, use_pool, use_thread);
    result.prelude_lines = result.lines.size();
    result.lines.insert(result.lines.end(), out.lines().begin(), out.lines().end());
    result.intended_valid = !misused;
    return result;
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += line;
        text += '\n';
    }
    return text;
}

}
