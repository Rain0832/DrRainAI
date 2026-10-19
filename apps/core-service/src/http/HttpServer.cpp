/**
 * @file HttpServer.cpp
 * @brief 极简 HTTP/1.1 服务器实现
 */
#include "http/HttpServer.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <thread>

namespace http
{

namespace
{

constexpr int kBacklog = 64;
constexpr size_t kMaxRequestBytes = 128 * 1024 + 16 * 1024;
constexpr size_t kMaxHeaderBytes = 16 * 1024;

int CreateListener(const std::string& listen_addr)
{
    const size_t separator = listen_addr.rfind(':');
    if (separator == std::string::npos)
    {
        return -1;
    }
    const std::string host = listen_addr.substr(0, separator);
    const int port = std::atoi(listen_addr.c_str() + separator + 1);

    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
    {
        return -1;
    }
    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
    {
        close(fd);
        return -1;
    }
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
    {
        close(fd);
        return -1;
    }
    if (listen(fd, kBacklog) < 0)
    {
        close(fd);
        return -1;
    }
    return fd;
}

/// 从已接收的头部块中解析 Content-Length（大小写不敏感）；缺省为 0
size_t ContentLengthOf(const std::string& raw, size_t header_end)
{
    size_t pos = raw.find("\r\n");
    if (pos == std::string::npos)
    {
        return 0;
    }
    pos += 2;
    while (pos < header_end)
    {
        const size_t line_end = raw.find("\r\n", pos);
        if (line_end == std::string::npos || line_end > header_end)
        {
            break;
        }
        const std::string line = raw.substr(pos, line_end - pos);
        pos = line_end + 2;
        const size_t colon = line.find(':');
        if (colon == std::string::npos)
        {
            continue;
        }
        std::string name = line.substr(0, colon);
        for (char& c : name)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (name == "content-length")
        {
            return static_cast<size_t>(std::strtoul(line.c_str() + colon + 1, nullptr, 10));
        }
    }
    return 0;
}

/// 构造最小 problem JSON（服务器兜底错误用）
HttpResponse MinimalProblem(int status, const std::string& code, const std::string& title)
{
    HttpResponse response;
    response.SetStatus(status);
    json::Object body;
    body["type"] = json::Value("about:blank");
    body["title"] = json::Value(title);
    body["status"] = json::Value(status);
    body["code"] = json::Value(code);
    body["request_id"] = json::Value("");
    response.SetBody("application/problem+json; charset=utf-8", json::Value(std::move(body)).dump());
    return response;
}

}  // namespace

void HttpServer::Run(const std::string& listen_addr)
{
    const int listen_fd = CreateListener(listen_addr);
    if (listen_fd < 0)
    {
        throw std::runtime_error("无法监听 " + listen_addr);
    }

    for (;;)
    {
        const int client_fd = accept(listen_fd, nullptr, nullptr);
        if (client_fd < 0)
        {
            continue;
        }
        // 一连接一线程；请求量由 Gateway 控制，骨架阶段足够且易读
        std::thread([this, client_fd]() {
            HandleConnection(client_fd);
            close(client_fd);
        }).detach();
    }
}

void HttpServer::HandleConnection(int client_fd)
{
    // 读写超时，防止半开连接占用线程
    struct timeval timeout
    {
        5, 0
    };
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    // 先收满头部，再按 Content-Length 收满请求体
    std::string raw;
    char buffer[4096];
    size_t header_end = std::string::npos;
    size_t content_length = 0;
    while (raw.size() < kMaxRequestBytes)
    {
        if (header_end == std::string::npos)
        {
            header_end = raw.find("\r\n\r\n");
            if (header_end != std::string::npos)
            {
                if (header_end > kMaxHeaderBytes)
                {
                    return;
                }
                content_length = ContentLengthOf(raw, header_end);
                if (content_length > kMaxRequestBytes)
                {
                    return;
                }
            }
        }
        if (header_end != std::string::npos && raw.size() >= header_end + 4 + content_length)
        {
            break;
        }
        const ssize_t received = recv(client_fd, buffer, sizeof(buffer), 0);
        if (received <= 0)
        {
            return;
        }
        raw.append(buffer, static_cast<size_t>(received));
    }

    HttpResponse response;
    try
    {
        HttpRequest request;
        std::string error;
        if (!request.Parse(raw, &error))
        {
            response = MinimalProblem(400, "INVALID_REQUEST", error);
        }
        else
        {
            HttpHandler handler;
            RouteParams params;
            if (!router_.Dispatch(request, &handler, &params))
            {
                response = fallback_ != nullptr ? fallback_(request, params) : MinimalProblem(404, "NOT_FOUND", "Not Found");
            }
            else
            {
                response = handler(request, params);
            }
        }
    }
    catch (const std::exception&)
    {
        response = MinimalProblem(500, "INTERNAL", "Internal server error");
    }

    const std::string serialized = response.Serialize();
    size_t sent = 0;
    while (sent < serialized.size())
    {
        const ssize_t n = send(client_fd, serialized.data() + sent, serialized.size() - sent, 0);
        if (n <= 0)
        {
            return;
        }
        sent += static_cast<size_t>(n);
    }
}

}  // namespace http
