#include "Json.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <format>

namespace pc::json {

Object& Value::objectMut() {
    if (!isObject()) v = std::make_shared<Object>();
    return *std::get<std::shared_ptr<Object>>(v);
}

Array& Value::arrayMut() {
    if (!isArray()) v = std::make_shared<Array>();
    return *std::get<std::shared_ptr<Array>>(v);
}

const Value* Value::find(std::string_view key) const {
    const Object* o = object();
    if (!o) return nullptr;
    auto it = o->find(std::string(key));
    return it == o->end() ? nullptr : &it->second;
}

namespace {
struct Parser {
    std::string_view s;
    size_t i = 0;
    std::string err;

    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
    bool fail(const char* m) { if (err.empty()) err = std::format("{} at offset {}", m, i); return false; }

    bool value(Value& out, int depth) {
        if (depth > 64) return fail("too deep");
        ws();
        if (i >= s.size()) return fail("unexpected end");
        const char c = s[i];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') { std::string str; if (!string(str)) return false; out = Value(std::move(str)); return true; }
        if (s.substr(i, 4) == "true") { i += 4; out = Value(true); return true; }
        if (s.substr(i, 5) == "false") { i += 5; out = Value(false); return true; }
        if (s.substr(i, 4) == "null") { i += 4; out = Value(nullptr); return true; }
        return number(out);
    }

    bool number(Value& out) {
        const size_t start = i;
        while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
        double d = 0;
        auto r = std::from_chars(s.data() + start, s.data() + i, d);
        if (r.ec != std::errc() || start == i) return fail("bad number");
        out = Value(d);
        return true;
    }

    static void appendUtf8(std::string& o, uint32_t cp) {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    }

    bool hex4(uint32_t& cp) {
        if (i + 4 > s.size()) return fail("bad escape");
        cp = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s[i++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= h - '0';
            else if (h >= 'a' && h <= 'f') cp |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') cp |= h - 'A' + 10;
            else return fail("bad hex");
        }
        return true;
    }

    bool string(std::string& out) {
        ++i; // opening quote
        while (i < s.size()) {
            const char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) break;
            const char e = s[i++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t cp; if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    i += 2; uint32_t lo; if (!hex4(lo)) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                appendUtf8(out, cp);
                break;
            }
            default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }

    bool array(Value& out, int depth) {
        ++i;
        Array a;
        ws();
        if (i < s.size() && s[i] == ']') { ++i; out = Value(std::move(a)); return true; }
        while (true) {
            Value v;
            if (!value(v, depth + 1)) return false;
            a.push_back(std::move(v));
            ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == ']') { ++i; break; }
            return fail("expected , or ]");
        }
        out = Value(std::move(a));
        return true;
    }

    bool object(Value& out, int depth) {
        ++i;
        Object o;
        ws();
        if (i < s.size() && s[i] == '}') { ++i; out = Value(std::move(o)); return true; }
        while (true) {
            ws();
            if (i >= s.size() || s[i] != '"') return fail("expected key");
            std::string key;
            if (!string(key)) return false;
            ws();
            if (i >= s.size() || s[i] != ':') return fail("expected :");
            ++i;
            Value v;
            if (!value(v, depth + 1)) return false;
            o[std::move(key)] = std::move(v);
            ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == '}') { ++i; break; }
            return fail("expected , or }");
        }
        out = Value(std::move(o));
        return true;
    }
};

void escape(std::string& o, const std::string& s) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) o += std::format("\\u{:04x}", c);
            else o += (char)c;
        }
    }
    o += '"';
}

void dumpImpl(std::string& o, const Value& v, int indent, int level) {
    const std::string pad = indent ? std::string((size_t)(indent * (level + 1)), ' ') : "";
    const std::string padEnd = indent ? std::string((size_t)(indent * level), ' ') : "";
    const char* nl = indent ? "\n" : "";
    if (v.isNull()) o += "null";
    else if (v.isBool()) o += v.asBool() ? "true" : "false";
    else if (v.isNumber()) {
        const double d = v.asNumber();
        if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) o += std::format("{}", (long long)d);
        else if (std::isfinite(d)) o += std::format("{}", d);
        else o += "0";
    }
    else if (v.isString()) escape(o, v.asString());
    else if (const Array* a = v.array()) {
        if (a->empty()) { o += "[]"; return; }
        o += '['; o += nl;
        for (size_t k = 0; k < a->size(); ++k) {
            o += pad; dumpImpl(o, (*a)[k], indent, level + 1);
            if (k + 1 < a->size()) o += ',';
            o += nl;
        }
        o += padEnd; o += ']';
    }
    else if (const Object* ob = v.object()) {
        if (ob->empty()) { o += "{}"; return; }
        o += '{'; o += nl;
        size_t k = 0;
        for (const auto& [key, val] : *ob) {
            o += pad; escape(o, key); o += indent ? ": " : ":";
            dumpImpl(o, val, indent, level + 1);
            if (++k < ob->size()) o += ',';
            o += nl;
        }
        o += padEnd; o += '}';
    }
}
} // namespace

std::optional<Value> parse(std::string_view text, std::string* error) {
    Parser p{text};
    Value v;
    if (!p.value(v, 0)) { if (error) *error = p.err; return std::nullopt; }
    p.ws();
    if (p.i != text.size()) { if (error) *error = "trailing characters"; return std::nullopt; }
    return v;
}

std::string dump(const Value& v, int indent) {
    std::string o;
    dumpImpl(o, v, indent, 0);
    return o;
}

} // namespace pc::json
