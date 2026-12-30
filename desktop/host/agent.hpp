// Agents: other programs on this computer, such as an AI coding agent, that read an app's screen and press its keys
// (docs/agents.md). Two halves:
//   Agents    in the app: a private socket, and the user's say over who gets in
//   run_mcp   what the agent starts: an MCP server on stdin and stdout that passes calls to the socket
// Off unless tuitron.toml turns it on.
#pragma once

#include <functional>
#include <iosfwd>
#include <memory>
#include <string>

#include "tuitron/wire.hpp"

namespace tuihost {

// Where an app listens: ~/.tuitron/run/<app id>.sock, or a named pipe on Windows.
std::string agent_socket(const std::string& app_id);

class Agents {
 public:
  struct App {
    // Asks the user whether this agent may use the app. `name` is what it calls itself: not proof of anything.
    std::function<bool(const std::string& name)> approve;
    // Does what a tool asks, and returns its result: an object, with "error" if it couldn't.
    std::function<tuitron::wire::Value(const std::string& tool, const tuitron::wire::Value& args)> call;
  };

  // wake is called from the socket's thread when something arrives.
  Agents(App app, std::function<void()> wake);
  ~Agents();
  Agents(const Agents&) = delete;
  Agents& operator=(const Agents&) = delete;

  // False, with the reason, if it can't listen (another copy of the app does already, say).
  bool listen(const std::string& path, std::string& error);

  // Main thread: answers what has arrived. May ask the user, and wait for them.
  void pump();
  // Whether an agent the user let in is connected.
  bool connected() const;
  // Closes every connection. An agent that comes back has to be let in again.
  void disconnect();

 private:
  struct Shared;
  std::unique_ptr<Shared> s_;
  App app_;
};

// Serves MCP until `in` ends. The app needn't be running when this starts: each call connects if it must.
int run_mcp(const std::string& app_name, const std::string& version, const std::string& socket_path, std::istream& in, std::ostream& out);

}  // namespace tuihost
