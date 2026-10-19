package main

import (
	"encoding/json"
	"net/http"
	"time"
)

const upstreamTimeout = 2 * time.Second

type healthResponse struct {
	Service string `json:"service"`
	Status  string `json:"status"`
	Core    string `json:"core"`
	Agent   string `json:"agent"`
}

func healthClient() *http.Client {
	return &http.Client{Timeout: upstreamTimeout}
}

func upstreamStatus(client *http.Client, url string) string {
	resp, err := client.Get(url)
	if err != nil {
		return "unavailable"
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return "unavailable"
	}
	return "ok"
}

func healthHandler(client *http.Client, cfg config) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodGet {
			w.WriteHeader(http.StatusMethodNotAllowed)
			return
		}
		core := upstreamStatus(client, cfg.CoreURL+"/healthz")
		agent := upstreamStatus(client, cfg.AgentURL+"/healthz")

		resp := healthResponse{Service: "gateway", Status: "ok", Core: core, Agent: agent}
		code := http.StatusOK
		if core != "ok" || agent != "ok" {
			resp.Status = "degraded"
			code = http.StatusServiceUnavailable
		}

		w.Header().Set("Content-Type", "application/json; charset=utf-8")
		w.WriteHeader(code)
		_ = json.NewEncoder(w).Encode(resp)
	}
}
