#include "flowforge/Json.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace flowforge {
namespace {

class Parser {
public:
    explicit Parser(const std::string& text) : text_(text) {}

    Json parse() {
        skip_ws();
        Json value = parse_value();
        skip_ws();
        if (pos_ != text_.size()) {
            throw std::runtime_error("Unexpected trailing JSON content");
        }
        return value;
    }

private:
    Json parse_value() {
        skip_ws();
        if (pos_ >= text_.size()) throw std::runtime_error("Unexpected end of JSON");
        const char c = text_[pos_];
        if (c == 'n') return parse_literal("null", Json());
        if (c == 't') return parse_literal("true", Json(true));
        if (c == 'f') return parse_literal("false", Json(false));
        if (c == '"') return Json(parse_string());
        if (c == '[') return Json(parse_array());
        if (c == '{') return Json(parse_object());
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return Json(parse_number());
        throw std::runtime_error("Invalid JSON value");
    }

    Json parse_literal(const std::string& literal, Json value) {
        if (text_.substr(pos_, literal.size()) != literal) {
            throw std::runtime_error("Invalid JSON literal");
        }
        pos_ += literal.size();
        return value;
    }

    std::string parse_string() {
        expect('"');
        std::string out;
        while (pos_ < text_.size()) {
            char c = text_[pos_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos_ >= text_.size()) throw std::runtime_error("Invalid JSON escape");
                char esc = text_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: throw std::runtime_error("Unsupported JSON escape");
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated JSON string");
    }

    double parse_number() {
        const auto start = pos_;
        if (text_[pos_] == '-') ++pos_;
        while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        }
        return std::stod(text_.substr(start, pos_ - start));
    }

    Json::Array parse_array() {
        expect('[');
        Json::Array values;
        skip_ws();
        if (peek(']')) return values;
        while (true) {
            values.push_back(parse_value());
            skip_ws();
            if (peek(']')) return values;
            expect(',');
        }
    }

    Json::Object parse_object() {
        expect('{');
        Json::Object values;
        skip_ws();
        if (peek('}')) return values;
        while (true) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            expect(':');
            values[key] = parse_value();
            skip_ws();
            if (peek('}')) return values;
            expect(',');
        }
    }

    void skip_ws() {
        while (pos_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[pos_]))) ++pos_;
    }

    void expect(char c) {
        skip_ws();
        if (pos_ >= text_.size() || text_[pos_] != c) throw std::runtime_error("Unexpected JSON token");
        ++pos_;
    }

    bool peek(char c) {
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    const std::string& text_;
    std::size_t pos_ = 0;
};

std::string escape(const std::string& value) {
    std::string out;
    for (char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

void dump_impl(const Json& value, std::ostringstream& out, int indent, int level) {
    const std::string pad(static_cast<std::size_t>(level * indent), ' ');
    const std::string child_pad(static_cast<std::size_t>((level + 1) * indent), ' ');
    switch (value.type()) {
        case Json::Type::Null: out << "null"; break;
        case Json::Type::Bool: out << (value.as_bool() ? "true" : "false"); break;
        case Json::Type::Number: {
            double n = value.as_number();
            if (std::fabs(n - std::round(n)) < 1e-9) out << static_cast<std::int64_t>(std::llround(n));
            else out << std::fixed << std::setprecision(3) << n;
            break;
        }
        case Json::Type::String: out << '"' << escape(value.as_string()) << '"'; break;
        case Json::Type::Array: {
            out << "[";
            const auto& arr = value.as_array();
            for (std::size_t i = 0; i < arr.size(); ++i) {
                out << (i == 0 ? "\n" : ",\n") << child_pad;
                dump_impl(arr[i], out, indent, level + 1);
            }
            if (!arr.empty()) out << "\n" << pad;
            out << "]";
            break;
        }
        case Json::Type::Object: {
            out << "{";
            const auto& obj = value.as_object();
            std::size_t i = 0;
            for (const auto& kv : obj) {
                out << (i++ == 0 ? "\n" : ",\n") << child_pad << '"' << escape(kv.first) << "\": ";
                dump_impl(kv.second, out, indent, level + 1);
            }
            if (!obj.empty()) out << "\n" << pad;
            out << "}";
            break;
        }
    }
}

const Json null_json;

} // namespace

Json::Json() : type_(Type::Null), bool_value_(false), number_value_(0.0) {}
Json::Json(std::nullptr_t) : Json() {}
Json::Json(bool value) : type_(Type::Bool), bool_value_(value), number_value_(0.0) {}
Json::Json(double value) : type_(Type::Number), bool_value_(false), number_value_(value) {}
Json::Json(int value) : Json(static_cast<double>(value)) {}
Json::Json(std::string value) : type_(Type::String), bool_value_(false), number_value_(0.0), string_value_(std::move(value)) {}
Json::Json(const char* value) : Json(std::string(value)) {}
Json::Json(Array value) : type_(Type::Array), bool_value_(false), number_value_(0.0), array_value_(std::move(value)) {}
Json::Json(Object value) : type_(Type::Object), bool_value_(false), number_value_(0.0), object_value_(std::move(value)) {}

Json::Type Json::type() const { return type_; }
bool Json::is_null() const { return type_ == Type::Null; }
bool Json::is_bool() const { return type_ == Type::Bool; }
bool Json::is_number() const { return type_ == Type::Number; }
bool Json::is_string() const { return type_ == Type::String; }
bool Json::is_array() const { return type_ == Type::Array; }
bool Json::is_object() const { return type_ == Type::Object; }
bool Json::as_bool(bool fallback) const { return is_bool() ? bool_value_ : fallback; }
double Json::as_number(double fallback) const { return is_number() ? number_value_ : fallback; }
std::int64_t Json::as_int(std::int64_t fallback) const { return is_number() ? static_cast<std::int64_t>(std::llround(number_value_)) : fallback; }
const std::string& Json::as_string() const { if (!is_string()) throw std::runtime_error("JSON value is not a string"); return string_value_; }
const Json::Array& Json::as_array() const { if (!is_array()) throw std::runtime_error("JSON value is not an array"); return array_value_; }
const Json::Object& Json::as_object() const { if (!is_object()) throw std::runtime_error("JSON value is not an object"); return object_value_; }
bool Json::contains(const std::string& key) const { return is_object() && object_value_.find(key) != object_value_.end(); }
const Json& Json::at(const std::string& key) const { auto it = object_value_.find(key); if (it == object_value_.end()) throw std::runtime_error("Missing JSON key: " + key); return it->second; }
const Json& Json::operator[](const std::string& key) const { return contains(key) ? at(key) : null_json; }
std::string Json::dump(int indent) const { std::ostringstream out; dump_impl(*this, out, indent, 0); return out.str(); }
Json Json::parse(const std::string& text) { return Parser(text).parse(); }
Json Json::parse_file(const std::string& path) { return parse(read_text_file(path)); }

std::string read_text_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Unable to open file for reading: " + path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void write_text_file(const std::string& path, const std::string& text) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("Unable to open file for writing: " + path);
    out << text;
}

} // namespace flowforge

