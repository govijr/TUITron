// Ed25519 signatures (RFC 8032) and SHA-512, for signing app updates. Self-contained, so
// the updater has no crypto library to bundle. Signing is constant-time; verifying uses public
// data only. Messages are streamed, so an update of any size is never read into memory whole.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace tuihost::sign {

using Seed = std::array<uint8_t, 32>;       // the private key
using PublicKey = std::array<uint8_t, 32>;
using Signature = std::array<uint8_t, 64>;

class Sha512 {
 public:
  Sha512();
  void update(const void* data, size_t len);
  std::array<uint8_t, 64> finish();

 private:
  void block(const uint8_t* p);
  uint64_t h_[8];
  uint8_t buf_[128];
  size_t used_ = 0;
  uint64_t total_ = 0;
};

// A message given in pieces: calls `chunk` for each in order, and returns false if it couldn't
// read it all. Signing reads it twice.
using Reader = std::function<bool(const std::function<void(const uint8_t*, size_t)>& chunk)>;
Reader from_memory(std::string_view data);
Reader from_file(const std::filesystem::path& file);
// One message, then some bytes after it.
Reader followed_by(Reader message, std::string after);

PublicKey public_key(const Seed& seed);
std::optional<Signature> sign(const Seed& seed, const Reader& message);
bool verify(const PublicKey& key, const Signature& sig, const Reader& message);

// A new private key from the OS's random source.
std::optional<Seed> generate();

std::string base64(const uint8_t* data, size_t len);
template <size_t N>
std::string base64(const std::array<uint8_t, N>& a) {
  return base64(a.data(), N);
}
// Decodes base64, ignoring whitespace. Nothing if it isn't base64.
std::optional<std::string> unbase64(std::string_view text);
// Exactly N bytes of base64, such as a key or a signature.
template <size_t N>
std::optional<std::array<uint8_t, N>> from_base64(std::string_view text) {
  const auto bytes = unbase64(text);
  if (!bytes || bytes->size() != N) return std::nullopt;
  std::array<uint8_t, N> out{};
  for (size_t i = 0; i < N; ++i) out[i] = static_cast<uint8_t>((*bytes)[i]);
  return out;
}

}  // namespace tuihost::sign
