// GX's interface.
#pragma once
#include <functional>
#include <mutex>
#include <optional>

#include "agent.hpp"
#include "axtui/editor.hpp"
#include "axtui/loop.hpp"
#include "axtui/node.hpp"
#include "axtui/theme.hpp"

class View : public axtui::App, public Screen {
 public:
  struct Options {
    std::string cwd, font, label;
    bool motion = true;
    std::optional<axtui::Color> background;
  };
  View(Agent& agent, Options options);

  void resized(const axtui::TermSize& size, axtui::Terminal& term) override;
  void resize(const axtui::TermSize& size, std::optional<axtui::Color> background);
  void event(const axtui::Event& e, double now) override;
  double frame(axtui::Canvas& c, double now) override;
  bool finished() const override { return quit_; }
  void caret(float& x, float& y) const override { x = caret_x_, y = caret_y_; }

  // Runs `f` on the UI thread. Can be called from any thread, such as the agent's.
  void post(std::function<void(Screen&)> f);

  void text(const std::string& delta) override;
  void tool_start(const ToolCall& call) override;
  void approve(const std::string& id, const std::string& always) override;
  void tool_end(const std::string& id, const ToolResult& result) override;
  void context(long used, long size) override;
  void turn_end(const std::string& why) override;

  // For tests.
  const std::string& input() const { return editor_.text(); }
  const std::string& copied() const { return copied_; }
  bool running() const { return running_; }
  bool approving() const { return !approval_.empty(); }
  std::string transcript();

 private:
  struct Entry {
    enum class Kind { User, Reply, Tool, Note };
    Kind kind;
    std::string text;
    ToolCall call;
    ToolResult result;
    std::vector<std::string> ids;  // more than one when reads are grouped
    size_t open = 0;               // how many of those haven't finished
    bool expanded = false, pending = false, warn = false;
    bool stale = true;
    axtui::Node node;
    float y = 0, h = 0;
  };
  struct Item {
    std::string id, detail;
    bool current = false;
  };
  struct Menu {
    std::vector<Item> items;
    std::string prefix;  // "/" for commands, or "/model "
    std::string empty;
  };

  Entry& add(Entry::Kind kind);
  Entry* tool(const std::string& id);
  void note(const std::string& s, bool warn = false);
  axtui::Node build(const Entry& e, size_t index);
  void relayout();
  std::optional<Menu> menu() const;
  void key(const axtui::Event& e, double now);
  void mouse(const axtui::Event& e, double now);
  void enter(double now);
  bool command(const std::string& s);
  void send(const std::string& s, double now);
  void stop();
  void answer(const std::string& s, double now);
  void toggle(size_t index);
  std::string hint(double now) const;

  axtui::Node bottom(double now);
  void paint_hero(axtui::Paint& p, axtui::Rect r, double now) const;
  std::string doing() const;

  Agent& agent_;
  Options opt_;
  axtui::Theme t_;
  axtui::Scroll scroll_;
  axtui::TermSize size_;
  axtui::Terminal* term_ = nullptr;
  std::unique_ptr<axtui::Font> font_;
  axtui::Editor editor_;
  axtui::Selection select_;
  axtui::Node bottom_, jump_;
  std::vector<Entry> entries_;
  std::vector<std::string> queued_;

  std::mutex mu_;
  std::vector<std::function<void(Screen&)>> posted_;

  axtui::Rect view_;   // where the conversation is shown
  axtui::Rect jump_at_;
  float bottom_y_ = 0, content_h_ = 0;
  float mouse_x_ = -1e6f, mouse_y_ = -1e6f, caret_x_ = 0, caret_y_ = 0;
  bool dragging_ = false, quit_ = false, running_ = false, menu_closed_ = false;
  bool show_approval_ = false;
  size_t picked_ = 0;
  std::string approval_, always_, draft_, copied_, message_;
  double approval_seen_ = -1, started_ = 0, last_frame_ = 0, first_frame_ = -1, message_until_ = -1, quit_until_ = -1;
  long used_ = 0, window_ = 0;
};
