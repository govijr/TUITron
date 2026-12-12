// What the interface needs from an agent. It follows ax's Frontend, so ax can fit behind it.
#pragma once
#include <string>
#include <vector>

struct DiffLine {
  char kind;  // ' ', '+' or '-', as in ax
  std::string text;
};

struct ToolCall {
  std::string id, verb, target;  // such as "read" and "src/main.cpp"
  std::vector<DiffLine> diff;
};

struct ToolResult {
  bool failed = false;
  double seconds = 0;
  std::string output;
};

// What the agent reports. Call these on the UI thread; other threads use View::post().
class Screen {
 public:
  virtual ~Screen() = default;
  virtual void text(const std::string& delta) = 0;
  virtual void tool_start(const ToolCall& call) = 0;
  virtual void approve(const std::string& id, const std::string& always) = 0;  // always: "" if not offered
  virtual void tool_end(const std::string& id, const ToolResult& result) = 0;
  virtual void context(long used, long size) = 0;  // never called if the agent doesn't say
  virtual void turn_end(const std::string& why) = 0;  // "" if it finished normally
};

enum class Answer { Allow, Always, Deny };

class Agent {
 public:
  struct Option { std::string id, name; };
  virtual ~Agent() = default;
  virtual std::string name() const = 0;
  virtual std::vector<Option> models() const = 0;
  virtual std::vector<Option> modes() const = 0;
  virtual std::string model() const = 0;
  virtual std::string mode() const = 0;
  virtual void set_model(const std::string& id) = 0;
  virtual void set_mode(const std::string& id) = 0;
  virtual void submit(const std::string& prompt, double now) = 0;
  virtual void answer(Answer a, const std::string& feedback, double now) = 0;
  virtual void cancel(Screen& s) = 0;
  // Does what is due, and returns the seconds until there is more, or a negative number.
  virtual double tick(Screen& s, double now) = 0;
};
