#pragma once

#include <string>
#include <vector>

namespace mosaic::fuzz {

class Emitter {
  public:
    void line(const std::string& text) {
        lines_.push_back(std::string(depth_ * 4, ' ') + text);
    }

    void open(const std::string& text) {
        line(text);
        ++depth_;
    }

    void close(const std::string& text = "}") {
        --depth_;
        line(text);
    }

    void reopen(const std::string& text) {
        --depth_;
        line(text);
        ++depth_;
    }

    void blank() {
        lines_.emplace_back();
    }

    [[nodiscard]] const std::vector<std::string>& lines() const {
        return lines_;
    }

  private:
    std::vector<std::string> lines_;
    std::size_t depth_ = 0;
};

}
