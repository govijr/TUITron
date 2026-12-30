// Agents: the app's side (host/agent.cpp) and the MCP server an agent starts (host/mcp.cpp), over a real socket,
// with a made-up app in place of the window.
#if !defined(_WIN32)
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "agent.hpp"
#include "keys.hpp"

using namespace tuihost;
using tuitron::wire::Value;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static void key_tests() {
  auto k = parse_keys("cmd+shift+g");
  CHECK(k && k->cmd && k->shift && !k->ctrl && k->key == "g");
  k = parse_keys("G");
  CHECK(k && k->shift && k->key == "g");
  k = parse_keys("ctrl+C");
  CHECK(k && k->ctrl && !k->shift && k->key == "c");
  k = parse_keys("Return");
  CHECK(k && k->key == "enter" && !k->modified());
  k = parse_keys("alt+plus");
  CHECK(k && k->alt && k->key == "+");
  CHECK(parse_keys("f12") && parse_keys("cmd+f1") && parse_keys("/"));
  for (const char* bad : {"", "+", "cmd+", "cmd", "hello", "f0", "f13", "hyper+a", "a+b", "\x1b", "é"}) CHECK(!parse_keys(bad));
}

// A made-up app: a line of text, which typing adds to.
struct Fake {
  std::string line = "ready";
  int asked = 0;
  bool allow = true;
  std::string asked_name;
  Agents agents;
  std::atomic<bool> stop{false};

  explicit Fake(bool yes)
      : allow(yes),
        agents({[this](const std::string& name) {
                  ++asked, asked_name = name;
                  return allow;
                },
                [this](const std::string& tool, const Value& args) { return call(tool, args); }},
               [] {}) {}
  Value call(const std::string& tool, const Value& args) {
    if (tool == "read_screen") return Value::object().set("screen", line + "\n").set("title", "Fake").set("cols", 80).set("rows", 1);
    if (tool == "type_text") line += args.str("text");
    if (tool == "list_commands") return Value::object().set("commands", Value::array({Value::object().set("id", "go").set("menu", "File").set("title", "Go")}));
    if (tool == "click") return Value::object().set("error", "no mouse");
    return Value::object();
  }
};

static Value request(int id, const char* method, Value params) {
  return Value::object().set("jsonrpc", "2.0").set("id", id).set("method", method).set("params", std::move(params));
}
static Value tool(int id, const char* name, Value args = Value::object()) {
  return request(id, "tools/call", Value::object().set("name", name).set("arguments", std::move(args)));
}
static Value hello(const char* name) {
  return request(0, "initialize", Value::object().set("protocolVersion", "2025-06-18").set("clientInfo", Value::object().set("name", name)));
}

// Sends the requests to an MCP server, running the app's side meanwhile, and returns the answers.
static std::vector<Value> talk(Fake* app, const std::string& path, const std::vector<Value>& requests) {
  std::stringstream in, out;
  for (const auto& r : requests) in << tuitron::wire::dump(r) << "\n";
  std::atomic<bool> done{false};
  std::thread server([&] {
    run_mcp("Fake", "1.0", path, in, out);
    done = true;
  });
  while (!done) {
    if (app) app->agents.pump();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  server.join();
  std::vector<Value> answers;
  for (std::string line; std::getline(out, line);) {
    Value v;
    CHECK(tuitron::wire::parse(line, v));
    answers.push_back(std::move(v));
  }
  CHECK(answers.size() == requests.size());
  answers.resize(requests.size());
  return answers;
}

static bool failed(const Value& answer) {
  const Value* r = answer.get("result");
  return !r || r->flag("isError");
}
static bool says(const Value& answer, const char* text) { return tuitron::wire::dump(answer).find(text) != std::string::npos; }

int main() {
  key_tests();

#if defined(_WIN32)
  const std::string path = agent_socket("com.example.fake-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
#else
  std::string tmpl = "/tmp/tuitron-agent-XXXXXX";  // short: a socket's path can't be long
  CHECK(mkdtemp(tmpl.data()) != nullptr);
  const std::string path = tmpl + "/run/com.example.fake.sock";
#endif
  std::string error;

  // Nobody home.
  auto a = talk(nullptr, path, {hello("Test Agent"), request(1, "tools/list", Value::object()), tool(2, "read_screen"), request(3, "nonsense", Value::object())});
  CHECK(a[0].get("result") && a[0].get("result")->str("protocolVersion") == "2025-06-18");
  for (const char* t : {"read_screen", "press_keys", "type_text", "click", "wait_for", "list_commands", "run_command"}) CHECK(says(a[1], t));
  CHECK(failed(a[2]) && says(a[2], "isn't open"));
  CHECK(a[3].get("error") != nullptr);

  {
    Fake app(true);
    CHECK(app.agents.listen(path, error));
#if !defined(_WIN32)
    struct stat st{};
    CHECK(stat((tmpl + "/run").c_str(), &st) == 0 && (st.st_mode & 0777) == 0700);
    CHECK(stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
#endif
    Fake second(true);
    CHECK(!second.agents.listen(path, error));  // and it leaves the first one's socket alone

    a = talk(&app, path, {hello("Test\nAgent"), tool(1, "read_screen"), tool(2, "type_text", Value::object().set("text", " steady")),
                          tool(3, "list_commands"), tool(4, "click"), tool(5, "wait_for", Value::object().set("text", "steady")),
                          tool(6, "wait_for", Value::object().set("text", "never").set("timeout_seconds", 0.2)), tool(7, "nonsense")});
    CHECK(app.asked == 1 && app.asked_name == "TestAgent");  // once for a connection, and on one line
    CHECK(!failed(a[1]) && says(a[1], "ready"));
    CHECK(!failed(a[2]) && says(a[2], "ready steady"));
    CHECK(says(a[3], "go: File > Go"));
    CHECK(failed(a[4]) && says(a[4], "no mouse"));
    CHECK(!failed(a[5]) && failed(a[6]) && failed(a[7]));

    // The agent has gone, and a new one is asked about again.
    for (int i = 0; i < 200 && app.agents.connected(); ++i) app.agents.pump(), std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(!app.agents.connected());
    talk(&app, path, {hello("Another"), tool(1, "read_screen")});
    CHECK(app.asked == 2 && app.asked_name == "Another");
  }
#if !defined(_WIN32)
  CHECK(!std::filesystem::exists(path));
#endif

  {
    // Refused: nothing happens, and it isn't asked again, by this agent or by one that connects anew.
    Fake app(false);
    CHECK(app.agents.listen(path, error));
    a = talk(&app, path, {hello("Pushy"), tool(1, "type_text", Value::object().set("text", "x")), tool(2, "read_screen")});
    CHECK(failed(a[1]) && failed(a[2]) && !says(a[2], "ready"));
    a = talk(&app, path, {hello("Pushy again"), tool(1, "read_screen")});
    CHECK(failed(a[1]) && app.asked == 1 && app.line == "ready" && !app.agents.connected());
  }

#if !defined(_WIN32)
  {
    // Disconnected by the user: the next call has to ask again.
    Fake app(true);
    CHECK(app.agents.listen(path, error));
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strcpy(addr.sun_path, path.c_str());
    CHECK(connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) == 0);
    const std::string call = "not json\n{\"t\":\"call\",\"id\":1,\"tool\":\"read_screen\"}\n";
    CHECK(write(fd, call.data(), call.size()) == static_cast<ssize_t>(call.size()));
    for (int i = 0; i < 200 && !app.agents.connected(); ++i) app.agents.pump(), std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(app.agents.connected());
    app.agents.disconnect();
    CHECK(!app.agents.connected());
    char buf[4096];
    while (read(fd, buf, sizeof buf) > 0) {
    }
    close(fd);
    talk(&app, path, {hello("Back"), tool(1, "read_screen")});
    CHECK(app.asked == 2);
  }

  std::filesystem::remove_all(tmpl);
#endif
  std::printf(failures ? "%d failed\n" : "all passed\n", failures);
  return failures != 0;
}
