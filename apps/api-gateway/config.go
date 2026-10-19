package main

import (
	"os"
	"strings"
)

type config struct {
	Listen         string
	CoreURL        string
	AgentURL       string
	AllowedOrigins []string
}

func envOr(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
}

func loadConfig() config {
	origins := envOr("GATEWAY_ALLOWED_ORIGINS", "http://localhost:5173,http://127.0.0.1:5173")
	allowed := make([]string, 0, 2)
	for _, origin := range strings.Split(origins, ",") {
		if trimmed := strings.TrimSpace(origin); trimmed != "" {
			allowed = append(allowed, trimmed)
		}
	}
	return config{
		Listen:         envOr("GATEWAY_LISTEN", "127.0.0.1:8080"),
		CoreURL:        envOr("GATEWAY_CORE_URL", "http://127.0.0.1:8081"),
		AgentURL:       envOr("GATEWAY_AGENT_URL", "http://127.0.0.1:8082"),
		AllowedOrigins: allowed,
	}
}
