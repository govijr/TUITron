// A scripted agent. It reads, runs and changes nothing.
#pragma once
#include <deque>
#include <functional>

#include "agent.hpp"

class DemoAgent : public Agent {
 public:
  std::string name() const override { return "Grok"; }
  std::vector<Option> models() const override;
  std::vector<Option> modes() const override { return {}; }  // like Grok: /mode must say so
  std::string model() const override { return model_; }
  std::string mode() const override { return ""; }
  void set_model(const std::string& id) override { model_ = id; }
  void set_mode(const std::string&) override {}
  void submit(const std::string& prompt, double now) override;
  void answer(Answer a, const std::string& feedback, double now) override;
  void cancel(Screen& s) override;
  double tick(Screen& s, double now) override;

 private:
  struct Step {
    double delay;  // after the previous step
    std::function<void(Screen&)> run;
  };
  void then(double delay, std::function<void(Screen&)> run) { steps_.push_back({delay, std::move(run)}); }
  void say(const std::string& text);
  void tool(ToolCall call, ToolResult result);
  void finish(long used);
  void start(double now);

  std::string model_ = "grok-4.7";
  std::deque<Step> steps_;
  double due_ = 0;
  bool waiting_ = false, always_ = false;
  long used_ = 18400;
};
