// Ed25519 and SHA-512 against published test vectors (RFC 8032 section 7.1, FIPS 180-2).
#include <cstdio>
#include <string>

#include "sign.hpp"

using namespace tuihost::sign;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x)))

static std::string hex(const uint8_t* p, size_t n) {
  std::string s;
  char b[3];
  for (size_t i = 0; i < n; ++i) std::snprintf(b, sizeof b, "%02x", p[i]), s += b;
  return s;
}
template <size_t N>
static std::array<uint8_t, N> unhex(const char* h) {
  std::array<uint8_t, N> a{};
  for (size_t i = 0; i < N; ++i) std::sscanf(h + 2 * i, "%2hhx", &a[i]);
  return a;
}
static std::string bytes(const char* h) {
  std::string s;
  for (; h[0] && h[1]; h += 2) {
    unsigned v;
    std::sscanf(h, "%2x", &v);
    s += static_cast<char>(v);
  }
  return s;
}

int main() {
  {
    Sha512 h;
    h.update("abc", 3);
    const auto d = h.finish();
    CHECK(hex(d.data(), 64) ==
          "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    Sha512 e;  // two blocks, fed in odd pieces
    const std::string m = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    for (size_t i = 0; i < m.size(); i += 7) e.update(m.data() + i, std::min<size_t>(7, m.size() - i));
    const auto f = e.finish();
    CHECK(hex(f.data(), 64) ==
          "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909");
  }
  struct Vector {
    const char *seed, *pub, *msg, *sig;
  } vectors[] = {
      {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
       "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
      {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
       "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
      {"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
       "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
  };
  for (const auto& v : vectors) {
    const auto seed = unhex<32>(v.seed);
    const auto pub = public_key(seed);
    CHECK(hex(pub.data(), 32) == v.pub);
    const std::string msg = bytes(v.msg);
    const auto sig = sign(seed, from_memory(msg));
    CHECK(sig && hex(sig->data(), 64) == v.sig);
    if (!sig) continue;
    CHECK(verify(pub, *sig, from_memory(msg)));
    CHECK(!verify(pub, *sig, from_memory(msg + "x")));  // another message
    auto bad = *sig;
    bad[10] ^= 1;
    CHECK(!verify(pub, bad, from_memory(msg)));  // a changed signature
    bad = *sig;
    bad[40] ^= 1;
    CHECK(!verify(pub, bad, from_memory(msg)));
    auto other = pub;
    other[0] ^= 1;
    CHECK(!verify(other, *sig, from_memory(msg)));  // another key
  }
  // S + L is the same signature mathematically, but must be refused (no second valid signature).
  {
    const auto seed = unhex<32>(vectors[0].seed);
    auto sig = *sign(seed, from_memory(""));
    const uint8_t L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10};
    int c = 0;
    for (int i = 0; i < 32; ++i) {
      const int s = sig[32 + i] + L[i] + c;
      sig[32 + i] = static_cast<uint8_t>(s), c = s >> 8;
    }
    CHECK(!verify(public_key(seed), sig, from_memory("")));
  }
  // New keys, a long message in pieces, base64 both ways.
  {
    const auto seed = generate();
    CHECK(seed.has_value());
    std::string big(3'000'000, 'x');
    for (size_t i = 0; i < big.size(); i += 4096) big[i] = static_cast<char>(i);
    const auto sig = sign(*seed, from_memory(big));
    CHECK(sig && verify(public_key(*seed), *sig, from_memory(big)));
    const std::string b = base64(*sig);
    CHECK(from_base64<64>(b) == sig);
    CHECK(!from_base64<32>(b));
    CHECK(!unbase64("ab$c") && !unbase64("QQ==QQ"));
    CHECK(base64(reinterpret_cast<const uint8_t*>("hello"), 5) == "aGVsbG8=");
  }
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures ? 1 : 0;
}
