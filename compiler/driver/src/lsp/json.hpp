#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::lsp {

class Json {
  public:
    enum class Kind : std::uint8_t {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    Json() = default;

    static Json null();

    static Json boolean(bool value);

    static Json number(double value);

    static Json integer(std::int64_t value);

    static Json string(std::string value);

    static Json array();

    static Json object();

    [[nodiscard]] Kind kind() const {
        return kind_;
    }

    [[nodiscard]] bool is_null() const {
        return kind_ == Kind::Null;
    }

    [[nodiscard]] bool is_bool() const {
        return kind_ == Kind::Bool;
    }

    [[nodiscard]] bool is_number() const {
        return kind_ == Kind::Number;
    }

    [[nodiscard]] bool is_string() const {
        return kind_ == Kind::String;
    }

    [[nodiscard]] bool is_array() const {
        return kind_ == Kind::Array;
    }

    [[nodiscard]] bool is_object() const {
        return kind_ == Kind::Object;
    }

    [[nodiscard]] bool as_bool(bool fallback = false) const;

    [[nodiscard]] double as_number(double fallback = 0.0) const;

    [[nodiscard]] std::int64_t as_integer(std::int64_t fallback = 0) const;

    [[nodiscard]] const std::string& as_string() const {
        return string_;
    }

    [[nodiscard]] const std::vector<Json>& elements() const {
        return elements_;
    }

    [[nodiscard]] const std::vector<std::string>& keys() const {
        return keys_;
    }

    [[nodiscard]] const std::vector<Json>& values() const {
        return values_;
    }

    [[nodiscard]] const Json* find(std::string_view key) const;

    Json& set(std::string key, Json value);

    Json& push(Json value);

  private:
    Kind kind_ = Kind::Null;
    bool boolean_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Json> elements_;
    std::vector<std::string> keys_;
    std::vector<Json> values_;
};

[[nodiscard]] std::expected<Json, std::string> parse_json(std::string_view text);

[[nodiscard]] std::string serialize_json(const Json& value);

}
