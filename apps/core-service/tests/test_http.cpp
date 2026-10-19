/**
 * @file test_http.cpp
 * @brief HTTP 模块单元测试：请求解析、响应序列化与路由
 */
#include <string>

#include "TestSupport.h"
#include "http/HttpRequest.h"
#include "http/HttpResponse.h"
#include "http/Router.h"

namespace
{

void TestParseRequest()
{
    http::HttpRequest request;
    std::string error;
    const std::string raw =
        "POST /v1/conversations?limit=10 HTTP/1.1\r\nHost: example\r\nContent-Type: application/json\r\n"
        "Content-Length: 16\r\n\r\n{\"message\":\"hi\"}";
    CHECK(request.Parse(raw, &error));
    CHECK(request.method() == "POST");
    CHECK(request.path() == "/v1/conversations");
    CHECK(request.QueryParam("limit") == "10");
    CHECK(request.QueryParam("missing").empty());
    CHECK(request.Header("content-type") == "application/json");
    CHECK(request.Header("CONTENT-LENGTH") == "16");
    CHECK(request.body() == "{\"message\":\"hi\"}");
}

void TestPathDecoding()
{
    http::HttpRequest request;
    std::string error;
    CHECK(request.Parse("GET /v1/conversations/a%20b/c?q=%E4%B8%AD+1 HTTP/1.1\r\nHost: x\r\n\r\n", &error));
    CHECK(request.path() == "/v1/conversations/a b/c");
    CHECK(request.QueryParam("q") == "中 1");
}

void TestParseErrors()
{
    http::HttpRequest request;
    std::string error;
    CHECK(!request.Parse("GARBAGE", &error));
    error.clear();
    CHECK(!request.Parse("GET /x HTTP/2.0\r\nHost: a\r\n\r\n", &error));
    error.clear();
    CHECK(!request.Parse("POST /x HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", &error));
    error.clear();
    CHECK(!request.Parse("POST /x HTTP/1.1\r\nContent-Length: abc\r\n\r\n", &error));
    error.clear();
    CHECK(!request.Parse("POST /x HTTP/1.1\r\nContent-Length: 5\r\n\r\nabc", &error));
}

void TestResponseSerialize()
{
    http::HttpResponse response;
    response.SetStatus(201);
    response.SetJsonBody(json::Value("ok"));
    const std::string raw = response.Serialize();
    CHECK(raw.find("HTTP/1.1 201 Created\r\n") == 0);
    CHECK(raw.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos);
    CHECK(raw.find("Content-Length: 4\r\n") != std::string::npos);
    CHECK(raw.find("Connection: close\r\n") != std::string::npos);
    CHECK(raw.find("\r\n\r\n\"ok\"") != std::string::npos);

    // 同头重复设置应覆盖而非追加
    http::HttpResponse overwritten;
    overwritten.SetHeader("X-A", "1");
    overwritten.SetHeader("x-a", "2");
    CHECK(overwritten.Header("X-A") == "2");
}

http::HttpResponse Echo(const http::HttpRequest& request, const http::RouteParams& params)
{
    json::Object body;
    body["path"] = json::Value(request.path());
    body["id"] = json::Value(params.count("conversation_id") > 0 ? params.at("conversation_id") : "");
    http::HttpResponse response;
    response.SetJsonBody(json::Value(std::move(body)));
    return response;
}

void TestRouter()
{
    http::Router router;
    router.Add("GET", "/healthz", Echo);
    router.Add("GET", "/v1/conversations/{conversation_id}/messages", Echo);

    http::HttpRequest health;
    health.Parse("GET /healthz HTTP/1.1\r\nHost: x\r\n\r\n", nullptr);
    http::HttpHandler handler;
    http::RouteParams params;
    CHECK(router.Dispatch(health, &handler, &params));

    http::HttpRequest messages;
    messages.Parse("GET /v1/conversations/abc-123/messages HTTP/1.1\r\nHost: x\r\n\r\n", nullptr);
    CHECK(router.Dispatch(messages, &handler, &params));
    CHECK(params["conversation_id"] == "abc-123");
    const http::HttpResponse response = handler(messages, params);
    CHECK(response.Serialize().find("\"id\":\"abc-123\"") != std::string::npos);

    // 方法不匹配与未知路径均视为未命中
    http::HttpRequest wrong_method;
    wrong_method.Parse("POST /healthz HTTP/1.1\r\nHost: x\r\n\r\n", nullptr);
    CHECK(!router.Dispatch(wrong_method, &handler, &params));

    http::HttpRequest unknown;
    unknown.Parse("GET /nope HTTP/1.1\r\nHost: x\r\n\r\n", nullptr);
    CHECK(!router.Dispatch(unknown, &handler, &params));

    // 段数不匹配
    http::HttpRequest wrong_depth;
    wrong_depth.Parse("GET /v1/conversations/abc HTTP/1.1\r\nHost: x\r\n\r\n", nullptr);
    CHECK(!router.Dispatch(wrong_depth, &handler, &params));
}

}  // namespace

int main()
{
    TestParseRequest();
    TestPathDecoding();
    TestParseErrors();
    TestResponseSerialize();
    TestRouter();
    return test::Summary("HTTP 模块单元测试");
}
