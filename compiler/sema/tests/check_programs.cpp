#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(CheckPrograms, Vec2WithImportedMath) {
    const Checked checked({
        Source{.path = "math.mos", .text = "module std.math;\npub fn sqrt(x: f32) -> f32;\n"},
        Source{.path = "geometry.mos", .text = R"(
module geometry;
import std.math;

pub struct Vec2 {
    x: f32;
    y: f32;

    pub fn length(&self) -> f32 {
        return math.sqrt(x * x + y * y);
    }

    pub fn scale(&mut self, factor: f32) {
        x *= factor;
        y *= factor;
    }
}
)"},
    });

    expect_ok(checked);
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(CheckPrograms, Vec2Misuse) {
    const Checked checked({
        Source{.path = "math.mos", .text = "module std.math;\npub fn sqrt(x: f32) -> f32;\n"},
        Source{.path = "geometry.mos", .text = R"(
module geometry;
import std.math;

pub struct Vec2 {
    x: f32;
    y: f32;

    pub fn length(&self) -> f32 {
        return math.sqrt(x * x + y);
    }

    pub fn scale(&self, factor: f32) {
        x *= factor;
    }
}
)"},
    });

    EXPECT_EQ(checked.codes(), errors({"E-TYPE-MUTABILITY"}));
}

TEST(CheckPrograms, Counter) {
    expect_ok(R"(
pub struct Counter {
    value: u64;

    pub fn get(&self) -> u64 { return value; }
    pub fn increment(&mut self) { value += 1; }
    pub fn take(self) -> u64 { return value; }
}

fn main() {
    var c = Counter { value: 0 };
    c.increment();
    c.increment();
    let n: u64 = c.get();
    let total = c.take();
}
)");
}

TEST(CheckPrograms, CounterWrongUse) {
    expect_errors(
        R"(
pub struct Counter {
    value: u64;
    pub fn get(&self) -> u64 { return value; }
    pub fn increment(&mut self) { value += 1; }
}

fn main() {
    let c = Counter { value: 0 };
    c.increment();
    let n: u32 = c.get();
}
)",
        {"E-TYPE-MUTABILITY", "E-TYPE-MISMATCH"}
    );
}

TEST(CheckPrograms, ShapeArea) {
    expect_ok(R"(
enum Shape { Circle(f32), Rect { w: f32, h: f32 } }

fn area(s: &Shape) -> f32 {
    return match s {
        Shape.Circle(r) => 3.14159 * *r * *r,
        Shape.Rect { w, h } => *w * *h,
    };
}

fn main() {
    let c = Shape.Circle(2.0);
    let r = Shape.Rect { w: 2.0, h: 3.0 };
    let total = area(&c) + area(&r);
}
)");
}

TEST(CheckPrograms, ShapeAreaMissingArm) {
    const Checked checked(R"(
enum Shape { Circle(f32), Rect { w: f32, h: f32 } }

fn area(s: &Shape) -> f32 {
    return match s {
        Shape.Circle(r) => 3.14159 * *r * *r,
    };
}
)");

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NONEXHAUSTIVE"}));
    EXPECT_NE(checked.messages()[0].find("`Rect`"), std::string::npos);
}

TEST(CheckPrograms, ClampGenerics) {
    expect_ok(R"(
fn clamp<T: Ordered>(value: T, low: T, high: T) -> T {
    if value < low { return low; }
    if value > high { return high; }
    return value;
}

fn main() {
    let a = clamp(15, 0, 10);
    let b: u8 = clamp(300u16, 0, 255) as u8;
    let c = clamp(0.5, 0.0, 1.0);
}
)");
}

TEST(CheckPrograms, ResultAndTry) {
    expect_ok(R"(
enum ReadError { NotFound, AccessDenied, InvalidEncoding }
fn read(path: string_view) -> Result<string, ReadError>;

fn main() -> Result<void, ReadError> {
    let content = try read("notes.txt");
    return Ok();
}
)");
}

TEST(CheckPrograms, ResultAndTryWithWrongError) {
    expect_errors(
        R"(
enum ReadError { NotFound }
enum WriteError { Full }
fn read(path: string_view) -> Result<string, ReadError>;

fn main() -> Result<void, WriteError> {
    let content = try read("notes.txt");
    return Ok();
}
)",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(CheckPrograms, OptionHead) {
    expect_ok(R"(
fn head<T>(data: slice<T>) -> Option<&T> {
    if data.length == 0 { return None; }
    return Some(&data[0]);
}
)");
}

TEST(CheckPrograms, DrawableInterface) {
    expect_ok(R"(
struct Canvas { circles: u32; fn circle(&mut self, radius: f32) { circles += 1; } }

interface Drawable {
    fn draw(&self, canvas: &mut Canvas);
}

struct Circle : Drawable {
    radius: f32;
    fn draw(&self, canvas: &mut Canvas) { canvas.circle(radius); }
}

fn render<T: Drawable>(item: &T, canvas: &mut Canvas) {
    item.draw(canvas);
}

fn main() {
    var canvas = Canvas { circles: 0 };
    let c = Circle { radius: 1.0 };
    render(&c, &mut canvas);
}
)");
}

TEST(CheckPrograms, SliceSum) {
    expect_ok(R"(
fn sum(values: slice<u32>) -> u32 {
    var total: u32 = 0;
    var i: usize = 0;
    while i < values.length {
        total += values[i];
        i += 1;
    }
    return total;
}

fn main() {
    let data = [1, 2, 3, 4];
    let s = sum(data[1:3]);
    for x in data { let y = x + 1; }
}
)");
}

TEST(CheckPrograms, RawPointers) {
    expect_ok(R"(
fn peek(p: raw<u8>) -> u8 {
    unsafe { return *p; }
}

unsafe fn poke(p: raw<u8>, v: u8) {
    *p = v;
}

fn main() {
    var x: u8 = 1;
    let p = &raw mut x;
}
)");
}

TEST(CheckPrograms, GenericContainer) {
    expect_ok(R"(
struct Stack<T> {
    items: slice<T>;
    top: usize;

    fn depth(&self) -> usize { return top; }
    fn peek(&self) -> Option<&T> {
        if top == 0 { return None; }
        return Some(&items[top - 1]);
    }
}

fn main() {
    let data = [1u8, 2, 3];
    let s = Stack { items: data[:], top: 3 };
    let d = s.depth();
    let p = s.peek();
}
)");
}

TEST(CheckPrograms, ErrorsDoNotCascade) {
    const Checked checked(R"(
fn main() {
    let a = missing + 1;
}
)");

    EXPECT_EQ(checked.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
}

TEST(CheckPrograms, CVariadicCalls) {
    expect_ok(R"(
@c_variadic
pub unsafe fn trace(value: c_int);

fn main() {
    unsafe {
        trace(1);
        trace(1, 2, 3);
    }
}
)");
}

TEST(CheckPrograms, CVariadicRequiresUnsafe) {
    expect_errors(
        R"(
@c_variadic
pub unsafe fn trace(value: c_int);

fn main() {
    trace(1, 2);
}
)",
        {"E-TYPE-UNSAFE"}
    );
}

TEST(CheckPrograms, CVariadicRejectsAggregates) {
    expect_errors(
        R"(
struct Point { x: i32; y: i32; }

@c_variadic
pub unsafe fn trace(value: c_int);

fn main() {
    unsafe {
        trace(1, Point { x: 1, y: 2 });
    }
}
)",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(CheckPrograms, CVariadicNeedsFixedArguments) {
    expect_errors(
        R"(
@c_variadic
pub unsafe fn trace(value: c_int);

fn main() {
    unsafe {
        trace();
    }
}
)",
        {"E-TYPE-ARITY"}
    );
}

TEST(CheckPrograms, CStringLiterals) {
    expect_ok(R"(
fn takes(value: raw<c_char>) {}

fn pointer_value() -> raw<c_char> {
    return c"mosaic";
}

fn main() {
    takes(c"mosaic");
    let pointer: raw<c_char> = c"mosaic";
    let present = pointer != null;
    let length = c"mosaic".len();
    let returned = pointer_value() != null;
}
)");
}

TEST(CheckPrograms, CVariadicFormatStrings) {
    expect_ok(R"(
@c_variadic
pub unsafe fn printf(a0: raw<c_char>) -> c_int;

fn main() {
    unsafe {
        printf(c"%d %f %s %p %zu", 1, 1.5, c"x", null, 2usize);
        printf(c"%%");
        printf(c"%*d", 4, 7);
    }
}
)");
}

TEST(CheckPrograms, CVariadicFormatMismatch) {
    expect_errors(
        R"(
@c_variadic
pub unsafe fn printf(a0: raw<c_char>) -> c_int;

fn main() {
    unsafe {
        printf(c"%d %s", 1.5, 2);
    }
}
)",
        {"E-FFI-FORMAT", "E-FFI-FORMAT"}
    );
}

TEST(CheckPrograms, CVariadicFormatNeedsMoreArguments) {
    expect_errors(
        R"(
@c_variadic
pub unsafe fn printf(a0: raw<c_char>) -> c_int;

fn main() {
    unsafe {
        printf(c"%d %d", 1);
    }
}
)",
        {"E-FFI-FORMAT"}
    );
}

}
