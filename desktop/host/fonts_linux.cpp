// Fonts on Linux, from Fontconfig: every distribution keeps them somewhere else, and people choose their own.
#include <fontconfig/fontconfig.h>

#include <string>
#include <vector>

namespace tuihost {

namespace {
// The files of the best matches for a pattern, best first. Takes the pattern over. Only fonts that are the first in
// their file, as that's the one that gets opened, and that scale.
std::vector<std::string> matches(FcPattern* p, size_t most, FcChar32 must_have = 0) {
  std::vector<std::string> out;
  FcConfigSubstitute(nullptr, p, FcMatchPattern);
  FcDefaultSubstitute(p);
  FcResult result = FcResultNoMatch;
  FcFontSet* set = FcFontSort(nullptr, p, FcFalse, nullptr, &result);
  for (int i = 0; set && i < set->nfont && out.size() < most; ++i) {
    FcPattern* f = set->fonts[i];
    FcChar8* file = nullptr;
    FcCharSet* chars = nullptr;
    FcBool scales = FcFalse;
    int index = 0;
    FcPatternGetInteger(f, FC_INDEX, 0, &index);
    FcPatternGetBool(f, FC_SCALABLE, 0, &scales);
    if ((index & 0xffff) != 0 || !scales || FcPatternGetString(f, FC_FILE, 0, &file) != FcResultMatch) continue;
    if (must_have && (FcPatternGetCharSet(f, FC_CHARSET, 0, &chars) != FcResultMatch || !FcCharSetHasChar(chars, must_have))) continue;
    out.emplace_back(reinterpret_cast<const char*>(file));
  }
  if (set) FcFontSetDestroy(set);
  FcPatternDestroy(p);
  return out;
}
}  // namespace

std::vector<std::string> monospace_fonts() {
  // The user's own choice if it's there, then whatever has fixed widths.
  std::vector<std::string> out = matches(FcNameParse(reinterpret_cast<const FcChar8*>("monospace:style=Regular")), 1);
  for (auto& f : matches(FcNameParse(reinterpret_cast<const FcChar8*>("monospace:spacing=100")), 2)) out.push_back(std::move(f));
  return out;
}

std::string font_file_for(char32_t c) {
  FcCharSet* chars = FcCharSetCreate();
  FcCharSetAddChar(chars, c);
  FcPattern* p = FcPatternCreate();
  FcPatternAddCharSet(p, FC_CHARSET, chars);
  FcPatternAddString(p, FC_FAMILY, reinterpret_cast<const FcChar8*>("monospace"));
  FcCharSetDestroy(chars);
  const auto files = matches(p, 1, c);
  return files.empty() ? std::string() : files[0];
}

}  // namespace tuihost
