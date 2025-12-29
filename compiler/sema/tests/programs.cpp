#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "resolve_fixture.hpp"

namespace mosaic::sema {

namespace {

Source file(std::string path, std::string text) {
    return Source{.path = std::move(path), .text = std::move(text)};
}

void expect_clean(const Workspace& workspace) {
    EXPECT_EQ(workspace.parse_errors, 0U);

    for (const std::string& message : workspace.messages()) {
        ADD_FAILURE() << message;
    }
}

}

TEST(Programs, Vec2WithImportedMath) {
    const Workspace workspace({
        file("math.mos", "module std.math;\npub fn sqrt(x: f32) -> f32;\n"),
        file("geometry.mos", R"(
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
)"),
    });

    expect_clean(workspace);
    EXPECT_EQ(workspace.member("sqrt", 0, 1), "function sqrt");
    EXPECT_EQ(workspace.expr("x", 0, 1), "field");
    EXPECT_EQ(workspace.expr("factor", 0, 1), "local");
}

TEST(Programs, Counter) {
    const Workspace workspace(R"(
pub struct Counter {
    value: u64;

    pub fn get(&self) -> u64 { return value; }
    pub fn increment(&mut self) { value += 1; }
    pub fn take(self) -> u64 { return value; }
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.expr("value", 2), "field");
}

TEST(Programs, Bindings) {
    const Workspace workspace(R"(
const LIMIT: usize = 256;

fn bindings() {
    let count: i32 = 5;
    var total: i32 = 0;
    var inferred = 12;
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.unit().locals_of(workspace.top_item(1)).size(), 3U);
}

TEST(Programs, InterfaceAndConformingStruct) {
    const Workspace workspace(R"(
struct Canvas { pub fn circle(&mut self, radius: f32) {} }

interface Drawable {
    fn draw(&self, canvas: &mut Canvas);
}

struct Circle : Drawable {
    radius: f32;
    fn draw(&self, canvas: &mut Canvas) { canvas.circle(radius); }
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.type("Drawable", 0), "interface Drawable");
    EXPECT_EQ(workspace.type("Canvas", 1), "struct Canvas");
    EXPECT_EQ(workspace.expr("radius"), "field");
}

TEST(Programs, InterfaceDefaultMethodsDoNotFlagMissingMembers) {
    const Workspace workspace(R"(
interface Named { fn name(&self) -> string_view; fn shout(&self) -> string_view { return self.name(); } }
struct Dog : Named { fn name(&self) -> string_view { return "dog"; } }
fn f(d: Dog) { Dog.shout(d); }
)");

    expect_clean(workspace);
}

TEST(Programs, GenericClamp) {
    const Workspace workspace(R"(
fn clamp<T: Ordered>(value: T, low: T, high: T) -> T {
    if value < low { return low; }
    if value > high { return high; }
    return value;
}
)");

    expect_clean(workspace);
}

TEST(Programs, ShapeArea) {
    const Workspace workspace(R"(
enum Shape { Circle(f32), Rect { w: f32, h: f32 } }

fn area(s: &Shape) -> f32 {
    return match s {
        Shape.Circle(r) => 3.14159 * r * r,
        Shape.Rect { w, h } => w * h,
    };
}
)");

    expect_clean(workspace);
}

TEST(Programs, ResultAndTry) {
    const Workspace workspace(R"(
enum ReadError { NotFound, AccessDenied, InvalidEncoding }
fn read(path: string_view) -> Result<string, ReadError>;

fn main() -> Result<void, ReadError> {
    let content = try read("notes.txt");
    return Ok();
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.expr("read"), "function read");
}

TEST(Programs, ExtendAndFromConversion) {
    const Workspace workspace(R"(
struct Vec2 { x: f32; y: f32; }
enum IoError { Closed }
enum AppError { Io(IoError) }

extend Vec2 {
    fn normalized(&self) -> Vec2 { return Vec2 { x: x, y: y }; }
}

extend AppError : From<IoError> {
    static fn from(e: IoError) -> AppError { return AppError.Io(e); }
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.member("Io"), "enum variant Io");
    EXPECT_EQ(workspace.type("From"), "builtin From");
}

TEST(Programs, AttributesAndDistinctTypes) {
    const Workspace workspace(R"(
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

    expect_clean(workspace);
    EXPECT_EQ(workspace.type("Meters", 0), "type alias Meters");
}

TEST(Programs, BlockArgumentsAndSlices) {
    const Workspace workspace(R"(
fn fold(xs: slice<i32>, init: i32) -> i32;

fn blocks(xs: slice<i32>, n: usize) -> i32 {
    let positive = xs.filter() { it > 0 };
    let total = fold(xs, 0) { acc, x => acc + x };
    let head = xs[:3];
    let tail = xs[3:];
    let mid = xs[1:n - 1];
    return total;
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.expr("it"), "local");
    EXPECT_EQ(workspace.expr("acc"), "local");
}

TEST(Programs, CleanupStatements) {
    const Workspace workspace(R"(
struct IoError {}
struct File {
    pub static fn open(path: c_string_view) -> Result<File, IoError>;
    pub fn close(&mut self) {}
}
fn log(message: string_view) {}

fn open_all(path: c_string_view) -> Result<File, IoError> {
    var f = try File.open(path);
    errdefer f.close();
    defer { log("done"); }
    return Ok(move(f));
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.member("open"), "method open");
    EXPECT_EQ(workspace.member("close"), "unresolved");
}

TEST(Programs, CheckedSqliteWrapper) {
    const Workspace workspace(R"(
module sqlite_safe;
import c "vendor/sqlite/sqlite3.h" as sqlite;

pub enum DbError { OpenFailed(i32), Busy, Other(i32) }

pub struct Database {
    handle: raw<sqlite.sqlite3>;

    pub static fn open(path: c_string_view) -> Result<Database, DbError> {
        var h: raw<sqlite.sqlite3> = null;
        let rc = unsafe { sqlite.sqlite3_open(path.as_ptr(), &raw mut h) };
        if rc != sqlite.SQLITE_OK {
            if h != null { unsafe { let _ = sqlite.sqlite3_close(h); } }
            return Err(DbError.OpenFailed(rc));
        }
        return Ok(Database { handle: h });
    }

    pub fn close(&mut self) -> Result<void, DbError> {
        if self.handle == null { return Ok(); }
        let rc = unsafe { sqlite.sqlite3_close(self.handle) };
        if rc == sqlite.SQLITE_BUSY { return Err(DbError.Busy); }
        if rc != sqlite.SQLITE_OK { return Err(DbError.Other(rc)); }
        self.handle = null;
        return Ok();
    }

    pub fn drop(&mut self) {
        if self.handle != null {
            unsafe { let _ = sqlite.sqlite3_close_v2(self.handle); }
            self.handle = null;
        }
    }
}
)");

    expect_clean(workspace);
    EXPECT_EQ(workspace.member("sqlite3_open"), "cmember sqlite3_open");
    EXPECT_EQ(workspace.member("OpenFailed"), "enum variant OpenFailed");
}

}
