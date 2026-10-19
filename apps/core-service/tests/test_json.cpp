/**
 * @file test_json.cpp
 * @brief Json 模块单元测试：解析、序列化、访问器与错误处理
 */
#include "TestSupport.h"
#include "json/Json.h"

using json::Value;

namespace
{

void TestParseBasics()
{
    std::string error;
    Value value = Value::Parse(R"({"name": "Alice", "age": 30, "active": true, "tags": ["a", "b"], "child": null})", &error);
    CHECK(error.empty());
    CHECK(value.isObject());
    CHECK(value["name"].asString() == "Alice");
    CHECK(value["age"].asInt() == 30);
    CHECK(value["active"].asBool());
    CHECK(value["tags"].size() == 2);
    CHECK(value["tags"].at(1).asString() == "b");
    CHECK(value["child"].isNull());
    CHECK(value["missing"].isNull());
}

void TestParseNumbers()
{
    std::string error;
    CHECK(Value::Parse("42", &error).asInt() == 42);
    CHECK(Value::Parse("-7", &error).asInt() == -7);
    CHECK(Value::Parse("3.5", &error).asNumber() == 3.5);
    CHECK(Value::Parse("1e3", &error).asNumber() == 1000.0);
    CHECK(Value::Parse("-2.5e-2", &error).asNumber() == -0.025);
    CHECK(error.empty());
}

void TestParseStrings()
{
    std::string error;
    CHECK(Value::Parse(R"("a\nb")", &error).asString() == "a\nb");
    CHECK(Value::Parse(R"("\u4e2d\u6587")", &error).asString() == "中文");
    CHECK(Value::Parse(R"("\uD83D\uDE00")", &error).asString() == "😀");
    CHECK(Value::Parse(R"("slash\/quote\"")", &error).asString() == "slash/quote\"");
    CHECK(error.empty());
}

void TestParseErrors()
{
    std::string error;
    CHECK(Value::Parse("{", &error).isNull());
    CHECK(!error.empty());
    error.clear();
    CHECK(Value::Parse(R"({"a": 1,})", &error).isNull());
    error.clear();
    CHECK(Value::Parse(R"([1, 2)", &error).isNull());
    error.clear();
    CHECK(Value::Parse(R"("unterminated)", &error).isNull());
    error.clear();
    CHECK(Value::Parse(R"("\q")", &error).isNull());
    error.clear();
    CHECK(Value::Parse(R"("\u12G4")", &error).isNull());
    error.clear();
    CHECK(Value::Parse(R"("\uD800")", &error).isNull());
    error.clear();
    CHECK(Value::Parse("tru", &error).isNull());
    error.clear();
    CHECK(Value::Parse("42 extra", &error).isNull());
    error.clear();
    CHECK(Value::Parse("", &error).isNull());
}

void TestParseDepthLimit()
{
    // 超过 32 层的嵌套应被拒绝，防止恶意输入耗尽栈
    std::string deep;
    for (int i = 0; i < 40; ++i)
    {
        deep += "[";
    }
    for (int i = 0; i < 40; ++i)
    {
        deep += "]";
    }
    std::string error;
    CHECK(Value::Parse(deep, &error).isNull());
    CHECK(!error.empty());
}

void TestDump()
{
    json::Object object;
    object["z"] = Value(1);
    object["a"] = Value("x\"y\n");
    object["m"] = Value(json::Array{Value(true), Value(nullptr), Value("中文")});
    const Value value(std::move(object));
    CHECK(value.dump() == R"({"a":"x\"y\n","m":[true,null,"中文"],"z":1})");

    CHECK(Value(3.5).dump() == "3.5");
    CHECK(Value(42).dump() == "42");
    CHECK(Value(-1).dump() == "-1");
    CHECK(Value("\x01").dump() == R"("\u0001")");
}

void TestBuildAndAccessors()
{
    Value response;
    CHECK(response.isNull());
    response["run_id"] = Value("r-1");
    response["status"] = Value("accepted");
    response["count"] = Value(2);
    CHECK(response.isObject());
    CHECK(response.contains("run_id"));
    CHECK(response["run_id"].asString() == "r-1");
    CHECK(response.dump() == R"({"count":2,"run_id":"r-1","status":"accepted"})");

    Value list = Value::MakeArray();
    list.push(Value(1));
    list.push(Value(2));
    CHECK(list.size() == 2);
    CHECK(list.at(0).asInt() == 1);

    // 访问器回退值
    CHECK(response["missing"].asInt(99) == 99);
    CHECK(response["missing"].asString("none") == "none");
}

void TestRoundTrip()
{
    const std::string source = R"({"a":[1,2,{"b":"中"}],"c":null,"d":-1.5})";
    const Value parsed = Value::Parse(source, nullptr);
    const Value reparsed = Value::Parse(parsed.dump(), nullptr);
    CHECK(reparsed.dump() == parsed.dump());
}

void TestDeepCopy()
{
    Value original;
    original["items"] = Value::MakeArray();
    original["items"].push(Value("first"));
    Value copy = original;
    copy["items"].push(Value("second"));
    CHECK(original["items"].size() == 1);
    CHECK(copy["items"].size() == 2);

    Value assigned;
    assigned = copy;
    assigned["extra"] = Value(true);
    CHECK(!copy.contains("extra"));
}

}  // namespace

int main()
{
    TestParseBasics();
    TestParseNumbers();
    TestParseStrings();
    TestParseErrors();
    TestParseDepthLimit();
    TestDump();
    TestBuildAndAccessors();
    TestRoundTrip();
    TestDeepCopy();
    return test::Summary("Json 单元测试");
}
