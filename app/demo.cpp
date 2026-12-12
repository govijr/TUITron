#include "demo.hpp"

namespace {
const ToolCall kEdit{"edit", "edit", "src/acp_client.cpp",
                     {{' ', "if (m.empty()) {"},
                      {'+', "  if (modes[\"availableModes\"].size() == 0)"},
                      {'+', "    term.out(\"no modes available\\n\");"},
                      {' ', "  for (const Value& x : modes[\"availableModes\"].items())"},
                      {'-', "    term.out(std::string(\"    \") + x[\"id\"].as_str() + \"\\n\");"},
                      {'+', "    term.out(\"  \" + x[\"id\"].as_str() + \"\\n\");"},
                      {' ', "}"}}};
}

std::vector<Agent::Option> DemoAgent::models() const {
  return {{"grok-4.7", "Grok 4.7"}, {"grok-4.7-build-fast", "Grok 4.7 Fast"}, {"grok-4.6", "Grok 4.6"}, {"grok-4.5", "Grok 4.5"}};
}

void DemoAgent::say(const std::string& text) {
  for (size_t i = 0; i < text.size();) {
    size_t end = text.find(' ', i);
    end = end == std::string::npos ? text.size() : end + 1;
    then(0.035, [word = text.substr(i, end - i)](Screen& s) { s.text(word); });
    i = end;
  }
}

void DemoAgent::tool(ToolCall call, ToolResult result) {
  then(0.35, [call](Screen& s) { s.tool_start(call); });
  then(result.seconds, [id = call.id, result](Screen& s) { s.tool_end(id, result); });
}

void DemoAgent::finish(long used) {
  used_ += used;
  then(0.2, [n = used_](Screen& s) {
    s.context(n, 256000);
    s.turn_end("");
  });
}

void DemoAgent::start(double now) { due_ = now + (steps_.empty() ? 0 : steps_.front().delay); }

void DemoAgent::submit(const std::string&, double now) {
  steps_.clear();
  waiting_ = false;
  then(0.9, [n = used_](Screen& s) { s.context(n, 256000); });
  say("I'll look at how `/mode` gets its list.");
  tool({"r1", "read", "src/acp_client.cpp", {}}, {false, 0.4, "636 lines"});
  tool({"r2", "read", "src/acp.hpp", {}}, {false, 0.3, "28 lines"});
  tool({"s1", "search", "availableModes", {}}, {false, 0.6, "src/acp_client.cpp:612\ntests/e2e/mock_acp_agent.py:30"});
  tool({"t1", "run", "ctest --test-dir build --output-on-failure", {}},
       {true, 1.8, "1/2 core ..... passed\n2/2 cli ...... failed\n\n/mode printed nothing for an agent without modes"});
  say("**Found it.** When the agent has no modes, the list is empty and the loop prints nothing. "
      "The fix is to check for that first:\n\n- say `no modes available`\n- keep the list as it is otherwise");
  then(0.5, [](Screen& s) { s.tool_start(kEdit); });
  if (always_) {
    then(0.1, [](Screen& s) { s.tool_end("edit", {false, 0.1, ""}); });
    say("`/mode` now always answers. This is a demo, so no file was changed.");
    finish(21800);
  } else {
    then(0, [this](Screen& s) {
      waiting_ = true;
      s.approve("edit", "edits to files in this folder");
    });
  }
  start(now);
}

void DemoAgent::answer(Answer a, const std::string& feedback, double now) {
  if (!waiting_) return;
  waiting_ = false;
  always_ = always_ || a == Answer::Always;
  steps_.clear();
  if (a == Answer::Deny) {
    then(0.1, [](Screen& s) { s.tool_end("edit", {true, 0, "denied"}); });
    say(feedback.empty() ? "OK, I'll leave the file as it is." : "OK, I won't make that edit. I'd use your feedback to try again.");
  } else {
    then(0.2, [](Screen& s) { s.tool_end("edit", {false, 0.1, ""}); });
    tool({"t2", "run", "ctest --test-dir build --output-on-failure", {}},
         {false, 1.6, "1/2 core ..... passed\n2/2 cli ...... passed"});
    say("`/mode` now always answers:\n\n```\n› /mode\nno modes available\n```\n\nThis is a demo, so no file was changed.");
  }
  finish(21800);
  start(now);
}

void DemoAgent::cancel(Screen& s) {
  steps_.clear();
  waiting_ = false;
  s.turn_end("stopped");
}

double DemoAgent::tick(Screen& s, double now) {
  while (!steps_.empty() && now >= due_) {
    Step step = std::move(steps_.front());
    steps_.pop_front();
    step.run(s);
    if (steps_.empty()) return -1;
    due_ = std::max(due_, now - 0.1) + steps_.front().delay;
  }
  return steps_.empty() ? -1 : due_ - now;
}
