#include "diagnostics/explain.hpp"

#include <array>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "run/pipeline.hpp"

namespace mosaic::driver {

namespace {

struct Explanation {
    std::string_view code;
    std::string_view summary;
    std::string_view detail;
    std::string_view accepted;
    std::string_view rejected;
};

constexpr std::array<Explanation, 15> explanations = {{
    Explanation{
        .code = "E-CLEANUP-PENDING-MOVE",
        .summary = "moving a value that a defer or errdefer still has to release",
        .detail =
            "A pending `defer` keeps cleanup registered for a value. Moving that value hands it to "
            "someone else while the defer still releases it, so the release can run twice or on a "
            "dead value. Either drop the defer, move after the defer has run, or use `errdefer` "
            "when the move only happens on the success path.",
        .accepted = R"(struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn deinit(&mut self);
}

fn consume(b: Buffer);

fn handoff() {
    var d = Buffer.allocate(16);
    errdefer d.deinit();
    consume(move(d));
}
)",
        .rejected = R"(struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn deinit(&mut self);
}

fn consume(b: Buffer);

fn handoff() {
    var d = Buffer.allocate(16);
    defer d.deinit();
    consume(move(d));
}
)",
    },
    Explanation{
        .code = "E-OWN-UNCONSUMED",
        .summary = "a resource value leaves scope without being released or handed off",
        .detail =
            "Mosaic treats a live, uniquely owned resource that silently leaves scope as an error. "
            "Release it with scoped cleanup, pass it on with `move`, or mark the binding `@manual` "
            "when the release really happens elsewhere. The current checker does not emit this "
            "code yet; the rule is normative and the snippet below is what it will reject.",
        .accepted = R"(struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn deinit(&mut self);
}

fn scoped() {
    var b = Buffer.allocate(64);
    defer b.deinit();
}
)",
        .rejected = R"(struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn deinit(&mut self);
}

fn leak() {
    var b = Buffer.allocate(64);
}
)",
    },
    Explanation{
        .code = "E-BORROW-CONFLICT",
        .summary = "a shared and an exclusive borrow are live at the same time",
        .detail =
            "A shared borrow `&T` and an exclusive borrow `&mut T` cannot overlap while either one "
            "is still used. This error means the second borrow starts before the first one ends. "
            "Put the uses in separate scopes, or take the mutable borrow after the last shared "
            "read.",
        .accepted = R"(struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn read(&self) -> usize;
    pub fn write(&mut self, text: string_view);
}

fn ok() {
    var c = Buffer.allocate(64);
    let view: &Buffer = &c;
    view.read();
    let write: &mut Buffer = &mut c;
    write.write("x");
}
)",
        .rejected = R"(struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn read(&self) -> usize;
    pub fn write(&mut self, text: string_view);
}

fn bad() {
    var c = Buffer.allocate(64);
    let view: &Buffer = &c;
    let write: &mut Buffer = &mut c;
    view.read();
}
)",
    },
    Explanation{
        .code = "E-TYPE-ARITY",
        .summary = "a call passes the wrong number of arguments",
        .detail =
            "Each parameter needs exactly one argument here; missing arguments are not filled in "
            "by defaults or by an implicit receiver. Check the declared signature at the call "
            "site. C variadic functions still require all of their fixed parameters.",
        .accepted = R"(fn add(a: i32, b: i32) -> i32 {
    return a + b;
}

fn main() {
    let sum = add(1, 2);
}
)",
        .rejected = R"(fn add(a: i32, b: i32) -> i32 {
    return a + b;
}

fn main() {
    let sum = add(1);
}
)",
    },
    Explanation{
        .code = "E-TYPE-MISMATCH",
        .summary = "a value has the wrong type for its context",
        .detail =
            "Mosaic does not insert implicit numeric or boolean conversions. Convert explicitly "
            "with `as`, construct the required type, or change the binding or return type. The "
            "primary location points at the expression whose type is wrong.",
        .accepted = R"(fn flag() -> bool {
    return true;
}
)",
        .rejected = R"(fn flag() -> bool {
    return 1;
}
)",
    },
    Explanation{
        .code = "E-TYPE-UNSAFE",
        .summary = "an unsafe operation appears outside an unsafe context",
        .detail =
            "Calling an `unsafe` function, dereferencing a raw pointer, or casting an integer to a "
            "pointer requires an `unsafe` block or an enclosing `unsafe fn`. Mark the smallest "
            "region that needs it. An `unsafe` block records that the operation was reviewed; it "
            "does not turn off the rest of the checker.",
        .accepted = R"(unsafe fn danger() {}

fn main() {
    unsafe {
        danger();
    }
}
)",
        .rejected = R"(unsafe fn danger() {}

fn main() {
    danger();
}
)",
    },
    Explanation{
        .code = "E-C-IMPORT",
        .summary = "a C header could not be imported",
        .detail =
            "The importer could not produce a module for the named header. The header may be "
            "missing, one of its includes may be missing, or it may use a construct the importer "
            "does not support. The message after the code names the header and the underlying "
            "Clang error. Add the include directory or define under `[c]` in `mosaic.toml`, or fix "
            "the header.",
        .accepted = R"(module main;

import c "math.h" as math;

fn main() {
    print(math.sqrt(9.0));
}
)",
        .rejected = R"(module main;

import c "mosaic-missing-header.h" as missing;
)",
    },
    Explanation{
        .code = "E-TYPE-EXPORT",
        .summary = "an exported function uses a type the C ABI lowering does not support",
        .detail =
            "Only the D53 table may cross an `@export` boundary. Scalars, pointers, slices, "
            "`string_view`, `c_string_view`, `Option<&T>`, payload-free enums, `@repr(C)` structs "
            "and non-pointer `Option`/`Result` are supported. Plain structs, owning types, "
            "closures and generics need a raw pointer plus explicit create/destroy exports.",
        .accepted = R"(
@export("add")
pub fn add(a: i32, b: i32) -> i32 {
    return a + b;
}
)",
        .rejected = R"(
pub struct Plain {
    x: i32;
}

@export("takes")
pub fn takes(value: Plain) {
}
)",
    },
    Explanation{
        .code = "E-TYPE-REPR",
        .summary = "a `@repr` attribute is malformed or used on the wrong item",
        .detail =
            "`@repr(C)` marks a struct for the C layout and exported ABI. `@repr(union)` marks "
            "overlapping fields. `@repr(C, packed)` removes internal padding and "
            "`@repr(C, align(N))` raises the alignment; both need an explicit `@repr(C)`. "
            "`@repr` on an enum accepts only an integer type.",
        .accepted = R"(
@repr(C)
pub struct Point {
    x: i32;
    y: i32;
}
)",
        .rejected = R"(
@repr(packed)
pub struct Bad {
    x: i32;
}
)",
    },
    Explanation{
        .code = "E-BITFIELD",
        .summary = "a `@bitfield` attribute is malformed",
        .detail =
            "`@bitfield(offset, width, signed)` describes one imported C bitfield. It is only "
            "valid on a bodyless function. The offset is a zero-based bit position from the "
            "record start, the width is 1 to 64, and the signed flag is `0` or `1`. The importer "
            "generates these attributes; hand-written copies must match a real field.",
        .accepted = R"(
struct bits {}

@bitfield(0, 3, 0)
fn read_flags(self: raw<bits>) -> u64;
)",
        .rejected = R"(
struct bits {}

@bitfield(0, 0, 0)
fn read_flags(self: raw<bits>) -> u64;
)",
    },
    Explanation{
        .code = "E-STATE",
        .summary = "a `@state` attribute is malformed or used on the wrong item",
        .detail =
            "`@state` marks the one struct whose storage the hot-reload host owns. It needs "
            "`@repr(C)` so the layout is known, and it cannot be combined with `@repr(union)`, "
            "used on an enum, repeated, or given arguments. A package may declare only one "
            "`@state` struct. The attribute does not change the layout.",
        .accepted = R"(
@repr(C)
@state
pub struct Counter {
    value: i64;
}
)",
        .rejected = R"(
@state
pub struct Counter {
    value: i64;
}
)",
    },
    Explanation{
        .code = "E-MODULE-ATTR",
        .summary = "a module attribute is unknown or malformed",
        .detail =
            "Module attributes precede the `module` declaration. `@reloadable` marks a module "
            "for the development watch loop and takes no arguments. Every other module "
            "attribute is rejected.",
        .accepted = R"(
@reloadable
module shapes;

pub struct Point {
    x: i32;
    y: i32;
}
)",
        .rejected = R"(
@reloadable(1)
module shapes;

pub struct Point {
    x: i32;
}
)",
    },
    Explanation{
        .code = "E-CHECKFREE",
        .summary = "a `@checkfree` function still contains a bounds or slice check",
        .detail =
            "`@checkfree` promises that no bounds or slice check remains in the function. This "
            "compiler has no bounds-check elimination pass yet, so the promise holds only for "
            "functions with no index or slice operations. `mosaic check --bce-report` lists the "
            "checks that remain.",
        .accepted = R"(
@checkfree
fn constant() -> i32 {
    return 1;
}
)",
        .rejected = R"(
@checkfree
fn first(xs: slice<i32>) -> i32 {
    return xs[0];
}
)",
    },
    Explanation{
        .code = "E-TYPE-ATTR",
        .summary = "an attribute is unknown or is not valid on this item",
        .detail =
            "Attributes are item-specific. Functions accept `@inline`, `@noinline`, `@checkfree`, "
            "`@must_use`, `@deprecated`, `@export`, `@c_global`, `@c_variadic`, `@c_symbol`, "
            "`@bitfield` and `@used`. Structs accept `@repr`, `@derive` and `@state`; enums "
            "accept `@repr` and `@derive`. Struct fields and enum variants accept `@deprecated`. "
            "A typo is an error instead of being ignored.",
        .accepted = R"(
@inline
fn square(x: u32) -> u32 {
    return x * x;
}
)",
        .rejected = R"(
@must_ues
fn square(x: u32) -> u32 {
    return x * x;
}
)",
    },
    Explanation{
        .code = "E-FFI-FORMAT",
        .summary = "a C format conversion does not match the variadic argument type",
        .detail =
            "A call to a known C format function with a literal format string is checked against "
            "the trailing arguments after C default promotions. `%d` needs an int, `%f` a double, "
            "`%s` a `raw<c_char>`, and `%p` a pointer. Use the right conversion or cast the "
            "argument; a mismatch is undefined behavior in C.",
        .accepted = R"(
@c_variadic
pub unsafe fn printf(a0: raw<c_char>) -> c_int;

fn main() {
    unsafe {
        printf(c"%d %s", 1, c"ok");
    }
}
)",
        .rejected = R"(
@c_variadic
pub unsafe fn printf(a0: raw<c_char>) -> c_int;

fn main() {
    unsafe {
        printf(c"%d", 1.5);
    }
}
)",
    },
}};

const Explanation* find(std::string_view code) {
    for (const Explanation& explanation : explanations) {
        if (explanation.code == code) {
            return &explanation;
        }
    }
    return nullptr;
}

}

std::optional<std::string> explain_text(std::string_view code) {
    const Explanation* explanation = find(code);
    if (explanation == nullptr) {
        return std::nullopt;
    }

    std::string text;
    text.reserve(
        explanation->summary.size() + explanation->detail.size() + explanation->accepted.size() +
        explanation->rejected.size() + explanation->code.size() + 48
    );
    text.append(explanation->code).append(": ").append(explanation->summary).append("\n\n");
    text.append(explanation->detail).append("\n\n");
    text.append("Accepted:\n").append(explanation->accepted).append("\n");
    text.append("Rejected:\n").append(explanation->rejected);
    return text;
}

int explain_command(std::string_view code) {
    const std::optional<std::string> text = explain_text(code);
    if (!text) {
        std::cerr << "error: unknown diagnostic code '" << code << "'\n"
                  << "supported codes:\n";
        for (const Explanation& item : explanations) {
            std::cerr << "  " << item.code << '\n';
        }
        return exit_usage;
    }

    std::cout << *text;
    return exit_ok;
}

}
