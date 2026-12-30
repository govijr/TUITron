// Package native gives terminal programs running in AXTUI Desktop native desktop features (docs/native-api.md).
//
//	app := native.Connect()
//	app.Send("menu", native.M{"menus": []native.M{{"title": "File", "items": []native.M{{"id": "open", "title": "Open…", "key": "cmd+o"}}}}})
//	for m := range app.Events { … }  // m["t"] is "menu", "notify", "setting" or "close"
//
// In any other terminal Connect still returns an App: Available is false, its calls do nothing, and Events is closed.
package native

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"strconv"
	"sync"
	"syscall"
	"time"
)

// M is a message, or an object in one.
type M = map[string]any

// App is the window a program runs in.
type App struct {
	// Events has what the user does. Keep reading it: when 64 are waiting, newer ones are dropped.
	Events <-chan M

	mu       sync.Mutex
	file     *os.File
	features map[string]bool
	waiting  map[string]chan M
	next     int
}

// Connect connects to the window, or returns an App whose calls do nothing. Call it once, early on.
func Connect() *App {
	events := make(chan M, 64)
	app := &App{Events: events, waiting: map[string]chan M{}}
	fd, err := strconv.Atoi(os.Getenv("AXTUI_DIRECT"))
	os.Unsetenv("AXTUI_DIRECT") // so programs this one starts don't use it too
	if err != nil || fd < 3 {
		close(events)
		return app
	}
	syscall.CloseOnExec(fd)
	file := os.NewFile(uintptr(fd), "axtui")
	ready := make(chan struct{})
	go app.read(file, events, ready)
	if _, err := file.WriteString("{\"t\":\"hello\",\"version\":1,\"draw\":false}\n"); err != nil {
		return app
	}
	select {
	case <-ready:
	case <-time.After(2 * time.Second):
	}
	return app
}

// Available says whether the window is there.
func (a *App) Available() bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	return a.file != nil
}

// Send sends any message: "menu", "badge", "progress", "notify", "settings", "window"… It returns false if this window
// doesn't act on it.
func (a *App) Send(t string, fields M) bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	if a.file == nil || !a.features[t] {
		return false
	}
	m := M{}
	for k, v := range fields {
		m[k] = v
	}
	m["t"] = t
	line, err := json.Marshal(m)
	if err != nil {
		return false
	}
	_, err = a.file.Write(append(line, '\n'))
	return err == nil
}

// Dialog asks for a file and waits. kind is "open", "save" or "folder". No paths means the user chose none.
func (a *App) Dialog(kind string, options M) ([]string, error) {
	answer := make(chan M, 1)
	a.mu.Lock()
	a.next++
	id := fmt.Sprintf("dialog-%d", a.next)
	a.waiting[id] = answer
	a.mu.Unlock()
	m := M{"id": id, "kind": kind}
	for k, v := range options {
		m[k] = v
	}
	if !a.Send("dialog", m) {
		return nil, nil
	}
	reply := <-answer
	if e, _ := reply["error"].(string); e != "" {
		return nil, errors.New(e)
	}
	var paths []string
	list, _ := reply["paths"].([]any)
	for _, p := range list {
		if s, ok := p.(string); ok {
			paths = append(paths, s)
		}
	}
	return paths, nil
}

func (a *App) read(file *os.File, events chan M, ready chan struct{}) {
	defer close(events)
	lines := bufio.NewScanner(file)
	lines.Buffer(nil, 16<<20)
	for lines.Scan() {
		var m M
		if json.Unmarshal(lines.Bytes(), &m) != nil {
			continue
		}
		switch t, _ := m["t"].(string); t {
		case "hello":
			a.mu.Lock()
			first := a.file == nil
			a.file, a.features = file, map[string]bool{}
			names, _ := m["features"].([]any)
			for _, n := range names {
				if s, ok := n.(string); ok {
					a.features[s] = true
				}
			}
			a.mu.Unlock()
			if first {
				close(ready)
			}
		case "dialog":
			id, _ := m["id"].(string)
			a.mu.Lock()
			if answer := a.waiting[id]; answer != nil {
				answer <- m
				delete(a.waiting, id)
			}
			a.mu.Unlock()
		case "menu", "notify", "setting", "close":
			select {
			case events <- m:
			default:
			}
		}
	}
	a.mu.Lock()
	a.file = nil
	for id, answer := range a.waiting {
		answer <- M{}
		delete(a.waiting, id)
	}
	a.mu.Unlock()
}
