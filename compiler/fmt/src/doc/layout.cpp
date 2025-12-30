#include "doc/layout.hpp"

#include <cstdint>
#include <vector>

namespace mosaic::fmt {

namespace {

enum class Mode : std::uint8_t {
    Flat,
    Break,
};

struct Frame {
    DocId doc;
    std::uint32_t indent = 0;
    Mode mode = Mode::Break;
};

class Renderer {
  public:
    explicit Renderer(const DocArena& arena) :
        arena_(arena), group_modes_(arena.size(), Mode::Flat) {
        output_.reserve(arena.size() * 2);
    }

    std::string run(DocId root) {
        stack_.push_back(Frame{.doc = root});

        while (!stack_.empty()) {
            const Frame frame = stack_.back();
            stack_.pop_back();
            step(frame);
        }

        flush_suffixes(0);
        trim_trailing_spaces();
        return std::move(output_);
    }

  private:
    void step(const Frame& frame) {
        const DocNode& node = arena_.node(frame.doc);

        switch (node.kind) {
        case DocKind::Nil:
        case DocKind::BreakParent:
            return;
        case DocKind::Source:
        case DocKind::Literal:
            write(node);
            return;
        case DocKind::Concat: {
            const auto parts = arena_.children(node);
            for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
                stack_.push_back(Frame{.doc = *it, .indent = frame.indent, .mode = frame.mode});
            }
            return;
        }
        case DocKind::Indent:
            stack_.push_back(
                Frame{
                    .doc = DocId{node.a},
                    .indent = frame.indent + indent_width,
                    .mode = frame.mode,
                }
            );
            return;
        case DocKind::Group:
            step_group(frame, node);
            return;
        case DocKind::Line:
            if (frame.mode == Mode::Flat) {
                put(' ');
                return;
            }
            newline(frame.indent);
            return;
        case DocKind::SoftLine:
            if (frame.mode == Mode::Break) {
                newline(frame.indent);
            }
            return;
        case DocKind::HardLine:
            newline(frame.indent);
            return;
        case DocKind::LineStart:
            if (line_has_text_) {
                newline(frame.indent);
            }
            return;
        case DocKind::IfBreak:
            stack_.push_back(
                Frame{
                    .doc = DocId{choose_broken(frame, node) ? node.a : node.b},
                    .indent = frame.indent,
                    .mode = frame.mode,
                }
            );
            return;
        case DocKind::LineSuffix:
            suffixes_.push_back(DocId{node.a});
            return;
        case DocKind::SoftSpace:
            if (needs_space()) {
                put(' ');
            }
            return;
        }
    }

    bool choose_broken(const Frame& frame, const DocNode& node) const {
        if (node.ref != 0) {
            return group_modes_[node.ref] == Mode::Break;
        }
        return frame.mode == Mode::Break;
    }

    void step_group(const Frame& frame, const DocNode& node) {
        if (frame.mode == Mode::Flat) {
            group_modes_[frame.doc.value] = Mode::Flat;
            stack_.push_back(
                Frame{.doc = DocId{node.a}, .indent = frame.indent, .mode = Mode::Flat}
            );
            return;
        }

        const bool flat = !node.forced && fits(node);
        group_modes_[frame.doc.value] = flat ? Mode::Flat : Mode::Break;
        stack_.push_back(
            Frame{
                .doc = DocId{node.a},
                .indent = frame.indent,
                .mode = flat ? Mode::Flat : Mode::Break,
            }
        );
    }

    bool fits(const DocNode& group) {
        std::int64_t remaining = static_cast<std::int64_t>(line_width) - column_;
        remaining -= group.width;
        if (remaining < 0) {
            return false;
        }

        for (std::size_t i = stack_.size(); i > 0; --i) {
            const Frame& rest = stack_[i - 1];
            if (!scan_rest(rest, remaining)) {
                return false;
            }
            if (remaining < 0) {
                return false;
            }
            if (ended_) {
                return true;
            }
        }
        return true;
    }

    bool scan_rest(const Frame& start, std::int64_t& remaining) {
        ended_ = false;
        probe_.clear();
        probe_.push_back(start);

        while (!probe_.empty()) {
            const Frame frame = probe_.back();
            probe_.pop_back();

            const DocNode& node = arena_.node(frame.doc);
            switch (node.kind) {
            case DocKind::Nil:
            case DocKind::BreakParent:
            case DocKind::LineSuffix:
                break;
            case DocKind::SoftSpace:
                remaining -= 1;
                break;
            case DocKind::Source:
            case DocKind::Literal:
                remaining -= node.width;
                if (node.multiline) {
                    ended_ = true;
                    return true;
                }
                break;
            case DocKind::Concat: {
                const auto parts = arena_.children(node);
                for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
                    probe_.push_back(Frame{.doc = *it, .indent = 0, .mode = frame.mode});
                }
                break;
            }
            case DocKind::Indent:
            case DocKind::Group:
                probe_.push_back(Frame{.doc = DocId{node.a}, .indent = 0, .mode = frame.mode});
                break;
            case DocKind::Line:
                if (frame.mode == Mode::Break) {
                    ended_ = true;
                    return true;
                }
                remaining -= 1;
                break;
            case DocKind::SoftLine:
                if (frame.mode == Mode::Break) {
                    ended_ = true;
                    return true;
                }
                break;
            case DocKind::HardLine:
            case DocKind::LineStart:
                ended_ = true;
                return true;
            case DocKind::IfBreak:
                probe_.push_back(
                    Frame{
                        .doc = DocId{choose_broken(frame, node) ? node.a : node.b},
                        .indent = 0,
                        .mode = frame.mode,
                    }
                );
                break;
            }

            if (remaining < 0) {
                return false;
            }
        }
        return true;
    }

    void write(const DocNode& node) {
        const std::string_view text = arena_.text(node);
        output_.append(text);
        line_has_text_ = true;

        if (node.multiline) {
            column_ = node.width;
            return;
        }
        column_ += node.width;
    }

    bool needs_space() const {
        if (!line_has_text_ || output_.empty()) {
            return false;
        }

        const char last = output_.back();
        return last != ' ' && last != '(' && last != '[' && last != '{' && last != '\n';
    }

    void put(char c) {
        output_.push_back(c);
        line_has_text_ = true;
        column_ += 1;
    }

    void flush_suffixes(std::uint32_t indent) {
        bool after_line_comment = false;
        for (const DocId suffix : suffixes_) {
            const DocNode& node = arena_.node(suffix);
            const std::string_view text = arena_.text(node);

            const bool joins =
                after_line_comment && !node.multiline && text.find('\n') == text.npos;
            if (after_line_comment && !joins) {
                output_.push_back('\n');
                output_.append(indent, ' ');
                output_.append(text.substr(1));
            } else {
                output_.append(text);
            }
            after_line_comment = after_line_comment || text.starts_with(" //");
        }
        suffixes_.clear();
    }

    void trim_trailing_spaces() {
        while (!output_.empty() && output_.back() == ' ') {
            output_.pop_back();
        }
    }

    void newline(std::uint32_t indent) {
        flush_suffixes(indent);
        trim_trailing_spaces();
        output_.push_back('\n');
        output_.append(indent, ' ');
        column_ = indent;
        line_has_text_ = false;
    }

    const DocArena& arena_;
    std::vector<Mode> group_modes_;
    std::string output_;
    std::vector<Frame> stack_;
    std::vector<Frame> probe_;
    std::vector<DocId> suffixes_;
    std::uint32_t column_ = 0;
    bool line_has_text_ = false;
    bool ended_ = false;
};

}

std::string layout(const DocArena& arena, DocId root) {
    Renderer renderer(arena);
    return renderer.run(root);
}

}
