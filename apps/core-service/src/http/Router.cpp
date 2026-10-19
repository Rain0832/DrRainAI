/**
 * @file Router.cpp
 * @brief 简单路径路由实现
 */
#include "http/Router.h"

namespace http
{

void Router::Add(const std::string& method, const std::string& pattern, HttpHandler handler)
{
    Route route;
    route.method = method;
    route.segments = SplitPath(pattern);
    route.handler = std::move(handler);
    routes_.push_back(std::move(route));
}

bool Router::Dispatch(const HttpRequest& request, HttpHandler* handler, RouteParams* params) const
{
    const std::vector<std::string> segments = SplitPath(request.path());
    for (const Route& route : routes_)
    {
        if (route.method != request.method())
        {
            continue;
        }
        RouteParams matched;
        if (MatchSegments(route, segments, &matched))
        {
            *handler = route.handler;
            *params = std::move(matched);
            return true;
        }
    }
    return false;
}

std::vector<std::string> Router::SplitPath(const std::string& path)
{
    std::vector<std::string> segments;
    size_t pos = 0;
    while (pos <= path.size())
    {
        const size_t slash = path.find('/', pos);
        const std::string segment = slash == std::string::npos ? path.substr(pos) : path.substr(pos, slash - pos);
        if (!segment.empty())
        {
            segments.push_back(segment);
        }
        if (slash == std::string::npos)
        {
            break;
        }
        pos = slash + 1;
    }
    return segments;
}

bool Router::MatchSegments(const Route& route, const std::vector<std::string>& segments, RouteParams* params)
{
    if (route.segments.size() != segments.size())
    {
        return false;
    }
    for (size_t i = 0; i < route.segments.size(); ++i)
    {
        const std::string& pattern = route.segments[i];
        if (pattern.size() >= 2 && pattern.front() == '{' && pattern.back() == '}')
        {
            (*params)[pattern.substr(1, pattern.size() - 2)] = segments[i];
            continue;
        }
        if (pattern != segments[i])
        {
            params->clear();
            return false;
        }
    }
    return true;
}

}  // namespace http
