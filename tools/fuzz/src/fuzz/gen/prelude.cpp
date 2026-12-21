#include "fuzz/gen/prelude.hpp"

#include <set>

#include "fuzz/gen/pool_function.hpp"
#include "fuzz/gen/vec_function.hpp"

namespace mosaic::fuzz {

std::vector<std::string> prelude_lines(bool with_vec, bool with_pool, bool with_thread) {
    std::vector<std::string> lines = {"module fuzz_program;", ""};
    std::set<std::string> imports;
    if (with_vec) {
        const std::vector<std::string> vec = vec_imports();
        imports.insert(vec.begin(), vec.end());
    }
    if (with_pool) {
        const std::vector<std::string> pool = pool_imports();
        imports.insert(pool.begin(), pool.end());
    }
    if (with_thread) {
        imports.insert("import std.thread;");
    }

    for (const std::string& import_line : imports) {
        lines.push_back(import_line);
    }
    if (!imports.empty()) {
        lines.emplace_back();
    }

    const std::vector<std::string> body = {
        "enum Fail {",
        "    Broken,",
        "}",
        "",
        "struct Token {",
        "    id: i32;",
        "    tag: i32;",
        "",
        "    pub fn drop(&mut self) {",
        "        print(-self.id);",
        "    }",
        "}",
        "",
        "struct Pair {",
        "    a: Token;",
        "    b: Token;",
        "}",
        "",
        "struct View {",
        "    token: &Token;",
        "}",
        "",
        "@linear",
        "struct Lin {",
        "    id: i32;",
        "}",
        "",
        "fn make(id: i32) -> Token {",
        "    print(id);",
        "    return Token { id: id, tag: 0 };",
        "}",
        "",
        "fn eat(token: Token) {",
        "    print(5000 + token.tag);",
        "}",
        "",
        "fn eat_pair(pair: Pair) {",
        "    print(5001);",
        "}",
        "",
        "fn eat_array(array: Token[2]) {",
        "    print(5004);",
        "}",
        "",
        "fn eat_maybe(maybe: Option<Token>) {",
        "    print(5002);",
        "}",
        "",
        "fn show(token: &Token) {",
        "    print(5003 + token.tag);",
        "}",
        "",
        "fn nudge(token: &mut Token) {",
        "    token.tag += 1;",
        "}",
        "",
        "fn peek(token: &Token) -> View {",
        "    return View { token: token };",
        "}",
        "",
        "fn open(id: i32) -> Lin {",
        "    print(id);",
        "    return Lin { id: id };",
        "}",
        "",
        "fn close(lin: Lin) {",
        "    let Lin { id } = lin;",
        "    print(-id);",
        "}",
        "",
        "fn step(ok: bool) -> Result<void, Fail> {",
        "    if ok {",
        "        return Ok();",
        "    }",
        "    return Err(Fail.Broken);",
        "}",
        "",
        "fn apply<F: Fn(i32) -> i32>(value: i32, f: F) -> i32 {",
        "    return f(value);",
        "}",
        "",
        "fn consume_once<F: Linear + FnOnce(i32) -> i32>(value: i32, f: F) -> i32 {",
        "    return f(value);",
        "}",
        "",
        "fn detached_roundtrip<T: Detached>(value: T) -> T {",
        "    return value;",
        "}",
        "",
    };

    lines.insert(lines.end(), body.begin(), body.end());
    return lines;
}

}
