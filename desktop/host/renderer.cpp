#include "renderer.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "native.hpp"

namespace tuihost {
namespace {

std::vector<std::string> default_fonts() {
#if defined(__APPLE__)
  return {"/System/Library/Fonts/Menlo.ttc", "/System/Library/Fonts/SFNSMono.ttf"};
#elif defined(_WIN32)
  return {"C:\\Windows\\Fonts\\consola.ttf", "C:\\Windows\\Fonts\\cour.ttf"};
#else
  return {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
          "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf", "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
          "/usr/share/fonts/noto/NotoSansMono-Regular.ttf", "/usr/share/fonts/liberation/LiberationMono-Regular.ttf"};
#endif
}

std::vector<std::string> default_fallbacks() {
#if defined(__APPLE__)
  return {"/System/Library/Fonts/Apple Symbols.ttf", "/System/Library/Fonts/Apple Color Emoji.ttc"};
#elif defined(_WIN32)
  return {"C:\\Windows\\Fonts\\seguisym.ttf", "C:\\Windows\\Fonts\\seguiemj.ttf"};
#else
  return {"/usr/share/fonts/truetype/noto/NotoSansSymbols2-Regular.ttf", "/usr/share/fonts/noto/NotoSansSymbols2-Regular.ttf",
          "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf", "/usr/share/fonts/noto/NotoColorEmoji.ttf"};
#endif
}

bool exists(const std::string& path) {
  std::error_code ec;
  return std::filesystem::exists(path, ec);
}

bool same(GhosttyColorRgb a, GhosttyColorRgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

void fill(SDL_Renderer* r, GhosttyColorRgb c, float x, float y, float w, float h, uint8_t alpha = 255) {
  SDL_SetRenderDrawColor(r, c.r, c.g, c.b, alpha);
  const SDL_FRect rect{x, y, w, h};
  SDL_RenderFillRect(r, &rect);
}

// True if a rendered glyph has colors of its own (an emoji), rather than white with coverage.
bool has_color(SDL_Surface* s) {
  for (int y = 0; y < s->h; ++y)
    for (int x = 0; x < s->w; ++x) {
      Uint8 r, g, b, a;
      if (SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a) && a > 0 && (r != g || g != b || r < 200)) return true;
    }
  return false;
}

}  // namespace

Renderer::Renderer(SDL_Renderer* sdl, FontSpec font) : sdl_(sdl), font_(std::move(font)) {
  ghostty_render_state_new(nullptr, &state_);
  ghostty_render_state_row_iterator_new(nullptr, &rows_);
  ghostty_render_state_row_cells_new(nullptr, &cells_);
  ghostty_render_state_image_iterator_new(nullptr, &image_iter_);
  start_ms_ = SDL_GetTicks();
}

Renderer::~Renderer() {
  clear_glyphs();
  for (auto& [id, img] : images_) SDL_DestroyTexture(img.tex);
  close_fonts();
  ghostty_render_state_image_iterator_free(image_iter_);
  ghostty_render_state_row_cells_free(cells_);
  ghostty_render_state_row_iterator_free(rows_);
  ghostty_render_state_free(state_);
}

void Renderer::close_fonts() {
  for (auto& f : fonts_) {
    if (f) TTF_CloseFont(f);
    f = nullptr;
  }
  for (auto f : fallback_fonts_) TTF_CloseFont(f);
  fallback_fonts_.clear();
  fallback_files_.clear();
  uncovered_.clear();
}

void Renderer::clear_glyphs() {
  for (auto& [key, g] : glyphs_) SDL_DestroyTexture(g.tex);
  glyphs_.clear();
}

bool Renderer::set_scale(float pixels_per_point, std::string& error) {
  scale_ = pixels_per_point;
  const float px = std::max(4.0f, font_.points * scale_);
  std::vector<std::string> candidates = font_.path.empty() ? default_fonts() : std::vector<std::string>{font_.path};
  std::string path;
  for (const auto& c : candidates)
    if (exists(c)) {
      path = c;
      break;
    }
  if (path.empty()) {
    error = font_.path.empty() ? "no monospace font found; pass --font" : "font not found: " + font_.path;
    return false;
  }

  close_fonts();
  clear_glyphs();
  px_ = px;
  for (int style = 0; style < 4; ++style) {
    fonts_[style] = TTF_OpenFont(path.c_str(), px);
    if (!fonts_[style]) {
      error = "couldn't open " + path + ": " + SDL_GetError();
      close_fonts();
      return false;
    }
    TTF_SetFontStyle(fonts_[style], (style & 1 ? TTF_STYLE_BOLD : 0) | (style & 2 ? TTF_STYLE_ITALIC : 0));
  }
  for (const auto& f : font_.fallbacks.empty() ? default_fallbacks() : font_.fallbacks) {
    if (!exists(f)) continue;
    if (TTF_Font* fb = TTF_OpenFont(f.c_str(), px)) {
      fallback_fonts_.push_back(fb);
      for (auto font : fonts_) TTF_AddFallbackFont(font, fb);
    }
  }

  int minx, maxx, miny, maxy, advance = 0;
  TTF_GetGlyphMetrics(fonts_[0], 'M', &minx, &maxx, &miny, &maxy, &advance);
  cell_w_ = static_cast<uint32_t>(std::max(1, advance));
  cell_h_ = static_cast<uint32_t>(std::max(TTF_GetFontLineSkip(fonts_[0]), TTF_GetFontHeight(fonts_[0])));
  ascent_ = TTF_GetFontAscent(fonts_[0]);
  return true;
}

void Renderer::cover(const std::string& text, int style) {
  for (size_t i = 0; i < text.size();) {
    // UTF-8 to a code point; ghostty hands over valid UTF-8.
    const auto b = static_cast<unsigned char>(text[i]);
    const int len = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
    char32_t c = len == 1 ? b : b & (0x7F >> len);
    for (int k = 1; k < len && i + k < text.size(); ++k) c = (c << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
    i += len;
    // Joiners, variation selectors and the like draw nothing, and controls never reach here.
    if (c < 0x80 || c == 0x200D || (c >= 0xFE00 && c <= 0xFE0F) || uncovered_.count(c)) continue;
    bool have = TTF_FontHasGlyph(fonts_[style], c);
    for (size_t f = 0; f < fallback_fonts_.size() && !have; ++f) have = TTF_FontHasGlyph(fallback_fonts_[f], c);
    if (have) continue;
    const std::string file = tuihost::font_file_for(c);
    if (file.empty() || !fallback_files_.insert(file).second) {
      uncovered_.insert(c);
      continue;
    }
    // A collection (.ttc) holds several faces: the first one with the glyph.
    TTF_Font* found = nullptr;
    for (int face = 0; !found; ++face) {
      SDL_PropertiesID props = SDL_CreateProperties();
      SDL_SetStringProperty(props, TTF_PROP_FONT_CREATE_FILENAME_STRING, file.c_str());
      SDL_SetFloatProperty(props, TTF_PROP_FONT_CREATE_SIZE_FLOAT, px_);
      SDL_SetNumberProperty(props, TTF_PROP_FONT_CREATE_FACE_NUMBER, face);
      TTF_Font* f = TTF_OpenFontWithProperties(props);
      SDL_DestroyProperties(props);
      if (!f) break;
      const int faces = TTF_GetNumFontFaces(f);
      if (TTF_FontHasGlyph(f, c)) found = f;
      else TTF_CloseFont(f);
      if (face + 1 >= faces) break;
    }
    if (!found) {
      uncovered_.insert(c);
      continue;
    }
    fallback_fonts_.push_back(found);
    for (auto font : fonts_) TTF_AddFallbackFont(font, found);
  }
}

const Renderer::Glyph& Renderer::glyph(const std::string& text, int style) {
  std::string key;
  key.reserve(text.size() + 1);
  key.push_back(static_cast<char>('0' + style));
  key += text;
  auto it = glyphs_.find(key);
  if (it != glyphs_.end()) return it->second;

  Glyph g;
  cover(text, style);
  if (SDL_Surface* s = TTF_RenderText_Blended(fonts_[style], text.c_str(), text.size(), SDL_Color{255, 255, 255, 255})) {
    g.color = has_color(s);
    g.tex = SDL_CreateTextureFromSurface(sdl_, s);
    g.w = static_cast<float>(s->w);
    g.h = static_cast<float>(s->h);
    SDL_DestroySurface(s);
  }
  return glyphs_.emplace(std::move(key), g).first->second;
}

void Renderer::collect_images(GhosttyTerminal) {
  placements_.clear();
  if (ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &image_iter_) != GHOSTTY_SUCCESS) return;
  while (ghostty_render_state_image_iterator_next(image_iter_)) {
    GhosttyImageProtocol protocol;
    if (ghostty_render_state_image_get(image_iter_, GHOSTTY_RENDER_STATE_IMAGE_DATA_PROTOCOL, &protocol) != GHOSTTY_SUCCESS ||
        protocol != GHOSTTY_IMAGE_PROTOCOL_KITTY)
      continue;
    Placement p{};
    uint64_t generation = 0;
    GhosttyRenderStateImageData keys[] = {
        GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID,      GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_GENERATION,
        GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER,         GHOSTTY_RENDER_STATE_IMAGE_DATA_Z,
        GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL,  GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW,
        GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X, GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y,
        GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH,   GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT,
        GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X,      GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y,
        GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH,  GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT,
    };
    void* values[] = {&p.image_id, &generation, &p.layer,  &p.z,     &p.col,   &p.row,   &p.offset_x,
                      &p.offset_y, &p.width,    &p.height, &p.src_x, &p.src_y, &p.src_w, &p.src_h};
    if (ghostty_render_state_image_get_multi(image_iter_, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS) continue;
    auto& img = images_[p.image_id];
    if (img.tex && img.generation != generation) {
      SDL_DestroyTexture(img.tex);
      img.tex = nullptr;
    }
    img.generation = generation;
    img.seen = true;
    placements_.push_back(p);
  }
  std::stable_sort(placements_.begin(), placements_.end(),
                   [](const Placement& a, const Placement& b) { return a.layer != b.layer ? a.layer < b.layer : a.z < b.z; });
}

SDL_Texture* Renderer::image_texture(GhosttyKittyGraphics graphics, uint32_t id, uint64_t generation) {
  auto& img = images_[id];
  if (img.tex) return img.tex;
  GhosttyKittyGraphicsImage image = ghostty_kitty_graphics_image(graphics, id);
  if (!image) return nullptr;
  uint32_t w = 0, h = 0;
  GhosttyKittyImageFormat format{};
  GhosttyString pixels{};
  GhosttyKittyGraphicsImageData keys[] = {GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_WIDTH, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_HEIGHT,
                                          GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_FORMAT, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_PIXELS};
  void* values[] = {&w, &h, &format, &pixels};
  if (ghostty_kitty_graphics_image_get_multi(image, std::size(keys), keys, values, nullptr) != GHOSTTY_SUCCESS || !w || !h || !pixels.ptr)
    return nullptr;

  // Everything goes to the GPU as RGBA.
  std::vector<uint8_t> rgba;
  const uint8_t* src = pixels.ptr;
  const size_t n = static_cast<size_t>(w) * h;
  switch (format) {
    case GHOSTTY_KITTY_IMAGE_FORMAT_RGBA:
      if (pixels.len < n * 4) return nullptr;
      break;
    case GHOSTTY_KITTY_IMAGE_FORMAT_RGB:
      if (pixels.len < n * 3) return nullptr;
      rgba.resize(n * 4);
      for (size_t i = 0; i < n; ++i) rgba[i * 4] = src[i * 3], rgba[i * 4 + 1] = src[i * 3 + 1], rgba[i * 4 + 2] = src[i * 3 + 2], rgba[i * 4 + 3] = 255;
      break;
    case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY_ALPHA:
      if (pixels.len < n * 2) return nullptr;
      rgba.resize(n * 4);
      for (size_t i = 0; i < n; ++i) rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = src[i * 2], rgba[i * 4 + 3] = src[i * 2 + 1];
      break;
    case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY:
      if (pixels.len < n) return nullptr;
      rgba.resize(n * 4);
      for (size_t i = 0; i < n; ++i) rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = src[i], rgba[i * 4 + 3] = 255;
      break;
    default:
      return nullptr;
  }
  img.tex = SDL_CreateTexture(sdl_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, static_cast<int>(w), static_cast<int>(h));
  if (!img.tex) return nullptr;
  SDL_UpdateTexture(img.tex, nullptr, rgba.empty() ? src : rgba.data(), static_cast<int>(w * 4));
  SDL_SetTextureBlendMode(img.tex, SDL_BLENDMODE_BLEND);
  img.generation = generation;
  return img.tex;
}

void Renderer::draw_images(GhosttyTerminal term, const Layout& layout, GhosttyImageLayer layer) {
  GhosttyKittyGraphics graphics = nullptr;
  bool fetched = false;
  for (const auto& p : placements_) {
    if (p.layer != layer) continue;
    if (!fetched) {
      fetched = true;
      if (ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) != GHOSTTY_SUCCESS) return;
    }
    if (!graphics) return;
    SDL_Texture* tex = image_texture(graphics, p.image_id, images_[p.image_id].generation);
    if (!tex) continue;
    const SDL_FRect src{static_cast<float>(p.src_x), static_cast<float>(p.src_y), static_cast<float>(p.src_w), static_cast<float>(p.src_h)};
    const SDL_FRect dst{static_cast<float>(layout.left + p.col * static_cast<int>(layout.grid.cell_w) + static_cast<int>(p.offset_x)),
                        static_cast<float>(layout.top + p.row * static_cast<int>(layout.grid.cell_h) + static_cast<int>(p.offset_y)),
                        static_cast<float>(p.width), static_cast<float>(p.height)};
    // Pixel for pixel when the sizes match (TUItron draws at the screen's own resolution), smooth otherwise.
    SDL_SetTextureScaleMode(tex, p.src_w == p.width && p.src_h == p.height ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    SDL_RenderTexture(sdl_, tex, &src, &dst);
  }
}

int64_t Renderer::draw(GhosttyTerminal term, const Layout& layout, bool focused, const std::string& composing) {
  // Advance kitty animations before reading the frame.
  int64_t next_frame = -1;
  GhosttyKittyGraphics graphics = nullptr;
  if (ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) == GHOSTTY_SUCCESS && graphics) {
    const uint64_t now = SDL_GetTicks() - start_ms_;
    uint64_t next = 0;
    if (ghostty_kitty_graphics_animation_tick(graphics, now, &next) == GHOSTTY_SUCCESS)
      next_frame = std::max<int64_t>(8, static_cast<int64_t>(next > now ? next - now : 0));
  }

  ghostty_render_state_update(state_, term);
  GhosttyRenderStateColors colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);
  GhosttyRenderStateCursor cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor);
  const bool show_cursor = cursor.visible && cursor.viewport_has_value;
  const GhosttyColorRgb cursor_color = colors.cursor_has_value ? colors.cursor : colors.foreground;
  const bool block_cursor = show_cursor && focused && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK && composing.empty();

  for (auto& [id, img] : images_) img.seen = false;
  collect_images(term);
  for (auto it = images_.begin(); it != images_.end();)
    if (!it->second.seen) {
      SDL_DestroyTexture(it->second.tex);
      it = images_.erase(it);
    } else ++it;

  const GhosttyColorRgb bg0 = colors.background;
  SDL_SetRenderDrawColor(sdl_, bg0.r, bg0.g, bg0.b, 255);
  SDL_RenderClear(sdl_);
  draw_images(term, layout, GHOSTTY_IMAGE_LAYER_BELOW_BACKGROUND);

  struct Text {
    float x, y;
    GhosttyColorRgb fg;
    GhosttyStyleFlags flags;
    uint32_t start, len;  // into utf8
  };
  std::vector<Text> texts;
  std::string utf8;
  const float cw = static_cast<float>(layout.grid.cell_w), ch = static_cast<float>(layout.grid.cell_h);

  top_ink_.assign(layout.grid.cols, 0);
  // Pass 1: backgrounds, and the text to draw on top.
  if (ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rows_) == GHOSTTY_SUCCESS) {
    int y = 0;
    while (ghostty_render_state_row_iterator_next(rows_)) {
      if (ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &cells_) != GHOSTTY_SUCCESS) {
        ++y;
        continue;
      }
      // The part of this row that's selected, if any: drawn with its colors reversed.
      GhosttyRenderStateRowSelection sel = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
      const bool row_selected = ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &sel) == GHOSTTY_SUCCESS;
      int x = 0;
      while (ghostty_render_state_row_cells_next(cells_)) {
        const float px = static_cast<float>(layout.left) + x * cw, py = static_cast<float>(layout.top) + y * ch;
        GhosttyStyle style{};
        bool styled = false;
        ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING, &styled);
        if (styled) ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style);
        GhosttyColorRgb bg = bg0, fg = colors.foreground;
        const bool own_bg = ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &bg) == GHOSTTY_SUCCESS;
        if (!own_bg) bg = bg0;
        if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &fg) != GHOSTTY_SUCCESS) fg = colors.foreground;
        if (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) std::swap(bg, fg);
        if (row_selected && x >= sel.start_x && x <= sel.end_x) std::swap(bg, fg);
        if (!same(bg, bg0)) fill(sdl_, bg, px, py, cw, ch);

        const bool at_cursor = show_cursor && cursor.viewport_x == x && cursor.viewport_y == y;
        if (at_cursor && block_cursor) {
          fill(sdl_, cursor_color, px, py, cw, ch);
          fg = bg;
        }

        uint32_t len = 0;
        ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_LEN, &len);
        if (y == 0 && x < static_cast<int>(top_ink_.size()))
          top_ink_[x] = len > 0 || !same(bg, bg0) || at_cursor || (style.flags & GHOSTTY_STYLE_FLAG_INVERSE);
        const bool decorated = GHOSTTY_STYLE_UNDERLINE(style) != GHOSTTY_SGR_UNDERLINE_NONE || (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH);
        if ((len > 0 || decorated) && !(style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE)) {
          const uint32_t start = static_cast<uint32_t>(utf8.size());
          if (len > 0) {
            uint8_t buf[64];
            GhosttyBuffer out{buf, sizeof buf, 0};
            if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &out) == GHOSTTY_SUCCESS)
              utf8.append(reinterpret_cast<const char*>(buf), out.len);
          }
          texts.push_back({px, py, fg, style.flags, start, static_cast<uint32_t>(utf8.size()) - start});
        }
        ++x;
      }
      ++y;
    }
  }

  draw_images(term, layout, GHOSTTY_IMAGE_LAYER_BELOW_TEXT);

  // Pass 2: text and its lines.
  const float line = std::max(1.0f, std::round(scale_));
  for (const auto& t : texts) {
    const uint8_t alpha = (t.flags & GHOSTTY_STYLE_FLAG_FAINT) ? 128 : 255;
    if (t.len > 0) {
      const int style = ((t.flags & GHOSTTY_STYLE_FLAG_BOLD) ? 1 : 0) | ((t.flags & GHOSTTY_STYLE_FLAG_ITALIC) ? 2 : 0);
      const Glyph& g = glyph(utf8.substr(t.start, t.len), style);
      if (g.tex) {
        if (g.color) SDL_SetTextureColorMod(g.tex, 255, 255, 255);
        else SDL_SetTextureColorMod(g.tex, t.fg.r, t.fg.g, t.fg.b);
        SDL_SetTextureAlphaMod(g.tex, alpha);
        // Colour emoji fonts only have large bitmaps: shrink anything taller than the cell to fit it, and no wider
        // than two cells (an emoji's width).
        float w = g.w, h = g.h;
        if (h > ch * 1.15f || w > cw * 2.5f) {
          const float k = std::min(ch / h, cw * 2 / w);
          w = std::round(w * k), h = std::round(h * k);
        }
        const SDL_FRect dst{t.x, t.y + std::floor((ch - h) / 2), w, h};
        SDL_RenderTexture(sdl_, g.tex, nullptr, &dst);
      }
    }
    const int underline = static_cast<int>((t.flags & GHOSTTY_STYLE_UNDERLINE_MASK) >> GHOSTTY_STYLE_UNDERLINE_SHIFT);
    const float base = t.y + std::floor((ch - static_cast<float>(TTF_GetFontHeight(fonts_[0]))) / 2) + static_cast<float>(ascent_);
    if (underline != GHOSTTY_SGR_UNDERLINE_NONE) {
      fill(sdl_, t.fg, t.x, base + line, cw, line, alpha);
      if (underline == GHOSTTY_SGR_UNDERLINE_DOUBLE) fill(sdl_, t.fg, t.x, base + line * 3, cw, line, alpha);
    }
    if (t.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) fill(sdl_, t.fg, t.x, t.y + std::floor(ch / 2), cw, line, alpha);
  }

  // Cursors other than a focused block are drawn over the text.
  if (show_cursor && !block_cursor) {
    const float px = static_cast<float>(layout.left) + cursor.viewport_x * cw, py = static_cast<float>(layout.top) + cursor.viewport_y * ch;
    const float t = line;
    if (!focused || cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW || cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK) {
      fill(sdl_, cursor_color, px, py, cw, t);
      fill(sdl_, cursor_color, px, py + ch - t, cw, t);
      fill(sdl_, cursor_color, px, py, t, ch);
      fill(sdl_, cursor_color, px + cw - t, py, t, ch);
    } else if (cursor.visual_style == GHOSTTY_CURSOR_STYLE_BAR) {
      fill(sdl_, cursor_color, px, py, std::max(2.0f, t * 2), ch);
    } else {
      fill(sdl_, cursor_color, px, py + ch - std::max(2.0f, t * 2), cw, std::max(2.0f, t * 2));
    }
  }

  // Text an input method is composing, at the cursor, underlined, over everything but images above the text.
  cursor_rect_ = {};
  if (cursor.viewport_has_value) {
    cursor_rect_.visible = true;
    cursor_rect_.x = static_cast<float>(layout.left) + cursor.viewport_x * cw;
    cursor_rect_.y = static_cast<float>(layout.top) + cursor.viewport_y * ch;
    cursor_rect_.w = cw;
    cursor_rect_.h = ch;
  }
  if (!composing.empty() && cursor_rect_.visible)
    cursor_rect_.w = draw_composing(composing, cursor_rect_.x, cursor_rect_.y, colors.foreground, colors.background);

  draw_images(term, layout, GHOSTTY_IMAGE_LAYER_ABOVE_TEXT);
  ghostty_render_state_clean(state_);
  return next_frame;
}

float Renderer::draw_composing(const std::string& text, float x, float y, GhosttyColorRgb fg, GhosttyColorRgb bg) {
  const float cw = static_cast<float>(cell_w_), ch = static_cast<float>(cell_h_);
  const float line = std::max(1.0f, std::round(scale_));
  const Glyph& g = glyph(text, 0);
  const float w = std::max(cw, g.w);
  fill(sdl_, bg, x, y, w, ch);
  if (g.tex) {
    if (g.color) SDL_SetTextureColorMod(g.tex, 255, 255, 255);
    else SDL_SetTextureColorMod(g.tex, fg.r, fg.g, fg.b);
    SDL_SetTextureAlphaMod(g.tex, 255);
    const SDL_FRect dst{x, y + std::floor((ch - g.h) / 2), g.w, g.h};
    SDL_RenderTexture(sdl_, g.tex, nullptr, &dst);
  }
  const float base = y + std::floor((ch - static_cast<float>(TTF_GetFontHeight(fonts_[0]))) / 2) + static_cast<float>(ascent_);
  fill(sdl_, fg, x, base + line, w, line);
  return w;
}

}  // namespace tuihost
