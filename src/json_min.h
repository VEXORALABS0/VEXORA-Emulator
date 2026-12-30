// VEXORA Emulator - minimal header-only JSON DOM (parse + pretty dump).
// No external dependencies; enough for config.json and keymap profiles.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace vx::json {

struct Value {
  enum class Type { Null, Bool, Number, String, Array, Object };

  Type type = Type::Null;
  bool boolean = false;
  double number = 0.0;
  std::string text;
  std::vector<Value> items;
  std::vector<std::pair<std::string, Value>> fields;

  static Value MakeObject() {
    Value v;
    v.type = Type::Object;
    return v;
  }
  static Value MakeArray() {
    Value v;
    v.type = Type::Array;
    return v;
  }
  static Value MakeString(std::string s) {
    Value v;
    v.type = Type::String;
    v.text = std::move(s);
    return v;
  }
  static Value MakeNumber(double n) {
    Value v;
    v.type = Type::Number;
    v.number = n;
    return v;
  }
  static Value MakeBool(bool b) {
    Value v;
    v.type = Type::Bool;
    v.boolean = b;
    return v;
  }

  bool IsObject() const { return type == Type::Object; }
  bool IsArray() const { return type == Type::Array; }
  bool IsString() const { return type == Type::String; }
  bool IsNumber() const { return type == Type::Number; }
  bool IsBool() const { return type == Type::Bool; }

  const Value* Find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& f : fields) {
      if (f.first == key) return &f.second;
    }
    return nullptr;
  }

  Value& Set(const std::string& key, Value v) {
    if (type != Type::Object) {
      type = Type::Object;
      fields.clear();
    }
    for (auto& f : fields) {
      if (f.first == key) {
        f.second = std::move(v);
        return f.second;
      }
    }
    fields.emplace_back(key, std::move(v));
    return fields.back().second;
  }

  void Push(Value v) {
    if (type != Type::Array) {
      type = Type::Array;
      items.clear();
    }
    items.push_back(std::move(v));
  }

  std::string Str(const std::string& key, const std::string& def = "") const {
    const Value* v = Find(key);
    return (v && v->type == Type::String) ? v->text : def;
  }
  double Num(const std::string& key, double def = 0.0) const {
    const Value* v = Find(key);
    return (v && v->type == Type::Number) ? v->number : def;
  }
  bool Bool(const std::string& key, bool def = false) const {
    const Value* v = Find(key);
    return (v && v->type == Type::Bool) ? v->boolean : def;
  }

  static std::string Escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
      switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
          if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
          } else {
            out += static_cast<char>(c);
          }
      }
    }
    return out;
  }

  void DumpTo(std::string& out, int indent) const {
    const std::string pad(static_cast<size_t>(indent) * 2, ' ');
    const std::string pad2(static_cast<size_t>(indent + 1) * 2, ' ');
    switch (type) {
      case Type::Null:
        out += "null";
        break;
      case Type::Bool:
        out += boolean ? "true" : "false";
        break;
      case Type::Number: {
        char buf[64];
        if (std::floor(number) == number && std::fabs(number) < 1e15) {
          std::snprintf(buf, sizeof(buf), "%.0f", number);
        } else {
          std::snprintf(buf, sizeof(buf), "%.6g", number);
        }
        out += buf;
        break;
      }
      case Type::String:
        out += '"';
        out += Escape(text);
        out += '"';
        break;
      case Type::Array: {
        if (items.empty()) {
          out += "[]";
          break;
        }
        out += "[\n";
        for (size_t i = 0; i < items.size(); ++i) {
          out += pad2;
          items[i].DumpTo(out, indent + 1);
          if (i + 1 < items.size()) out += ',';
          out += '\n';
        }
        out += pad + "]";
        break;
      }
      case Type::Object: {
        if (fields.empty()) {
          out += "{}";
          break;
        }
        out += "{\n";
        for (size_t i = 0; i < fields.size(); ++i) {
          out += pad2;
          out += '"';
          out += Escape(fields[i].first);
          out += "\": ";
          fields[i].second.DumpTo(out, indent + 1);
          if (i + 1 < fields.size()) out += ',';
          out += '\n';
        }
        out += pad + "}";
        break;
      }
    }
  }

  std::string Dump() const {
    std::string s;
    DumpTo(s, 0);
    s += '\n';
    return s;
  }

  // ---- Parser ------------------------------------------------------------
  static bool Parse(const std::string& src, Value& out) {
    size_t pos = 0;
    if (!ParseValueAt(src, pos, out)) return false;
    return true;
  }

 private:
  static void SkipWs(const std::string& s, size_t& pos) {
    while (pos < s.size()) {
      char c = s[pos];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++pos;
      } else {
        break;
      }
    }
  }

  static bool ParseStringAt(const std::string& s, size_t& pos, std::string& out) {
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < s.size()) {
      char c = s[pos++];
      if (c == '"') return true;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (pos >= s.size()) return false;
      char e = s[pos++];
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          if (pos + 4 > s.size()) return false;
          unsigned cp = static_cast<unsigned>(std::strtoul(s.substr(pos, 4).c_str(), nullptr, 16));
          pos += 4;
          if (cp < 0x80) {
            out += static_cast<char>(cp);
          } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
          } else {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
          }
          break;
        }
        default:
          return false;
      }
    }
    return false;
  }

  static bool ParseValueAt(const std::string& s, size_t& pos, Value& out) {
    SkipWs(s, pos);
    if (pos >= s.size()) return false;
    char c = s[pos];
    if (c == '{') {
      ++pos;
      out = MakeObject();
      SkipWs(s, pos);
      if (pos < s.size() && s[pos] == '}') {
        ++pos;
        return true;
      }
      while (pos < s.size()) {
        SkipWs(s, pos);
        std::string key;
        if (!ParseStringAt(s, pos, key)) return false;
        SkipWs(s, pos);
        if (pos >= s.size() || s[pos] != ':') return false;
        ++pos;
        Value v;
        if (!ParseValueAt(s, pos, v)) return false;
        out.Set(key, std::move(v));
        SkipWs(s, pos);
        if (pos < s.size() && s[pos] == ',') {
          ++pos;
          continue;
        }
        if (pos < s.size() && s[pos] == '}') {
          ++pos;
          return true;
        }
        return false;
      }
      return false;
    }
    if (c == '[') {
      ++pos;
      out = MakeArray();
      SkipWs(s, pos);
      if (pos < s.size() && s[pos] == ']') {
        ++pos;
        return true;
      }
      while (pos < s.size()) {
        Value item;
        if (!ParseValueAt(s, pos, item)) return false;
        out.items.push_back(std::move(item));
        SkipWs(s, pos);
        if (pos < s.size() && s[pos] == ',') {
          ++pos;
          continue;
        }
        if (pos < s.size() && s[pos] == ']') {
          ++pos;
          return true;
        }
        return false;
      }
      return false;
    }
    if (c == '"') {
      out = Value();
      out.type = Type::String;
      return ParseStringAt(s, pos, out.text);
    }
    if (s.compare(pos, 4, "true") == 0) {
      pos += 4;
      out = MakeBool(true);
      return true;
    }
    if (s.compare(pos, 5, "false") == 0) {
      pos += 5;
      out = MakeBool(false);
      return true;
    }
    if (s.compare(pos, 4, "null") == 0) {
      pos += 4;
      out = Value();
      return true;
    }
    const char* start = s.c_str() + pos;
    char* end = nullptr;
    double n = std::strtod(start, &end);
    if (end == start) return false;
    pos += static_cast<size_t>(end - start);
    out = MakeNumber(n);
    return true;
  }
};

}  // namespace vx::json
