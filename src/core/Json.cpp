#include "Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace json {

Value& Value::operator[](const std::string& key) {
    if (type != Object) { *this = MakeObject(); }
    for (auto& kv : obj)
        if (kv.first == key) return kv.second;
    obj.emplace_back(key, Value());
    return obj.back().second;
}

const Value* Value::find(const std::string& key) const {
    if (type != Object) return nullptr;
    for (auto& kv : obj)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

namespace {

void Escape(const std::string& s, std::string& o) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    o += buf;
                } else {
                    o += (char)c;
                }
        }
    }
    o += '"';
}

void WriteImpl(const Value& v, int ind, std::string& o) {
    std::string pad(ind * 2, ' '), pad2((ind + 1) * 2, ' ');
    switch (v.type) {
        case Value::Null: o += "null"; break;
        case Value::Bool: o += v.b ? "true" : "false"; break;
        case Value::Number: {
            char buf[32];
            if (std::floor(v.n) == v.n && std::fabs(v.n) < 1e15)
                std::snprintf(buf, sizeof buf, "%lld", (long long)v.n);
            else
                std::snprintf(buf, sizeof buf, "%.17g", v.n);
            o += buf;
            break;
        }
        case Value::String: Escape(v.s, o); break;
        case Value::Array:
            if (v.arr.empty()) { o += "[]"; break; }
            o += "[\n";
            for (size_t i = 0; i < v.arr.size(); ++i) {
                o += pad2;
                WriteImpl(v.arr[i], ind + 1, o);
                o += i + 1 < v.arr.size() ? ",\n" : "\n";
            }
            o += pad + "]";
            break;
        case Value::Object:
            if (v.obj.empty()) { o += "{}"; break; }
            o += "{\n";
            for (size_t i = 0; i < v.obj.size(); ++i) {
                o += pad2;
                Escape(v.obj[i].first, o);
                o += ": ";
                WriteImpl(v.obj[i].second, ind + 1, o);
                o += i + 1 < v.obj.size() ? ",\n" : "\n";
            }
            o += pad + "}";
            break;
    }
}

struct Parser {
    const std::string& t;
    size_t i = 0;
    std::string err;
    explicit Parser(const std::string& text) : t(text) {}

    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i; }
    bool fail(const std::string& m) {
        if (err.empty()) err = m + " at offset " + std::to_string(i);
        return false;
    }
    bool lit(const char* s) {
        size_t n = std::char_traits<char>::length(s);
        if (t.compare(i, n, s) == 0) { i += n; return true; }
        return false;
    }
    bool str(std::string& out) {
        if (t[i] != '"') return fail("expected string");
        ++i;
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c == '\\') {
                if (i >= t.size()) return fail("bad escape");
                char e = t[i++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (i + 4 > t.size()) return fail("bad \\u escape");
                        unsigned cp = (unsigned)std::strtoul(t.substr(i, 4).c_str(), nullptr, 16);
                        i += 4;
                        if (cp < 0x80) out += (char)cp;
                        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
                        else { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
                        break;
                    }
                    default: out += e;
                }
            } else {
                out += c;
            }
        }
        if (i >= t.size()) return fail("unterminated string");
        ++i;
        return true;
    }
    bool val(Value& v, int depth) {
        if (depth > 64) return fail("nesting too deep");
        ws();
        if (i >= t.size()) return fail("unexpected end");
        char c = t[i];
        if (c == '{') {
            v = Value::MakeObject();
            ++i; ws();
            if (i < t.size() && t[i] == '}') { ++i; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!str(k)) return false;
                ws();
                if (i >= t.size() || t[i] != ':') return fail("expected ':'");
                ++i;
                Value child;
                if (!val(child, depth + 1)) return false;
                v.obj.emplace_back(std::move(k), std::move(child));
                ws();
                if (i < t.size() && t[i] == ',') { ++i; continue; }
                if (i < t.size() && t[i] == '}') { ++i; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            v = Value::MakeArray();
            ++i; ws();
            if (i < t.size() && t[i] == ']') { ++i; return true; }
            for (;;) {
                Value child;
                if (!val(child, depth + 1)) return false;
                v.arr.push_back(std::move(child));
                ws();
                if (i < t.size() && t[i] == ',') { ++i; continue; }
                if (i < t.size() && t[i] == ']') { ++i; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { v.type = Value::String; return str(v.s); }
        if (lit("true")) { v = Value(true); return true; }
        if (lit("false")) { v = Value(false); return true; }
        if (lit("null")) { v = Value(); return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            char* end = nullptr;
            double d = std::strtod(t.c_str() + i, &end);
            if (end == t.c_str() + i) return fail("bad number");
            i = (size_t)(end - t.c_str());
            v = Value(d);
            return true;
        }
        return fail("unexpected character");
    }
};

}  // namespace

std::string Write(const Value& v, int indent) {
    std::string o;
    WriteImpl(v, indent, o);
    o += "\n";
    return o;
}

bool Parse(const std::string& text, Value& out, std::string& error) {
    Parser p(text);
    if (!p.val(out, 0)) { error = p.err; return false; }
    p.ws();
    if (p.i != text.size()) { error = "trailing characters"; return false; }
    return true;
}

}  // namespace json
