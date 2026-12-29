// JSON mínimo. Los números no dependen del idioma del sistema (GTK activa la
// coma decimal en español e italiano) y se guardan sin perder ningún bit.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace art {
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    Json() = default;
    Json(bool b) : type_(Type::Bool), num_(b) {}
    Json(double d) : type_(Type::Number), num_(d) {}
    Json(int d) : Json(double(d)) {}
    Json(unsigned d) : Json(double(d)) {}
    Json(std::string s) : type_(Type::String), str_(std::move(s)) {}
    Json(const char* s) : Json(std::string(s)) {}
    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    // Lanzan std::runtime_error si el tipo no coincide.
    bool boolean() const;
    double number() const;
    const std::string& string() const;
    const std::vector<Json>& items() const&;
    const std::vector<Json>& items() const&& = delete;
    const std::vector<std::pair<std::string, Json>>& members() const;
    void push(Json v) { arr_.push_back(std::move(v)); }
    void set(std::string k, Json v) { obj_.emplace_back(std::move(k), std::move(v)); }
    void replace(const std::string& k, Json v) {
        for (auto& o : obj_) if (o.first == k) { o.second = std::move(v); return; }
        set(k, std::move(v));
    }
    const Json& operator[](std::string_view key) const&;  // Null si no existe
    const Json& operator[](std::string_view) const&& = delete;  // evita referencias a un temporal
    double number(std::string_view k, double def) const { const Json& v = (*this)[k]; return v.isNull() ? def : v.number(); }
    bool boolean(std::string_view k, bool def) const { const Json& v = (*this)[k]; return v.isNull() ? def : v.boolean(); }
    std::string string(std::string_view k, std::string def) const { const Json& v = (*this)[k]; return v.isNull() ? def : v.string(); }

    static Json parse(std::string_view text);
    std::string dump() const;

private:
    void write(std::string& out, int indent) const;
    Type type_ = Type::Null;
    double num_ = 0;
    std::string str_;
    std::vector<Json> arr_;
    std::vector<std::pair<std::string, Json>> obj_;
};
}  // namespace art
