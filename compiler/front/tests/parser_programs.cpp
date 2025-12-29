#include <gtest/gtest.h>

#include <string>

#include "parse_fixture.hpp"

namespace mosaic::front {

namespace {

std::string parse_clean(const std::string& source) {
    const Parsed parsed = parse_source(source);
    EXPECT_TRUE(parsed.ok()) << (parsed.codes().empty() ? "" : parsed.codes().front());
    return parsed.dump_all();
}

}

TEST(ParserPrograms, Vec2) {
    const std::string dumped = parse_clean(R"(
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
)");

    EXPECT_EQ(
        dumped,
        "(module geometry)\n"
        "(import std.math)\n"
        "(struct pub Vec2\n"
        "  (field x:f32)\n"
        "  (field y:f32)\n"
        "  (fn pub length (&self) -> f32"
        " (block (return (mcall math sqrt (+ (* x x) (* y y))))))\n"
        "  (fn pub scale (&mut self factor:f32) (block (*= x factor) (*= y factor))))\n"
    );
}

TEST(ParserPrograms, Counter) {
    const std::string dumped = parse_clean(R"(
pub struct Counter {
    value: u64;

    pub fn get(&self) -> u64 { return value; }
    pub fn increment(&mut self) { value += 1; }
    pub fn take(self) -> u64 { return value; }
}
)");

    EXPECT_EQ(
        dumped,
        "(struct pub Counter\n"
        "  (field value:u64)\n"
        "  (fn pub get (&self) -> u64 (block (return value)))\n"
        "  (fn pub increment (&mut self) (block (+= value 1)))\n"
        "  (fn pub take (self) -> u64 (block (return value))))\n"
    );
}

TEST(ParserPrograms, Bindings) {
    const std::string dumped = parse_clean(R"(
const LIMIT: usize = 256; // compile-time constant

fn bindings() {
    let count: i32 = 5;      // immutable binding
    var total: i32 = 0;     // mutable binding
    var inferred = 12;      // local type inference
}
)");

    EXPECT_EQ(
        dumped,
        "(const LIMIT usize 256)\n"
        "(fn bindings () (block (let count i32 5) (var total i32 0) (var inferred - 12)))\n"
    );
}

TEST(ParserPrograms, InterfaceAndConformingStruct) {
    const std::string dumped = parse_clean(R"(
interface Drawable {
    fn draw(&self, canvas: &mut Canvas);
}

struct Circle : Drawable {
    radius: f32;
    fn draw(&self, canvas: &mut Canvas) { canvas.circle(radius); }
}
)");

    EXPECT_EQ(
        dumped,
        "(interface Drawable\n"
        "  (fn draw (&self canvas:(&mut Canvas))))\n"
        "(struct Circle : Drawable\n"
        "  (field radius:f32)\n"
        "  (fn draw (&self canvas:(&mut Canvas)) (block (mcall canvas circle radius))))\n"
    );
}

TEST(ParserPrograms, GenericClamp) {
    const std::string dumped = parse_clean(R"(
fn clamp<T: Ordered>(value: T, low: T, high: T) -> T {
    if value < low { return low; }
    if value > high { return high; }
    return value;
}
)");

    EXPECT_EQ(
        dumped,
        "(fn clamp<T:Ordered> (value:T low:T high:T) -> T"
        " (block (if (< value low) (block (return low)))"
        " (if (> value high) (block (return high))) (return value)))\n"
    );
}

TEST(ParserPrograms, ShapeArea) {
    const std::string dumped = parse_clean(R"(
enum Shape { Circle(f32), Rect { w: f32, h: f32 } }

fn area(s: &Shape) -> f32 {
    return match s {
        Shape.Circle(r) => 3.14159 * r * r,
        Shape.Rect { w, h } => w * h,
    };
}
)");

    EXPECT_EQ(
        dumped,
        "(enum Shape (Circle f32) (Rect w:f32 h:f32))\n"
        "(fn area (s:(& Shape)) -> f32 (block (return (match s"
        " (arm (Shape.Circle r) (* (* 3.14159 r) r))"
        " (arm (struct Shape.Rect w h) (* w h))))))\n"
    );
}

TEST(ParserPrograms, ResultAndTry) {
    const std::string dumped = parse_clean(R"(
enum ReadError { NotFound, AccessDenied, InvalidEncoding }
fn read(path: string_view) -> Result<string, ReadError>;

fn main() -> Result<void, ReadError> {
    let content = try read("notes.txt");
    return Ok();
}
)");

    EXPECT_EQ(
        dumped,
        "(enum ReadError NotFound AccessDenied InvalidEncoding)\n"
        "(fn read (path:string_view) -> Result<string,ReadError>)\n"
        "(fn main () -> Result<void,ReadError>"
        " (block (let content - (try (call read \"notes.txt\"))) (return (call Ok))))\n"
    );
}

TEST(ParserPrograms, ExtendAndFromConversion) {
    const std::string dumped = parse_clean(R"(
extend Vec2 {
    fn normalized(&self) -> Vec2 { /* ... */ }
}

extend AppError : From<IoError> {
    static fn from(e: IoError) -> AppError { return AppError.Io(e); }
}
)");

    EXPECT_EQ(
        dumped,
        "(extend Vec2\n"
        "  (fn normalized (&self) -> Vec2 (block)))\n"
        "(extend AppError : From<IoError>\n"
        "  (fn static from (e:IoError) -> AppError (block (return (mcall AppError Io e)))))\n"
    );
}

TEST(ParserPrograms, AttributesAndDistinctTypes) {
    const std::string dumped = parse_clean(R"(
@repr(C)
pub struct Header { magic: u32; len: u32; }

@inline @must_use
fn id(x: u32) -> u32 { return x; }

@checkfree
const fn sum(xs: slice<i32>) -> i32 {
    var total = 0;
    for x in xs { total += x; }
    return total;
}

distinct type Meters = f64;
test "meters" { let m: Meters = 1.0 as Meters; }
)");

    EXPECT_NE(dumped.find("(struct @repr(C) pub Header"), std::string::npos);
    EXPECT_NE(dumped.find("(fn @inline @must_use id"), std::string::npos);
    EXPECT_NE(dumped.find("(fn @checkfree const sum"), std::string::npos);
    EXPECT_NE(dumped.find("(distinct Meters f64)"), std::string::npos);
    EXPECT_NE(dumped.find("(test \"meters\""), std::string::npos);
}

TEST(ParserPrograms, BlockArgumentsAndSlices) {
    const std::string dumped = parse_clean(R"(
fn blocks(xs: slice<i32>) -> i32 {
    let positive = xs.filter() { it > 0 };
    let total = fold(xs, 0) { acc, x => acc + x };
    let head = xs[:3];
    let tail = xs[3:];
    let mid = xs[1:n - 1];
    return total;
}
)");

    EXPECT_NE(
        dumped.find("(let positive - (mcall xs filter (closure () (block (> it 0)))))"),
        std::string::npos
    );
    EXPECT_NE(
        dumped.find("(let total - (call fold xs 0 (closure (acc x) (block (+ acc x)))))"),
        std::string::npos
    );
    EXPECT_NE(dumped.find("(let head - (slice xs - 3))"), std::string::npos);
    EXPECT_NE(dumped.find("(let mid - (slice xs 1 (- n 1)))"), std::string::npos);
}

TEST(ParserPrograms, CleanupStatements) {
    const std::string dumped = parse_clean(R"(
fn open_all(path: c_string_view) -> Result<File, IoError> {
    var f = try File.open(path);
    errdefer f.close();
    defer { log("done"); }
    return Ok(move(f));
}
)");

    EXPECT_NE(dumped.find("(var f - (try (mcall File open path)))"), std::string::npos);
    EXPECT_NE(dumped.find("(errdefer (mcall f close))"), std::string::npos);
    EXPECT_NE(dumped.find("(defer (block (call log \"done\")))"), std::string::npos);
    EXPECT_NE(dumped.find("(return (call Ok (call move f)))"), std::string::npos);
}

TEST(ParserPrograms, CheckedSqliteWrapper) {
    const std::string dumped = parse_clean(R"(
module sqlite_safe;
import c "vendor/sqlite/sqlite3.h" as sqlite;

pub enum DbError { OpenFailed(i32), Busy, Other(i32) }

pub struct Database {
    handle: raw<sqlite.sqlite3>;

    pub static fn open(path: c_string_view) -> Result<Database, DbError> {
        var h: raw<sqlite.sqlite3> = null;
        let rc = unsafe { sqlite.sqlite3_open(path.as_ptr(), &raw mut h) };
        if rc != sqlite.SQLITE_OK {
            // Contract: a non-null handle may be returned on failure and must be closed.
            if h != null { unsafe { let _ = sqlite.sqlite3_close(h); } }
            return Err(DbError.OpenFailed(rc));
        }
        return Ok(Database { handle: h });
    }

    // Explicit, fallible close: the handle stays open (and owned) on SQLITE_BUSY.
    pub fn close(&mut self) -> Result<void, DbError> {
        if self.handle == null { return Ok(); }
        let rc = unsafe { sqlite.sqlite3_close(self.handle) };
        if rc == sqlite.SQLITE_BUSY { return Err(DbError.Busy); }
        if rc != sqlite.SQLITE_OK { return Err(DbError.Other(rc)); }
        self.handle = null;                // postcondition: closed, only on success
        return Ok();
    }

    // Opt-in implicit cleanup must not fail (D06): use the "zombie" close.
    pub fn drop(&mut self) {
        if self.handle != null {
            unsafe { let _ = sqlite.sqlite3_close_v2(self.handle); }
            self.handle = null;
        }
    }
}
)");

    EXPECT_NE(dumped.find("(import c \"vendor/sqlite/sqlite3.h\" as sqlite)"), std::string::npos);
    EXPECT_NE(
        dumped.find("(enum pub DbError (OpenFailed i32) Busy (Other i32))"),
        std::string::npos
    );
    EXPECT_NE(dumped.find("(field handle:(raw sqlite.sqlite3))"), std::string::npos);
    EXPECT_NE(dumped.find("(fn pub static open (path:c_string_view)"), std::string::npos);
    EXPECT_NE(dumped.find("(refrawmut h)"), std::string::npos);
    EXPECT_NE(dumped.find("(fn pub close (&mut self)"), std::string::npos);
    EXPECT_NE(dumped.find("(fn pub drop (&mut self)"), std::string::npos);
    EXPECT_NE(dumped.find("(= (. self handle) null)"), std::string::npos);
}

}
