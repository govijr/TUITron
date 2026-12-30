#include "agent.hpp"

#include <cstdlib>
#include <map>
#include <utility>

#include "endpoint.hpp"
#if defined(_WIN32)
#include "win.hpp"
#endif

namespace tuihost {

using tuitron::wire::Value;

namespace {
constexpr int kMostAgents = 8;

// Shown to the user in a dialog: short, on one line, and valid text.
std::string shown_name(const std::string& given) {
  std::string out;
  for (char c : given)
    if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
  if (out.size() > 60) {
    size_t end = 60;
    while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xc0) == 0x80) --end;  // not in the middle of a character
    out.resize(end);
  }
  return out;
}
}  // namespace

std::string agent_socket(const std::string& app_id) {
#if defined(_WIN32)
  // Pipes have no folders to keep them apart, so the user is in the name.
  const std::string user = user_of(GetCurrentProcess());
  return user.empty() ? std::string() : "\\\\.\\pipe\\tuitron-agent-" + user + "-" + app_id;
#else
  const char* home = std::getenv("HOME");
  return home && *home ? std::string(home) + "/.tuitron/run/" + app_id + ".sock" : std::string();
#endif
}

struct Agents::Shared {
  struct Client {
    tuitron::wire::Lines lines{1 << 20};
    std::string name = "An agent";
    bool approved = false;
  };
  explicit Shared(std::function<void()> wake) : endpoint(std::move(wake)) {}
  Endpoint endpoint;
  std::map<int, Client> clients;
  bool refused = false;  // the user said no, so nobody asks again until the app restarts
};

Agents::Agents(App app, std::function<void()> wake) : s_(std::make_unique<Shared>(std::move(wake))), app_(std::move(app)) {}
Agents::~Agents() = default;

bool Agents::listen(const std::string& path, std::string& error) { return s_->endpoint.listen(path, kMostAgents, error); }

void Agents::pump() {
  for (const Endpoint::Chunk& chunk : s_->endpoint.take()) {
    if (chunk.closed) {
      s_->clients.erase(chunk.client);
      continue;
    }
    if (chunk.data.empty()) {
      s_->clients[chunk.client];
      continue;
    }
    const auto it = s_->clients.find(chunk.client);
    if (it == s_->clients.end()) continue;  // disconnected meanwhile
    Shared::Client& client = it->second;
    client.lines.feed(chunk.data.data(), chunk.data.size());
    for (std::string line; client.lines.next(line);) {
      Value m;
      if (!tuitron::wire::parse(line, m)) continue;
      if (m.type() == "hello") {
        if (const std::string name = shown_name(m.str("name")); !name.empty() && !client.approved) client.name = name;
        continue;
      }
      if (m.type() != "call") continue;
      if (!client.approved && !s_->refused) {
        client.approved = app_.approve(client.name);
        s_->refused = !client.approved;
      }
      Value result;
      if (!client.approved) {
        result = Value::object().set("error", "The user doesn't allow agents to use this app. Don't try again unless they ask you to.");
      } else {
        const Value* args = m.get("args");
        result = app_.call(m.str("tool"), args ? *args : Value::object());
      }
      s_->endpoint.send(chunk.client, tuitron::wire::dump(Value::message("result").set("id", m.num("id")).set("result", std::move(result))) + "\n");
    }
  }
}

bool Agents::connected() const {
  for (const auto& [id, c] : s_->clients)
    if (c.approved) return true;
  return false;
}

void Agents::disconnect() {
  for (const auto& [id, c] : s_->clients) s_->endpoint.close(id);
  s_->clients.clear();
}

}  // namespace tuihost
