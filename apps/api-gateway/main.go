package main

import (
	"log"
	"net/http"
	"time"
)

func (a *app) routes() http.Handler {
	mux := http.NewServeMux()
	mux.Handle("GET /healthz", healthHandler(healthClient(), a.cfg))
	mux.HandleFunc("POST /v1/auth/login", a.handleLogin)
	mux.HandleFunc("POST /v1/auth/logout", a.handleLogout)
	mux.HandleFunc("GET /v1/auth/me", a.handleMe)
	mux.HandleFunc("GET /v1/conversations", a.handleListConversations)
	mux.HandleFunc("POST /v1/conversations", a.handleCreateConversation)
	mux.HandleFunc("GET /v1/conversations/{conversation_id}/messages", a.handleListMessages)
	mux.HandleFunc("POST /v1/conversations/{conversation_id}/runs", a.handleCreateRun)
	mux.HandleFunc("POST /v1/runs/{run_id}/cancel", a.handleCancelRun)
	mux.HandleFunc("GET /v1/runs/{run_id}/events", a.handleRunEvents)
	return withRequestID(mux)
}

func main() {
	cfg := loadConfig()
	srv := &http.Server{
		Addr:              cfg.Listen,
		Handler:           newApp(cfg).routes(),
		ReadHeaderTimeout: 5 * time.Second,
	}
	log.Printf("gateway listening on %s (core=%s agent=%s)", cfg.Listen, cfg.CoreURL, cfg.AgentURL)
	if err := srv.ListenAndServe(); err != nil {
		log.Fatal(err)
	}
}
