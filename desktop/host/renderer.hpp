// Draws a libghostty-vt render state into an SDL window: cells, cursor and kitty images.
#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <ghostty/vt.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "session.hpp"

namespace tuihost {

struct FontSpec {
  std::string path;                     // empty: the platform's monospace font
  std::vector<std::string> fallbacks;   // empty: the platform's symbol and emoji fonts
  float points = 13;
};

// Where the grid sits in the window, in pixels.
struct Layout {
  int width = 0, height = 0;  // the whole drawable area
  int left = 0, top = 0;      // the grid's top-left corner
  Grid grid;
};

class Renderer {
 public:
  Renderer(SDL_Renderer* sdl, FontSpec font);
  ~Renderer();
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  // Opens the font at this many pixels per point. Returns false if no font could be opened.
  bool set_scale(float pixels_per_point, std::string& error);
  void set_points(float points) { font_.points = points; }
  float points() const { return font_.points; }

  uint32_t cell_w() const { return cell_w_; }
  uint32_t cell_h() const { return cell_h_; }

  // Draws one frame. `composing` is text an input method is still composing, drawn underlined at the
  // cursor. Returns milliseconds until the next frame an animation needs, or -1.
  int64_t draw(GhosttyTerminal term, const Layout& layout, bool focused, const std::string& composing = {});

  // Where the cursor was drawn in the last frame, in pixels of the drawable area.
  struct CursorRect {
    bool visible = false;
    float x = 0, y = 0, w = 0, h = 0;
  };
  const CursorRect& cursor_rect() const { return cursor_rect_; }

  // Text an input method is composing, underlined, on a box of `bg`, with its top left at (x, y).
  // Returns its width in pixels.
  float draw_composing(const std::string& text, float x, float y, GhosttyColorRgb fg, GhosttyColorRgb bg);

 private:
  struct Glyph {
    SDL_Texture* tex = nullptr;
    float w = 0, h = 0;
    bool color = false;  // an emoji with its own colors: not tinted
  };
  struct Image {
    SDL_Texture* tex = nullptr;
    uint64_t generation = 0;
    bool seen = false;
  };
  struct Placement {
    uint32_t image_id;
    GhosttyImageLayer layer;
    int32_t z, col, row;
    uint32_t offset_x, offset_y, width, height, src_x, src_y, src_w, src_h;
  };

  void close_fonts();
  void clear_glyphs();
  const Glyph& glyph(const std::string& text, int style);
 public:
  // Whether the first row's cell has nothing drawn in it, as of the last frame (for dragging the window there).
  bool top_cell_blank(int col) const { return col < 0 || col >= static_cast<int>(top_ink_.size()) || !top_ink_[col]; }

 private:
  void cover(const std::string& text, int style);  // adds fallback fonts for characters no font has yet
  void collect_images(GhosttyTerminal term);
  void draw_images(GhosttyTerminal term, const Layout& layout, GhosttyImageLayer layer);
  SDL_Texture* image_texture(GhosttyKittyGraphics graphics, uint32_t id, uint64_t generation);

  SDL_Renderer* sdl_;
  FontSpec font_;
  float scale_ = 1;
  TTF_Font* fonts_[4] = {};  // regular, bold, italic, bold italic
  std::vector<TTF_Font*> fallback_fonts_;
  std::vector<uint8_t> top_ink_;  // the first row: 1 where a cell has text, its own colour or the cursor
  float px_ = 13;
  std::unordered_set<std::string> fallback_files_;  // asked for, whether or not they opened
  std::unordered_set<char32_t> uncovered_;          // no installed font has these
  uint32_t cell_w_ = 8, cell_h_ = 16;
  int ascent_ = 12;
  std::unordered_map<std::string, Glyph> glyphs_;
  std::unordered_map<uint32_t, Image> images_;
  std::vector<Placement> placements_;
  GhosttyRenderState state_ = nullptr;
  GhosttyRenderStateRowIterator rows_ = nullptr;
  GhosttyRenderStateRowCells cells_ = nullptr;
  GhosttyRenderStateImageIterator image_iter_ = nullptr;
  uint64_t start_ms_ = 0;
  CursorRect cursor_rect_;
};

}  // namespace tuihost
