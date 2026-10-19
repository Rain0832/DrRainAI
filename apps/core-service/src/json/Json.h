/**
 * @file Json.h
 * @brief 极简 JSON 值类型：解析、构建与序列化
 *
 * 供 Core 内部请求/响应处理使用；仅覆盖本项目实际用到的 JSON 子集：
 * 对象、数组、字符串（含 \\uXXXX 转义）、数字、布尔与 null。
 * 不依赖第三方库，行为以单元测试（tests/test_json.cpp）为准。
 */
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace json
{

class Value;

/// 数组类型：元素为 JSON 值
using Array = std::vector<Value>;

/// 对象类型：键为字符串，值为 JSON 值（按键排序，输出顺序稳定）
using Object = std::map<std::string, Value>;

/// 值类型枚举
enum class Type
{
    kNull,
    kBool,
    kNumber,
    kString,
    kArray,
    kObject
};

/**
 * @brief JSON 值：支持构建、读取与序列化
 *
 * 采用值语义（拷贝为深拷贝）。读取缺失键或类型不符时不抛异常：
 * 返回 null 值或调用方给定的回退值，便于处理器代码保持简洁。
 */
class Value
{
public:
    Value();
    Value(std::nullptr_t);
    Value(bool value);
    Value(int value);
    Value(int64_t value);
    Value(double value);
    Value(const char* value);
    Value(const std::string& value);
    Value(std::string&& value);
    Value(Array array);
    Value(Object object);

    Value(const Value& other);
    Value& operator=(const Value& other);
    Value(Value&& other) noexcept;
    Value& operator=(Value&& other) noexcept;
    ~Value();

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::kNull; }
    bool isBool() const { return type_ == Type::kBool; }
    bool isNumber() const { return type_ == Type::kNumber; }
    bool isString() const { return type_ == Type::kString; }
    bool isArray() const { return type_ == Type::kArray; }
    bool isObject() const { return type_ == Type::kObject; }

    /// 读取布尔值；类型不符时返回 fallback
    bool asBool(bool fallback = false) const;

    /// 读取数值；类型不符时返回 fallback
    double asNumber(double fallback = 0.0) const;

    /// 读取整数；类型不符时返回 fallback
    int64_t asInt(int64_t fallback = 0) const;

    /// 读取字符串；类型不符时返回 fallback
    std::string asString(const std::string& fallback = std::string()) const;

    /// 只读访问对象成员；缺失或非对象时返回静态 null 值
    const Value& operator[](const std::string& key) const;

    /// 可写访问对象成员；值为 null 时自动转换为对象
    Value& operator[](const std::string& key);

    /// 对象是否包含指定键
    bool contains(const std::string& key) const;

    /// 数组元素个数；非数组时返回 0
    size_t size() const;

    /// 只读访问数组元素；越界或非数组时返回静态 null 值
    const Value& at(size_t index) const;

    /// 追加数组元素；非数组时自动转换为数组
    void push(Value element);

    /// 序列化为紧凑 JSON（UTF-8 直出，控制字符转义）
    std::string dump() const;

    /**
     * @brief 解析 JSON 文本
     * @param text 输入文本
     * @param error 失败时写入诊断信息（可为 nullptr）
     * @return 解析结果；失败时返回 null 值
     */
    static Value Parse(const std::string& text, std::string* error);

    /// 便捷构造问题：空对象
    static Value MakeObject() { return Value(Object{}); }

    /// 便捷构造问题：空数组
    static Value MakeArray() { return Value(Array{}); }

private:
    void DumpTo(std::string* out) const;

    Type type_ = Type::kNull;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::unique_ptr<Array> array_;
    std::unique_ptr<Object> object_;
};

}  // namespace json
