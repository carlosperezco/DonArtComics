#include "artcore/i18n.hpp"
#include "artcore/json.hpp"
#include <charconv>
#include <cmath>
#include <stdexcept>
namespace art {
namespace {
[[noreturn]] void bad(const char* what) { throw std::runtime_error(std::string(tr("JSON: ")) + what); }
struct Parser {
    const char *p, *end;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    char peek() { ws(); if (p >= end) bad(tr("fin inesperado")); return *p; }
    void expect(char c) { if (peek() != c) bad(tr("símbolo inesperado")); ++p; }
    bool word(std::string_view w) {
        if (size_t(end - p) < w.size() || std::string_view(p, w.size()) != w) return false;
        p += w.size();
        return true;
    }
    unsigned hex4() {
        unsigned v = 0;
        if (end - p < 4) bad(tr("escape incompleto"));
        const auto r = std::from_chars(p, p + 4, v, 16);
        if (r.ptr != p + 4) bad(tr("escape no válido"));
        p += 4;
        return v;
    }
    std::string str() {
        expect('"');
        std::string s;
        for (;;) {
            if (p >= end) bad(tr("texto sin cerrar"));
            const char c = *p++;
            if (c == '"') return s;
            if (static_cast<unsigned char>(c) < 0x20) bad(tr("carácter de control en un texto"));
            if (c != '\\') { s += c; continue; }
            if (p >= end) bad(tr("escape incompleto"));
            switch (*p++) {
                case '"': s += '"'; break;
                case '\\': s += '\\'; break;
                case '/': s += '/'; break;
                case 'b': s += '\b'; break;
                case 'f': s += '\f'; break;
                case 'n': s += '\n'; break;
                case 'r': s += '\r'; break;
                case 't': s += '\t'; break;
                case 'u': {
                    unsigned u = hex4();
                    if (u >= 0xD800 && u < 0xDC00) {
                        if (!word("\\u")) bad(tr("par sustituto incompleto"));
                        const unsigned lo = hex4();
                        if (lo < 0xDC00 || lo > 0xDFFF) bad(tr("par sustituto no válido"));
                        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (u >= 0xDC00 && u <= 0xDFFF) bad(tr("par sustituto no válido"));
                    if (u < 0x80) s += char(u);
                    else if (u < 0x800) { s += char(0xC0 | u >> 6); s += char(0x80 | (u & 63)); }
                    else if (u < 0x10000) { s += char(0xE0 | u >> 12); s += char(0x80 | (u >> 6 & 63)); s += char(0x80 | (u & 63)); }
                    else { s += char(0xF0 | u >> 18); s += char(0x80 | (u >> 12 & 63)); s += char(0x80 | (u >> 6 & 63)); s += char(0x80 | (u & 63)); }
                    break;
                }
                default: bad(tr("escape no válido"));
            }
        }
    }
    Json value(int depth) {
        if (depth > 64) bad(tr("demasiados niveles"));
        const char c = peek();
        if (c == '{') {
            ++p;
            Json o = Json::object();
            if (peek() == '}') { ++p; return o; }
            for (;;) {
                ws();
                std::string k = str();
                expect(':');
                o.set(std::move(k), value(depth + 1));
                if (peek() == ',') { ++p; continue; }
                expect('}');
                return o;
            }
        }
        if (c == '[') {
            ++p;
            Json a = Json::array();
            if (peek() == ']') { ++p; return a; }
            for (;;) {
                a.push(value(depth + 1));
                if (peek() == ',') { ++p; continue; }
                expect(']');
                return a;
            }
        }
        if (c == '"') return Json(str());
        if (word("true")) return Json(true);
        if (word("false")) return Json(false);
        if (word("null")) return Json();
        if (c != '-' && (c < '0' || c > '9')) bad(tr("valor no válido"));
        double d = 0;
        const auto r = std::from_chars(p, end, d);
        if (r.ec != std::errc() || !std::isfinite(d)) bad(tr("número no válido"));
        p = r.ptr;
        return Json(d);
    }
};
void quote(std::string& out, const std::string& s) {
    static const char* hex = "0123456789abcdef";
    out += '"';
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') { out += '\\'; out += ch; }
        else if (c == '\n') out += "\\n";
        else if (c < 0x20) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += ch;
    }
    out += '"';
}
}  // namespace
bool Json::boolean() const { if (type_ != Type::Bool) bad(tr("se esperaba verdadero/falso")); return num_ != 0; }
double Json::number() const { if (type_ != Type::Number) bad(tr("se esperaba un número")); return num_; }
const std::string& Json::string() const { if (type_ != Type::String) bad(tr("se esperaba un texto")); return str_; }
const std::vector<std::pair<std::string, Json>>& Json::members() const {
    if (type_ != Type::Object) throw std::runtime_error(tr("JSON: se esperaba un objeto"));
    return obj_;
}
const std::vector<Json>& Json::items() const& { if (type_ != Type::Array) bad(tr("se esperaba una lista")); return arr_; }
const Json& Json::operator[](std::string_view key) const& {
    static const Json null;
    if (type_ != Type::Object) bad(tr("se esperaba un objeto"));
    for (const auto& [k, v] : obj_) if (k == key) return v;
    return null;
}
Json Json::parse(std::string_view t) {
    Parser p{t.data(), t.data() + t.size()};
    Json v = p.value(0);
    p.ws();
    if (p.p != p.end) bad(tr("sobra texto al final"));
    return v;
}
void Json::write(std::string& out, int ind) const {
    const auto nl = [&](int n) { out += '\n'; out.append(size_t(n), ' '); };
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += num_ != 0 ? "true" : "false"; break;
        case Type::Number: {
            if (!std::isfinite(num_)) bad(tr("no se puede guardar un número infinito"));
            char b[40];
            out.append(b, std::to_chars(b, b + sizeof b, num_).ptr);
            break;
        }
        case Type::String: quote(out, str_); break;
        case Type::Array: {
            bool flat = true;
            for (const Json& j : arr_) flat &= j.type_ != Type::Array && j.type_ != Type::Object;
            out += '[';
            for (size_t i = 0; i < arr_.size(); ++i) {
                if (i) out += flat ? ", " : ",";
                if (!flat) nl(ind + 1);
                arr_[i].write(out, ind + 1);
            }
            if (!flat) nl(ind);
            out += ']';
            break;
        }
        case Type::Object:
            out += '{';
            for (size_t i = 0; i < obj_.size(); ++i) {
                if (i) out += ',';
                nl(ind + 1);
                quote(out, obj_[i].first);
                out += ": ";
                obj_[i].second.write(out, ind + 1);
            }
            if (!obj_.empty()) nl(ind);
            out += '}';
    }
}
std::string Json::dump() const { std::string s; write(s, 0); s += '\n'; return s; }
}  // namespace art
