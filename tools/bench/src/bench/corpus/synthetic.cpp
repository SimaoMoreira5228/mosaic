#include "bench/corpus/synthetic.hpp"

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bench/corpus/source.hpp"

namespace mosaic::bench {

namespace {

struct Replacement {
    std::string_view key;
    std::string value;
};

std::string fill(std::string_view pattern, const std::vector<Replacement>& replacements) {
    std::string result;
    result.reserve(pattern.size() + 64);

    std::size_t at = 0;
    while (at < pattern.size()) {
        if (pattern[at] != '$') {
            result.push_back(pattern[at]);
            ++at;
            continue;
        }

        bool matched = false;
        for (const Replacement& replacement : replacements) {
            if (pattern.substr(at + 1, replacement.key.size()) != replacement.key) {
                continue;
            }

            result += replacement.value;
            at += 1 + replacement.key.size();
            matched = true;
            break;
        }

        if (!matched) {
            result.push_back(pattern[at]);
            ++at;
        }
    }
    return result;
}

struct FieldKind {
    std::string_view type;
    std::string_view zero;
};

constexpr std::array<FieldKind, 4> field_kinds{{
    {.type = "i32", .zero = "0"},
    {.type = "u64", .zero = "0"},
    {.type = "f32", .zero = "0.0"},
    {.type = "bool", .zero = "false"},
}};

class ModuleWriter {
  public:
    ModuleWriter(Prng& prng, std::size_t index) : prng_(prng) {
        append("module synth" + std::to_string(index) + ";\n\n");
    }

    [[nodiscard]] std::size_t lines() const {
        return lines_;
    }

    [[nodiscard]] std::string take() {
        return std::move(text_);
    }

    void add_item() {
        const std::uint32_t roll = prng_.below(11);
        const std::string k = std::to_string(next_id_++);

        if (roll < 3) {
            add_struct(k);
        } else if (roll < 5) {
            add_enum(k);
        } else if (roll < 6) {
            add_generic(k);
        } else if (roll < 8) {
            add_loops(k);
        } else {
            add_chains(k);
        }
        append("\n");
    }

  private:
    void append(const std::string& chunk) {
        text_ += chunk;
        lines_ += count_lines(chunk);
    }

    std::string call_chain(std::string_view argument) {
        std::string expression(argument);
        const std::uint32_t depth = prng_.between(1, 4);

        for (std::uint32_t i = 0; i < depth && !int_fns_.empty(); ++i) {
            const auto pick = prng_.below(static_cast<std::uint32_t>(int_fns_.size()));
            expression = std::format("{}({})", int_fns_[pick], expression);
        }
        return expression;
    }

    std::string arithmetic(std::uint32_t terms) {
        constexpr std::array<std::string_view, 3> names{"a", "b", "c"};
        constexpr std::array<std::string_view, 3> operators{" + ", " - ", " * "};

        std::string expression(names[prng_.below(3)]);
        for (std::uint32_t i = 0; i < terms; ++i) {
            expression += operators[prng_.below(3)];
            if (prng_.chance(30)) {
                expression += std::to_string(prng_.between(1, 97));
            } else {
                expression += names[prng_.below(3)];
            }
        }
        return expression;
    }

    void add_struct(const std::string& k) {
        const std::uint32_t extra = prng_.between(1, 4);
        std::string fields = "    a: i32;\n";
        std::string zeros = "a: 0";
        std::string copies = "a: a + by";
        std::string bumps = "        a += by;\n";

        for (std::uint32_t i = 0; i < extra; ++i) {
            const FieldKind kind = field_kinds[prng_.below(field_kinds.size())];
            const std::string name = "f" + std::to_string(i);
            fields += "    " + name + ": " + std::string(kind.type) + ";\n";
            zeros += ", " + name + ": " + std::string(kind.zero);
            copies += std::format(", {0}: {0}", name);
            if (kind.type == "u64") {
                bumps += "        " + name + " += 1;\n";
            }
        }

        const std::vector<Replacement> replacements{
            {.key = "k", .value = k},
            {.key = "fields", .value = fields},
            {.key = "zeros", .value = zeros},
            {.key = "copies", .value = copies},
            {.key = "bumps", .value = bumps},
            {.key = "step", .value = std::to_string(prng_.between(1, 9))},
        };

        append(fill(
            R"(// record $k
pub struct Rec$k {
$fields
    pub fn get_a(&self) -> i32 { return a; }

    pub fn bump(&mut self, by: i32) {
$bumps    }

    pub fn add(&self, by: i32) -> Rec$k {
        return Rec$k { $copies };
    }

    pub fn total(&self) -> i32 {
        if a > 100 { return a - $step; }
        return a + $step;
    }
}

fn make_rec$k() -> Rec$k { return Rec$k { $zeros }; }

fn use_rec$k(n: i32) -> i32 {
    var r = make_rec$k();
    r.bump(n);
    r.bump(2);
    let moved = r.add(1).add(2).add(3).add(n).add(5).add(8);
    return moved.total() + r.get_a();
}
)",
            replacements
        ));
        int_fns_.push_back("use_rec" + k);
    }

    void add_enum(const std::string& k) {
        const std::uint32_t variants = prng_.between(3, 6);
        std::string declared;
        std::string arms;

        for (std::uint32_t i = 0; i < variants; ++i) {
            const std::string name = "V" + std::to_string(i);
            const std::string path = std::format("Kind{}.{}", k, name);
            const std::string small = std::to_string(prng_.between(1, 9));

            if (i > 0) {
                declared += ", ";
            }

            if (i % 3 == 0) {
                declared += name;
                arms += "        " + path + " => " + std::to_string(i + 1) + ",\n";
            } else if (i % 3 == 1) {
                declared += name + "(i32)";
                arms += std::format("        {}(v) => *v + {},\n", path, small);
            } else {
                declared += name + " { x: i32, y: i32 }";
                arms += std::format("        {} {{ x, y }} => *x * *y - {},\n", path, small);
            }
        }

        const std::vector<Replacement> replacements{
            {.key = "k", .value = k},
            {.key = "declared", .value = declared},
            {.key = "arms", .value = arms},
        };

        append(fill(
            R"(enum Kind$k { $declared }

fn score_kind$k(e: &Kind$k) -> i32 {
    return match e {
$arms    };
}

fn build_kind$k(n: i32) -> Kind$k {
    if n < 0 { return Kind$k.V0; }
    if n == 0 { return Kind$k.V1(n); }
    return Kind$k.V2 { x: n, y: n + 1 };
}

fn use_kind$k(n: i32) -> i32 {
    let made = build_kind$k(n);
    let direct = Kind$k.V1(n);
    return score_kind$k(&made) + score_kind$k(&direct) + score_kind$k(&Kind$k.V0);
}
)",
            replacements
        ));
        int_fns_.push_back("use_kind" + k);
    }

    void add_generic(const std::string& k) {
        const std::vector<Replacement> replacements{{.key = "k", .value = k}};

        append(fill(
            R"(fn pick$k<T: Ordered>(a: T, b: T) -> T {
    if a < b { return a; }
    return b;
}

fn clamp$k<T: Ordered>(value: T, low: T, high: T) -> T {
    if value < low { return low; }
    if value > high { return high; }
    return value;
}

struct Holder$k<T: Copy> {
    value: T;
    second: T;

    fn first(&self) -> T { return value; }
    fn other(&self) -> T { return second; }
    fn swap(&self) -> Holder$k<T> { return Holder$k { value: second, second: value }; }
}

fn use_generic$k(n: i32) -> i32 {
    let a = pick$k(n, 4);
    let b = clamp$k<u8>(15, 0, 10);
    let c = clamp$k(0.5, 0.0, 1.0);
    let h = Holder$k { value: 1u16, second: 2u16 };
    let w = h.swap().swap().first();
    let bits = Holder$k { value: true, second: false };
    let inner = bits.other();
    return a + 1;
}
)",
            replacements
        ));
        int_fns_.push_back("use_generic" + k);
    }

    void add_loops(const std::string& k) {
        const std::vector<Replacement> replacements{
            {.key = "k", .value = k},
            {.key = "m", .value = std::to_string(prng_.between(2, 7))},
            {.key = "p", .value = std::to_string(prng_.between(2, 11))},
        };

        append(fill(
            R"(fn sum$k(n: i32) -> i32 {
    var total = 0;
    var i = 0;
    while i < n {
        if i % $m == 0 {
            total += i * 2;
        } else if i % $p == 0 {
            total -= i;
        } else {
            total += 1;
        }
        i += 1;
    }
    for j in 0..n {
        total += j;
    }
    return total;
}

fn search$k(limit: i32) -> i32 {
    var found = 0;
    loop {
        found += $m;
        if found > limit { break; }
    }
    return found;
}
)",
            replacements
        ));
        int_fns_.push_back("sum" + k);
        int_fns_.push_back("search" + k);
    }

    void add_chains(const std::string& k) {
        const std::vector<Replacement> replacements{
            {.key = "k", .value = k},
            {.key = "first", .value = arithmetic(prng_.between(6, 14))},
            {.key = "second", .value = arithmetic(prng_.between(4, 10))},
            {.key = "nested", .value = call_chain("t0")},
            {.key = "bound", .value = std::to_string(prng_.between(3, 90))},
        };

        append(fill(
            R"(fn mix$k(a: i32, b: i32, c: i32) -> i32 {
    let t0 = $first;
    let t1 = $second;
    let ok = t0 > $bound && b < 5 || c == 3 && t1 != 0 || a >= t1 && t0 <= $bound;
    if ok {
        return $nested;
    } else if t1 < 0 {
        return t1;
    }
    return t0 + t1;
}

fn drive$k(n: i32) -> i32 {
    return mix$k(n, n + 1, n + 2) + mix$k(1, 2, 3);
}
)",
            replacements
        ));
        int_fns_.push_back("drive" + k);
    }

    Prng& prng_;
    std::string text_;
    std::size_t lines_ = 0;
    std::uint32_t next_id_ = 0;
    std::vector<std::string> int_fns_;
};

}

std::string synthetic_module(Prng& prng, std::size_t index, std::size_t target_lines) {
    ModuleWriter writer(prng, index);

    while (writer.lines() < target_lines) {
        writer.add_item();
    }
    return writer.take();
}

}
