// Tiny JSON reader/writer for project files.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace json {

struct Value {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;  // keeps key order

    Value() = default;
    Value(bool v) : type(Bool), b(v) {}
    Value(int v) : type(Number), n(v) {}
    Value(double v) : type(Number), n(v) {}
    Value(const char* v) : type(String), s(v) {}
    Value(std::string v) : type(String), s(std::move(v)) {}
    static Value MakeObject() { Value v; v.type = Object; return v; }
    static Value MakeArray() { Value v; v.type = Array; return v; }

    Value& operator[](const std::string& key);           // object insert/lookup
    const Value* find(const std::string& key) const;

    int asInt(int def = 0) const { return type == Number ? (int)n : def; }
    bool asBool(bool def = false) const { return type == Bool ? b : def; }
    std::string asString(const std::string& def = "") const { return type == String ? s : def; }
};

std::string Write(const Value& v, int indent = 0);
bool Parse(const std::string& text, Value& out, std::string& error);

}  // namespace json
