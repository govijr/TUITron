// What makes a built app a Windows app: its icon and details inside the .exe, and an installer.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include "package.hpp"

namespace tuihost::pkg {

namespace {

using Bytes = std::vector<uint8_t>;

std::wstring wide(const std::string& s) {
  std::wstring w(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
  return w;
}

template <typename T>
void put(Bytes& out, T v) {
  const auto* p = reinterpret_cast<const uint8_t*>(&v);
  out.insert(out.end(), p, p + sizeof v);
}

template <typename T>
struct Com {
  T* p = nullptr;
  ~Com() {
    if (p) p->Release();
  }
  T* operator->() const { return p; }
};

// ---- The icon ----

struct Picture {
  int size;
  Bytes data;  // as icons hold it: a header, the pixels from the bottom up, and a mask nobody reads
};

// The picture at every size Windows shows icons in, down to the title bar's.
bool pictures(const fs::path& file, std::vector<Picture>& out, std::string& error) {
  error = "couldn't read " + file.string() + " as a picture; app.icon should be a .png, 1024x1024";
  Com<IWICImagingFactory> wic;
  Com<IWICBitmapDecoder> decoder;
  Com<IWICBitmapFrameDecode> frame;
  Com<IWICFormatConverter> whole;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic.p)))) return false;
  if (FAILED(wic->CreateDecoderFromFilename(file.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder.p))) return false;
  if (FAILED(decoder->GetFrame(0, &frame.p)) || FAILED(wic->CreateFormatConverter(&whole.p))) return false;
  // Premultiplied while it's scaled, or clear pixels' colours leak into the edges.
  if (FAILED(whole->Initialize(frame.p, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
  for (const int size : {16, 20, 24, 32, 40, 48, 64, 256}) {
    Com<IWICBitmapScaler> scaler;
    Com<IWICFormatConverter> straight;
    const UINT n = static_cast<UINT>(size), row = n * 4;
    Bytes pixels(static_cast<size_t>(row) * n);
    if (FAILED(wic->CreateBitmapScaler(&scaler.p)) || FAILED(scaler->Initialize(whole.p, n, n, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(&straight.p)) ||
        FAILED(straight->Initialize(scaler.p, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(straight->CopyPixels(nullptr, row, static_cast<UINT>(pixels.size()), pixels.data())))
      return false;
    Picture p{size, {}};
    BITMAPINFOHEADER h{};
    h.biSize = sizeof h;
    h.biWidth = size, h.biHeight = size * 2;  // the pixels and the mask
    h.biPlanes = 1, h.biBitCount = 32;
    put(p.data, h);
    for (UINT y = n; y-- > 0;) p.data.insert(p.data.end(), pixels.begin() + y * row, pixels.begin() + (y + 1) * row);
    p.data.resize(p.data.size() + (n + 31) / 32 * 4 * n);
    out.push_back(std::move(p));
  }
  error.clear();
  return true;
}

// An icon's list of pictures. In a file each entry ends with where its picture is; in a program, with its number.
Bytes icon_list(const std::vector<Picture>& all, bool in_file) {
  Bytes out;
  put<WORD>(out, 0), put<WORD>(out, 1), put<WORD>(out, static_cast<WORD>(all.size()));
  DWORD at = static_cast<DWORD>(6 + 16 * all.size());
  WORD number = 1;
  for (const Picture& p : all) {
    const auto side = static_cast<uint8_t>(p.size == 256 ? 0 : p.size);
    put(out, side), put(out, side), put<uint8_t>(out, 0), put<uint8_t>(out, 0);
    put<WORD>(out, 1), put<WORD>(out, 32), put(out, static_cast<DWORD>(p.data.size()));
    if (in_file) put(out, at);
    else put(out, number);
    at += static_cast<DWORD>(p.data.size());
    ++number;
  }
  return out;
}

// ---- The details ----

// One block of a version resource: lengths, a name, a value, and the blocks inside it, all on 4-byte boundaries.
Bytes block(const std::wstring& name, const Bytes& value, bool text, const std::vector<Bytes>& inside = {}) {
  Bytes out;
  auto align = [&] { out.resize((out.size() + 3) / 4 * 4); };
  put<WORD>(out, 0), put(out, static_cast<WORD>(text ? value.size() / 2 : value.size())), put(out, static_cast<WORD>(text));
  for (wchar_t c : name + L'\0') put(out, static_cast<WORD>(c));
  align();
  out.insert(out.end(), value.begin(), value.end());
  for (const Bytes& b : inside) {
    align();
    out.insert(out.end(), b.begin(), b.end());
  }
  const WORD size = static_cast<WORD>(out.size());
  std::memcpy(out.data(), &size, sizeof size);
  return out;
}

Bytes version_info(const AppConfig& c, const std::string& exe) {
  WORD parts[4] = {};
  for (size_t at = 0, i = 0; i < 4 && at < c.version.size(); ++i) {
    size_t end = at;
    while (end < c.version.size() && c.version[end] >= '0' && c.version[end] <= '9') ++end;
    if (end == at) break;
    parts[i] = static_cast<WORD>(std::min(65535ul, std::strtoul(c.version.c_str() + at, nullptr, 10)));
    if (end >= c.version.size() || c.version[end] != '.') break;
    at = end + 1;
  }
  VS_FIXEDFILEINFO fixed{};
  fixed.dwSignature = 0xFEEF04BD, fixed.dwStrucVersion = 0x10000;
  fixed.dwFileVersionMS = fixed.dwProductVersionMS = MAKELONG(parts[1], parts[0]);
  fixed.dwFileVersionLS = fixed.dwProductVersionLS = MAKELONG(parts[3], parts[2]);
  fixed.dwFileFlagsMask = 0x3f, fixed.dwFileOS = VOS_NT_WINDOWS32, fixed.dwFileType = VFT_APP;
  Bytes head;
  put(head, fixed);
  auto line = [](const wchar_t* name, const std::string& value) {
    Bytes v;
    for (wchar_t ch : wide(value) + L'\0') put(v, static_cast<WORD>(ch));
    return block(name, v, true);
  };
  Bytes language;
  put<WORD>(language, 0x0409), put<WORD>(language, 1200);
  // Task Manager and the like show FileDescription as the program's name.
  return block(L"VS_VERSION_INFO", head, false,
               {block(L"StringFileInfo", {}, true,
                      {block(L"040904B0", {}, true,
                             {line(L"FileDescription", c.name), line(L"FileVersion", c.version), line(L"InternalName", c.id),
                              line(L"OriginalFilename", exe), line(L"ProductName", c.name), line(L"ProductVersion", c.version)})}),
                block(L"VarFileInfo", {}, true, {block(L"Translation", language, false)})});
}

// ---- The installer ----

// Text for an Inno Setup script, where braces, quotes and line ends mean something.
std::string plain(const std::string& s) {
  std::string out;
  for (char ch : s)
    if (static_cast<unsigned char>(ch) >= 0x20 && std::strchr("{}\"", ch) == nullptr) out += ch;
  return out;
}

// A path, which may hold braces.
std::string path_text(const fs::path& p) {
  std::string out;
  for (char ch : p.string()) out += ch == '{' ? std::string("{{") : std::string(1, ch);
  return out;
}

std::string folder_name(const std::string& s) {
  std::string out;
  for (char ch : plain(s))
    if (std::strchr("\\/:*?<>|", ch) == nullptr) out += ch;
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
  return out.empty() ? "App" : out;
}

}  // namespace

bool set_exe_details(const fs::path& exe, const AppConfig& c, const fs::path& ico, std::string& error) {
  [[maybe_unused]] const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  std::vector<Picture> icon;
  if (!c.icon.empty() && !pictures(c.icon, icon, error)) return false;
  if (!icon.empty()) {
    std::ofstream f(ico, std::ios::binary);
    const Bytes list = icon_list(icon, true);
    f.write(reinterpret_cast<const char*>(list.data()), static_cast<std::streamsize>(list.size()));
    for (const Picture& p : icon) f.write(reinterpret_cast<const char*>(p.data.data()), static_cast<std::streamsize>(p.data.size()));
    if (!f) {
      error = "couldn't write " + ico.string();
      return false;
    }
  }
  const HANDLE h = BeginUpdateResourceW(exe.wstring().c_str(), FALSE);
  bool ok = h != nullptr;
  auto set = [&](LPWSTR type, WORD id, Bytes data, WORD language) {
    ok = ok && UpdateResourceW(h, type, MAKEINTRESOURCEW(id), language, data.data(), static_cast<DWORD>(data.size()));
  };
  for (size_t i = 0; i < icon.size(); ++i) set(MAKEINTRESOURCEW(3), static_cast<WORD>(i + 1), icon[i].data, 0);  // RT_ICON
  if (!icon.empty()) set(MAKEINTRESOURCEW(14), 1, icon_list(icon, false), 0);                                      // RT_GROUP_ICON
  set(MAKEINTRESOURCEW(16), 1, version_info(c, exe.filename().string()), 0x0409);                                  // RT_VERSION
  if (h) ok = EndUpdateResourceW(h, !ok) && ok;
  if (!ok) error = "couldn't put the icon and version into " + exe.string() + " (error " + std::to_string(GetLastError()) + ")";
  return ok;
}

std::string find_inno_setup() {
  if (const char* given = std::getenv("TUITRON_ISCC"); given && *given) return given;
  std::error_code ec;
  for (const char* root : {"ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"}) {
    const char* dir = std::getenv(root);
    if (!dir) continue;
    fs::path base = dir;
    if (std::string(root) == "LOCALAPPDATA") base /= "Programs";
    for (const char* version : {"Inno Setup 7", "Inno Setup 6"})
      if (const fs::path p = base / version / "ISCC.exe"; fs::is_regular_file(p, ec)) return p.string();
  }
  return have("ISCC.exe") ? "ISCC.exe" : "";
}

bool make_installer(const fs::path& app_dir, const fs::path& launcher, const AppConfig& c, const fs::path& ico, const fs::path& out, std::string& error) {
  const std::string inno = find_inno_setup();
  if (inno.empty()) {
    error = "Inno Setup isn't installed";
    return false;
  }
  const std::string name = plain(c.name), folder = folder_name(c.name), exe = "{app}\\" + launcher.filename().string();
  std::error_code ec;
  const bool icon = fs::is_regular_file(ico, ec);
  std::string s = "\xef\xbb\xbf; Written by tuitron package.\n[Setup]\n";
  s += "AppId=" + c.id + "\nAppName=" + name + "\nAppVersion=" + plain(c.version) + "\n";
  // For this user alone, so nobody is asked for an administrator's password.
  s += "PrivilegesRequired=lowest\nDefaultDirName={autopf}\\" + folder + "\nDisableProgramGroupPage=yes\n";
  s += "ArchitecturesAllowed=x64compatible\nArchitecturesInstallIn64BitMode=x64compatible\nMinVersion=10.0.17763\n";
  s += "OutputDir=" + path_text(out.parent_path()) + "\nOutputBaseFilename=" + path_text(out.stem()) + "\n";
  s += "Compression=lzma2\nSolidCompression=yes\nWizardStyle=modern\nUninstallDisplayName=" + name + "\nUninstallDisplayIcon=" + exe + "\n";
  // An open copy is asked to close first, or its files couldn't be replaced.
  s += "CloseApplications=force\nRestartApplications=no\n";
  if (icon) s += "SetupIconFile=" + path_text(ico) + "\n";
  s += "\n[Files]\nSource: \"" + path_text(app_dir) + "\\*\"; DestDir: \"{app}\"; Flags: ignoreversion recursesubdirs createallsubdirs\n";
  s += "\n[Tasks]\nName: \"desktopicon\"; Description: \"{cm:CreateDesktopIcon}\"; Flags: unchecked\n";
  if (c.window.menubar) s += "Name: \"startup\"; Description: \"Open " + name + " when I sign in\"; Flags: unchecked\n";
  const std::string shortcut = "; Filename: \"" + exe + "\"; AppUserModelID: \"" + c.id + "\"";
  s += "\n[Icons]\nName: \"{autoprograms}\\" + folder + "\"" + shortcut + "\n";
  s += "Name: \"{autodesktop}\\" + folder + "\"" + shortcut + "; Tasks: desktopicon\n";
  if (c.window.menubar) s += "Name: \"{userstartup}\\" + folder + "\"" + shortcut + "; Tasks: startup\n";
  std::string said_name;  // a comma would end the message's argument
  for (char ch : name) said_name += ch == ',' ? std::string("%2c") : std::string(1, ch);
  s += "\n[Run]\nFilename: \"" + exe + "\"; Description: \"{cm:LaunchProgram," + said_name + "}\"; Flags: nowait postinstall skipifsilent\n";
  // Updates replace and add files the installer didn't write, which the uninstaller doesn't know of.
  s += "\n[UninstallDelete]\n";
  for (const char* entry : {"app", "fonts", ".update", ".old-*", "*.dll"}) s += "Type: filesandordirs; Name: \"{app}\\" + std::string(entry) + "\"\n";
  // The uninstaller can't close it, and would leave behind whatever is in use.
  s += "\n[Code]\nfunction InitializeUninstall(): Boolean;\nbegin\n  Result := True;\n  while Result and CheckForMutexes('tuitron-app-" + c.id + "') do\n"
       "    if UninstallSilent then Result := False\n"
       "    else Result := MsgBox(ExpandConstant('{cm:StillOpen}'), mbError, MB_OKCANCEL) = IDOK;\nend;\n";
  s += "\n[CustomMessages]\nStillOpen=" + name + " is open. Quit it, then choose OK.\n";

  const fs::path script = out.parent_path() / (".setup-" + out.stem().string() + ".iss");
  {
    std::ofstream f(script, std::ios::binary);
    f << s;
  }
  fs::remove(out, ec);
  std::string said;
  const bool ok = run(quote(inno) + " /Q " + quote(script.string()), &said) && fs::is_regular_file(out, ec);
  if (ok) fs::remove(script, ec);
  else error = "Inno Setup couldn't make the installer from " + script.string() + ":\n" + said;
  return ok;
}

}  // namespace tuihost::pkg
