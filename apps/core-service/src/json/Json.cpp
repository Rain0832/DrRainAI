/**
 * @file Json.cpp
 * @brief 极简 JSON 值类型实现：解析、构建与序列化
 */
#include "json/Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace json
{

namespace
{

/// 解析深度上限，防止恶意输入耗尽栈
constexpr int kMaxDepth = 32;

const Value& NullValue()
{
    static const Value kNull;
    return kNull;
}

void AppendUtf8(std::string* out, uint32_t code_point)
{
    // 按 RFC 3629 将码点编码为 UTF-8
    if (code_point <= 0x7F)
    {
        out->push_back(static_cast<char>(code_point));
    }
    else if (code_point <= 0x7FF)
    {
        out->push_back(static_cast<char>(0xC0 | (code_point >> 6)));
        out->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
    else if (code_point <= 0xFFFF)
    {
        out->push_back(static_cast<char>(0xE0 | (code_point >> 12)));
        out->push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
    else
    {
        out->push_back(static_cast<char>(0xF0 | (code_point >> 18)));
        out->push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
}

/// 递归下降解析器：失败时记录错误位置并停止
class Parser
{
public:
    Parser(const std::string& text, std::string* error) : text_(text), error_(error) {}

    /// 解析完整文档；允许末尾存在空白
    bool ParseDocument(Value* out)
    {
        SkipWhitespace();
        Value value;
        if (!ParseValue(&value, 0))
        {
            return false;
        }
        SkipWhitespace();
        if (pos_ != text_.size())
        {
            return Fail("文档末尾存在多余字符");
        }
        *out = std::move(value);
        return true;
    }

private:
    bool Fail(const std::string& message)
    {
        if (error_ != nullptr)
        {
            *error_ = "第 " + std::to_string(pos_) + " 字节: " + message;
        }
        return false;
    }

    bool AtEnd() const { return pos_ >= text_.size(); }

    char Peek() const { return AtEnd() ? '\0' : text_[pos_]; }

    void SkipWhitespace()
    {
        while (!AtEnd() && (Peek() == ' ' || Peek() == '\t' || Peek() == '\n' || Peek() == '\r'))
        {
            ++pos_;
        }
    }

    bool Expect(char expected)
    {
        if (Peek() != expected)
        {
            return Fail(std::string("期望 '") + expected + "'");
        }
        ++pos_;
        return true;
    }

    bool ParseValue(Value* out, int depth)
    {
        if (depth > kMaxDepth)
        {
            return Fail("嵌套层级超限");
        }
        switch (Peek())
        {
        case '{':
            return ParseObject(out, depth);
        case '[':
            return ParseArray(out, depth);
        case '"':
        {
            std::string text;
            if (!ParseString(&text))
            {
                return false;
            }
            *out = Value(std::move(text));
            return true;
        }
        case 't':
            return ParseLiteral("true", Value(true), out);
        case 'f':
            return ParseLiteral("false", Value(false), out);
        case 'n':
            return ParseLiteral("null", Value(nullptr), out);
        default:
            return ParseNumber(out);
        }
    }

    bool ParseLiteral(const char* literal, Value value, Value* out)
    {
        const size_t length = std::strlen(literal);
        if (text_.compare(pos_, length, literal) != 0)
        {
            return Fail("无法识别的字面量");
        }
        pos_ += length;
        *out = std::move(value);
        return true;
    }

    bool ParseObject(Value* out, int depth)
    {
        if (!Expect('{'))
        {
            return false;
        }
        Object object;
        SkipWhitespace();
        if (Peek() == '}')
        {
            ++pos_;
            *out = Value(std::move(object));
            return true;
        }
        for (;;)
        {
            SkipWhitespace();
            std::string key;
            if (!ParseString(&key))
            {
                return false;
            }
            SkipWhitespace();
            if (!Expect(':'))
            {
                return false;
            }
            SkipWhitespace();
            Value value;
            if (!ParseValue(&value, depth + 1))
            {
                return false;
            }
            object[key] = std::move(value);
            SkipWhitespace();
            if (Peek() == ',')
            {
                ++pos_;
                continue;
            }
            if (Peek() == '}')
            {
                ++pos_;
                *out = Value(std::move(object));
                return true;
            }
            return Fail("对象成员后期望 ',' 或 '}'");
        }
    }

    bool ParseArray(Value* out, int depth)
    {
        if (!Expect('['))
        {
            return false;
        }
        Array array;
        SkipWhitespace();
        if (Peek() == ']')
        {
            ++pos_;
            *out = Value(std::move(array));
            return true;
        }
        for (;;)
        {
            SkipWhitespace();
            Value value;
            if (!ParseValue(&value, depth + 1))
            {
                return false;
            }
            array.push_back(std::move(value));
            SkipWhitespace();
            if (Peek() == ',')
            {
                ++pos_;
                continue;
            }
            if (Peek() == ']')
            {
                ++pos_;
                *out = Value(std::move(array));
                return true;
            }
            return Fail("数组元素后期望 ',' 或 ']'");
        }
    }

    bool ParseHex4(uint32_t* out)
    {
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i)
        {
            if (AtEnd())
            {
                return Fail("\\u 转义不完整");
            }
            const char c = text_[pos_++];
            value <<= 4;
            if (c >= '0' && c <= '9')
            {
                value |= static_cast<uint32_t>(c - '0');
            }
            else if (c >= 'a' && c <= 'f')
            {
                value |= static_cast<uint32_t>(c - 'a' + 10);
            }
            else if (c >= 'A' && c <= 'F')
            {
                value |= static_cast<uint32_t>(c - 'A' + 10);
            }
            else
            {
                return Fail("\\u 转义含非法十六进制字符");
            }
        }
        *out = value;
        return true;
    }

    bool ParseString(std::string* out)
    {
        if (!Expect('"'))
        {
            return false;
        }
        std::string text;
        while (!AtEnd())
        {
            const char c = text_[pos_++];
            if (c == '"')
            {
                *out = std::move(text);
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20)
            {
                return Fail("字符串含未转义控制字符");
            }
            if (c != '\\')
            {
                text.push_back(c);
                continue;
            }
            if (AtEnd())
            {
                return Fail("转义不完整");
            }
            const char escape = text_[pos_++];
            switch (escape)
            {
            case '"':
                text.push_back('"');
                break;
            case '\\':
                text.push_back('\\');
                break;
            case '/':
                text.push_back('/');
                break;
            case 'b':
                text.push_back('\b');
                break;
            case 'f':
                text.push_back('\f');
                break;
            case 'n':
                text.push_back('\n');
                break;
            case 'r':
                text.push_back('\r');
                break;
            case 't':
                text.push_back('\t');
                break;
            case 'u':
            {
                uint32_t code_point = 0;
                if (!ParseHex4(&code_point))
                {
                    return false;
                }
                // 处理 UTF-16 代理对
                if (code_point >= 0xD800 && code_point <= 0xDBFF)
                {
                    if (text_.compare(pos_, 2, "\\u") != 0)
                    {
                        return Fail("高代理项缺少低代理项");
                    }
                    pos_ += 2;
                    uint32_t low = 0;
                    if (!ParseHex4(&low) || low < 0xDC00 || low > 0xDFFF)
                    {
                        return Fail("低代理项非法");
                    }
                    code_point = 0x10000 + ((code_point - 0xD800) << 10) + (low - 0xDC00);
                }
                AppendUtf8(&text, code_point);
                break;
            }
            default:
                return Fail("未知转义字符");
            }
        }
        return Fail("字符串未闭合");
    }

    bool ParseNumber(Value* out)
    {
        const size_t start = pos_;
        if (Peek() == '-')
        {
            ++pos_;
        }
        if (!IsDigit(Peek()))
        {
            return Fail("无法识别的值");
        }
        while (IsDigit(Peek()))
        {
            ++pos_;
        }
        if (Peek() == '.')
        {
            ++pos_;
            if (!IsDigit(Peek()))
            {
                return Fail("小数部分缺少数字");
            }
            while (IsDigit(Peek()))
            {
                ++pos_;
            }
        }
        if (Peek() == 'e' || Peek() == 'E')
        {
            ++pos_;
            if (Peek() == '+' || Peek() == '-')
            {
                ++pos_;
            }
            if (!IsDigit(Peek()))
            {
                return Fail("指数部分缺少数字");
            }
            while (IsDigit(Peek()))
            {
                ++pos_;
            }
        }
        const std::string token = text_.substr(start, pos_ - start);
        *out = Value(std::strtod(token.c_str(), nullptr));
        return true;
    }

    static bool IsDigit(char c) { return c >= '0' && c <= '9'; }

    const std::string& text_;
    std::string* error_ = nullptr;
    size_t pos_ = 0;
};

}  // namespace

Value::Value() = default;
Value::Value(std::nullptr_t) : type_(Type::kNull) {}
Value::Value(bool value) : type_(Type::kBool), bool_(value) {}
Value::Value(int value) : type_(Type::kNumber), number_(static_cast<double>(value)) {}
Value::Value(int64_t value) : type_(Type::kNumber), number_(static_cast<double>(value)) {}
Value::Value(double value) : type_(Type::kNumber), number_(value) {}
Value::Value(const char* value) : type_(Type::kString), string_(value == nullptr ? "" : value) {}
Value::Value(const std::string& value) : type_(Type::kString), string_(value) {}
Value::Value(std::string&& value) : type_(Type::kString), string_(std::move(value)) {}
Value::Value(Array array) : type_(Type::kArray), array_(std::make_unique<Array>(std::move(array))) {}
Value::Value(Object object) : type_(Type::kObject), object_(std::make_unique<Object>(std::move(object))) {}

Value::Value(const Value& other)
    : type_(other.type_), bool_(other.bool_), number_(other.number_), string_(other.string_)
{
    if (other.array_ != nullptr)
    {
        array_ = std::make_unique<Array>(*other.array_);
    }
    if (other.object_ != nullptr)
    {
        object_ = std::make_unique<Object>(*other.object_);
    }
}

Value& Value::operator=(const Value& other)
{
    if (this == &other)
    {
        return *this;
    }
    type_ = other.type_;
    bool_ = other.bool_;
    number_ = other.number_;
    string_ = other.string_;
    array_ = other.array_ != nullptr ? std::make_unique<Array>(*other.array_) : nullptr;
    object_ = other.object_ != nullptr ? std::make_unique<Object>(*other.object_) : nullptr;
    return *this;
}

Value::Value(Value&& other) noexcept
    : type_(other.type_),
      bool_(other.bool_),
      number_(other.number_),
      string_(std::move(other.string_)),
      array_(std::move(other.array_)),
      object_(std::move(other.object_))
{
}

Value& Value::operator=(Value&& other) noexcept
{
    if (this != &other)
    {
        type_ = other.type_;
        bool_ = other.bool_;
        number_ = other.number_;
        string_ = std::move(other.string_);
        array_ = std::move(other.array_);
        object_ = std::move(other.object_);
    }
    return *this;
}

Value::~Value() = default;

bool Value::asBool(bool fallback) const
{
    return type_ == Type::kBool ? bool_ : fallback;
}

double Value::asNumber(double fallback) const
{
    return type_ == Type::kNumber ? number_ : fallback;
}

int64_t Value::asInt(int64_t fallback) const
{
    return type_ == Type::kNumber ? static_cast<int64_t>(number_) : fallback;
}

std::string Value::asString(const std::string& fallback) const
{
    return type_ == Type::kString ? string_ : fallback;
}

const Value& Value::operator[](const std::string& key) const
{
    if (type_ != Type::kObject || object_ == nullptr)
    {
        return NullValue();
    }
    const auto iter = object_->find(key);
    return iter == object_->end() ? NullValue() : iter->second;
}

Value& Value::operator[](const std::string& key)
{
    if (type_ != Type::kObject)
    {
        type_ = Type::kObject;
        object_ = std::make_unique<Object>();
    }
    return (*object_)[key];
}

bool Value::contains(const std::string& key) const
{
    return type_ == Type::kObject && object_ != nullptr && object_->find(key) != object_->end();
}

size_t Value::size() const
{
    if (type_ == Type::kArray && array_ != nullptr)
    {
        return array_->size();
    }
    return 0;
}

const Value& Value::at(size_t index) const
{
    if (type_ != Type::kArray || array_ == nullptr || index >= array_->size())
    {
        return NullValue();
    }
    return (*array_)[index];
}

void Value::push(Value element)
{
    if (type_ != Type::kArray)
    {
        type_ = Type::kArray;
        array_ = std::make_unique<Array>();
    }
    array_->push_back(std::move(element));
}

void Value::DumpTo(std::string* out) const
{
    switch (type_)
    {
    case Type::kNull:
        out->append("null");
        break;
    case Type::kBool:
        out->append(bool_ ? "true" : "false");
        break;
    case Type::kNumber:
    {
        char buffer[64];
        if (std::floor(number_) == number_ && std::fabs(number_) < 9.0e15)
        {
            std::snprintf(buffer, sizeof(buffer), "%lld", static_cast<long long>(number_));
        }
        else if (!std::isfinite(number_))
        {
            out->append("null");
            return;
        }
        else
        {
            std::snprintf(buffer, sizeof(buffer), "%.15g", number_);
        }
        out->append(buffer);
        break;
    }
    case Type::kString:
    {
        out->push_back('"');
        for (const char c : string_)
        {
            switch (c)
            {
            case '"':
                out->append("\\\"");
                break;
            case '\\':
                out->append("\\\\");
                break;
            case '\b':
                out->append("\\b");
                break;
            case '\f':
                out->append("\\f");
                break;
            case '\n':
                out->append("\\n");
                break;
            case '\r':
                out->append("\\r");
                break;
            case '\t':
                out->append("\\t");
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    char escape[8];
                    std::snprintf(escape, sizeof(escape), "\\u%04X", static_cast<unsigned char>(c));
                    out->append(escape);
                }
                else
                {
                    out->push_back(c);
                }
                break;
            }
        }
        out->push_back('"');
        break;
    }
    case Type::kArray:
    {
        out->push_back('[');
        if (array_ != nullptr)
        {
            bool first = true;
            for (const Value& element : *array_)
            {
                if (!first)
                {
                    out->push_back(',');
                }
                first = false;
                element.DumpTo(out);
            }
        }
        out->push_back(']');
        break;
    }
    case Type::kObject:
    {
        out->push_back('{');
        if (object_ != nullptr)
        {
            bool first = true;
            for (const auto& [key, value] : *object_)
            {
                if (!first)
                {
                    out->push_back(',');
                }
                first = false;
                Value(key).DumpTo(out);
                out->push_back(':');
                value.DumpTo(out);
            }
        }
        out->push_back('}');
        break;
    }
    }
}

std::string Value::dump() const
{
    std::string out;
    DumpTo(&out);
    return out;
}

Value Value::Parse(const std::string& text, std::string* error)
{
    Parser parser(text, error);
    Value result;
    if (!parser.ParseDocument(&result))
    {
        return Value();
    }
    return result;
}

}  // namespace json
