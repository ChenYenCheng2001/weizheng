// What a command means on Windows, decided the way the caller's shell would: PATH order (CreateProcess alone looks
// in System32 first and would run another program), PATHEXT, batch files and #! scripts. No guessing beyond that.

#include "observe_windows.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace wz {

namespace fs = std::filesystem;

std::wstring wide(std::string_view text) {
  if (text.empty()) return {};
  const auto size = static_cast<int>(text.size());
  const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
  if (!length) throw std::runtime_error("invalid UTF-8 in process arguments");
  std::wstring out(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, out.data(), length);
  return out;
}

namespace {

std::wstring quote(std::wstring_view arg) {
  std::wstring out = L"\"";
  std::size_t slashes = 0;
  for (wchar_t c : arg) {
    if (c == L'\\') {
      ++slashes;
      continue;
    }
    out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    out += c;
    slashes = 0;
  }
  out.append(slashes * 2, L'\\');
  return out + L'"';
}

// cmd.exe parses a batch file's arguments again, so they need its rules: quote anything unusual, double the quotes,
// and break up %NAME% so that nothing is expanded or run.
std::wstring batch_quote(std::wstring_view arg) {
  constexpr std::wstring_view plain = L"#$*+-./:?@\\_";
  auto is_plain = [&](wchar_t c) {
    return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c > 127 ||
           plain.find(c) != std::wstring_view::npos;
  };
  if (arg.find_first_of(L"\r\n") != std::wstring_view::npos || arg.find(L'\0') != std::wstring_view::npos)
    throw std::runtime_error("a batch file argument cannot contain a line break");
  const bool quoted = arg.empty() || arg.back() == L'\\' || !std::all_of(arg.begin(), arg.end(), is_plain);
  std::wstring out;
  if (quoted) out += L'"';
  std::size_t slashes = 0;
  for (wchar_t c : arg) {
    if (c == L'\\') {
      ++slashes;
    } else {
      if (c == L'"') {
        out.append(slashes, L'\\');
        out += L'"';  // "" is a literal quote
      } else if (c == L'%') {
        out += L"%%cd:~,";  // %cd:~,% is an empty string
      }
      slashes = 0;
    }
    out += c;
  }
  if (quoted) {
    out.append(slashes, L'\\');
    out += L'"';
  }
  return out;
}

std::wstring lower(std::wstring s) {
  for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
  return s;
}

std::wstring environment(const wchar_t* name) {
  const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
  std::wstring s(n, L'\0');
  if (n) s.resize(GetEnvironmentVariableW(name, s.data(), n));
  return s;
}

std::vector<std::wstring> split(const std::wstring& s) {
  std::vector<std::wstring> out;
  for (std::size_t p = 0; p <= s.size();) {
    const auto c = std::min(s.find(L';', p), s.size());
    std::wstring part = s.substr(p, c - p);
    std::erase(part, L'"');
    if (!part.empty()) out.push_back(part);
    p = c + 1;
  }
  return out;
}

std::string first_bytes(const fs::path& p, std::size_t n) {
  std::ifstream f(p, std::ios::binary);
  std::string s(n, '\0');
  f.read(s.data(), static_cast<std::streamsize>(n));
  s.resize(static_cast<std::size_t>(std::max<std::streamsize>(f.gcount(), 0)));
  return s;
}

bool is_file(const fs::path& p) {  // std::filesystem does not see app execution aliases (Python from the Store) as files
  const DWORD a = GetFileAttributesW(p.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// name, name.exe, name.cmd, ... in one place. Empty when there is nothing to run.
fs::path in_directory(const fs::path& base) {
  static const std::vector<std::wstring> known = [] {
    std::vector<std::wstring> v;
    const std::wstring pathext = environment(L"PATHEXT");
    for (const auto& e : split(lower(pathext.empty() ? L".com;.exe;.bat;.cmd" : pathext)))
      if (e == L".com" || e == L".exe" || e == L".bat" || e == L".cmd") v.push_back(e);
    return v;
  }();
  if (std::find(known.begin(), known.end(), lower(base.extension().wstring())) != known.end() && is_file(base)) return base;
  for (const auto& e : known)
    if (fs::path p = base.wstring() + e; is_file(p)) return p;
  if (is_file(base)) {
    const std::string magic = first_bytes(base, 2);
    if (magic == "MZ" || magic == "#!") return base;
  }
  return {};
}

fs::path find_command(const fs::path& name, const fs::path& cwd) {
  if (name.has_parent_path() || name.has_root_path()) return in_directory(name.is_absolute() ? name : cwd / name);
  for (const auto& dir : split(environment(L"PATH"))) {
    const fs::path d = dir;
    if (!d.is_absolute()) continue;
    if (auto p = in_directory(d / name); !p.empty()) return p;
  }
  return {};
}

}  // namespace

WindowsCommand resolve_command(const std::vector<std::string>& argv, const std::wstring& cwd) {
  WindowsCommand out;
  fs::path target = find_command(wide(argv.front()), cwd);
  if (target.empty()) {
    out.error = "command not found: " + argv.front();
    return out;
  }
  std::vector<std::wstring> args;
  for (std::size_t i = 1; i < argv.size(); ++i) args.push_back(wide(argv[i]));

  const std::wstring ext = lower(target.extension().wstring());
  if (ext == L".bat" || ext == L".cmd") {
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    out.application = std::wstring(system) + L"\\cmd.exe";
    out.line = L"cmd.exe /e:ON /v:OFF /d /c \"" + quote(target.wstring());
    for (const auto& a : args) out.line += L" " + batch_quote(a);
    out.line += L"\"";
    return out;
  }
  if (first_bytes(target, 2) == "#!") {  // #!/usr/bin/env bash, #!/bin/sh, #!/usr/bin/python3 -u
    const std::string head = first_bytes(target, 512);
    std::vector<std::string> words;
    std::string word;
    for (const char c : head.substr(2, head.find_first_of("\r\n") - 2) + " ") {
      if (c != ' ' && c != '\t') word += c;
      else if (!word.empty()) words.push_back(std::exchange(word, {}));
    }
    auto base = [](const std::string& s) { return s.substr(s.find_last_of('/') + 1); };
    if (!words.empty() && base(words.front()) == "env") words.erase(words.begin());
    while (!words.empty() && words.front().starts_with("-")) words.erase(words.begin());  // env -S
    const fs::path interpreter = words.empty() ? fs::path() : find_command(wide(base(words.front())), cwd);
    if (interpreter.empty()) {
      out.error = "interpreter not found for script " + argv.front() + (words.empty() ? "" : ": " + words.front());
      return out;
    }
    args.insert(args.begin(), target.wstring());
    for (std::size_t i = words.size(); i-- > 1;) args.insert(args.begin(), wide(words[i]));
    target = interpreter;
  }
  out.application = target.wstring();
  out.line = quote(out.application);
  for (const auto& a : args) out.line += L" " + quote(a);
  return out;
}

}  // namespace wz
