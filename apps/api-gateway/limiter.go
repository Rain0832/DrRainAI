package main

import (
	"sync"
	"time"
)

// rateLimiter 固定窗口限流（单实例内存态；多实例部署需替换为共享存储）。
type rateLimiter struct {
	mu        sync.Mutex
	windows   map[string]*rateWindow
	limit     int
	period    time.Duration
	lastSweep time.Time
}

type rateWindow struct {
	count int
	reset time.Time
}

func newRateLimiter(limit int, period time.Duration) *rateLimiter {
	return &rateLimiter{windows: make(map[string]*rateWindow), limit: limit, period: period, lastSweep: time.Now()}
}

// allow 记录一次访问；超过窗口额度返回 false。
func (l *rateLimiter) allow(key string) bool {
	now := time.Now()
	l.mu.Lock()
	defer l.mu.Unlock()
	if now.Sub(l.lastSweep) > l.period {
		for k, window := range l.windows {
			if now.After(window.reset) {
				delete(l.windows, k)
			}
		}
		l.lastSweep = now
	}
	window, ok := l.windows[key]
	if !ok || now.After(window.reset) {
		l.windows[key] = &rateWindow{count: 1, reset: now.Add(l.period)}
		return true
	}
	window.count++
	return window.count <= l.limit
}
