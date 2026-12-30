// Ed25519 after the structure of TweetNaCl (public domain): field elements as 16 limbs of
// 16 bits, a Montgomery-ladder style scalar multiplication with constant-time swaps. The curve
// constants are computed at startup from their definitions rather than written out.
#include "sign.hpp"

#include <cstring>
#include <fstream>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <Security/SecRandom.h>
#endif
#endif

namespace tuihost::sign {

// ---- SHA-512 (FIPS 180-4) ----

namespace {
constexpr uint64_t K[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019,
    0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe, 0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2,
    0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3,
    0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65, 0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5,
    0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
    0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df,
    0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b, 0xa2bfe8a14cf10364, 0xa81a664bbc423001,
    0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8,
    0x19a4c116b8d2d0c8, 0x1e376c085141ab53, 0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb,
    0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
    0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b, 0xca273eceea26619c, 0xd186b8c721c0c207,
    0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6, 0x113f9804bef90dae, 0x1b710b35131c471b,
    0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a,
    0x5fcb6fab3ad6faec, 0x6c44198c4a475817};

inline uint64_t rotr(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }
}  // namespace

Sha512::Sha512()
    : h_{0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1,
         0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179} {}

void Sha512::block(const uint8_t* p) {
  uint64_t w[80];
  for (int i = 0; i < 16; ++i) {
    w[i] = 0;
    for (int k = 0; k < 8; ++k) w[i] = (w[i] << 8) | p[i * 8 + k];
  }
  for (int i = 16; i < 80; ++i) {
    const uint64_t s0 = rotr(w[i - 15], 1) ^ rotr(w[i - 15], 8) ^ (w[i - 15] >> 7);
    const uint64_t s1 = rotr(w[i - 2], 19) ^ rotr(w[i - 2], 61) ^ (w[i - 2] >> 6);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint64_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
  for (int i = 0; i < 80; ++i) {
    const uint64_t t1 = h + (rotr(e, 14) ^ rotr(e, 18) ^ rotr(e, 41)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    const uint64_t t2 = (rotr(a, 28) ^ rotr(a, 34) ^ rotr(a, 39)) + ((a & b) ^ (a & c) ^ (b & c));
    h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
  }
  h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e, h_[5] += f, h_[6] += g, h_[7] += h;
}

void Sha512::update(const void* data, size_t len) {
  const auto* p = static_cast<const uint8_t*>(data);
  total_ += len;
  while (len) {
    const size_t n = std::min(len, sizeof buf_ - used_);
    std::memcpy(buf_ + used_, p, n);
    used_ += n, p += n, len -= n;
    if (used_ == sizeof buf_) block(buf_), used_ = 0;
  }
}

std::array<uint8_t, 64> Sha512::finish() {
  const uint64_t bits = total_ * 8;
  const uint8_t one = 0x80, zero = 0;
  update(&one, 1);
  while (used_ != 112) update(&zero, 1);
  uint8_t len[16] = {};
  for (int i = 0; i < 8; ++i) len[15 - i] = static_cast<uint8_t>(bits >> (8 * i));
  update(len, 16);
  std::array<uint8_t, 64> out{};
  for (int i = 0; i < 8; ++i)
    for (int k = 0; k < 8; ++k) out[i * 8 + k] = static_cast<uint8_t>(h_[i] >> (56 - 8 * k));
  return out;
}

// ---- Messages ----

Reader from_memory(std::string_view data) {
  return [data](const std::function<void(const uint8_t*, size_t)>& chunk) {
    chunk(reinterpret_cast<const uint8_t*>(data.data()), data.size());
    return true;
  };
}

Reader from_file(const std::filesystem::path& file) {
  return [file](const std::function<void(const uint8_t*, size_t)>& chunk) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::vector<char> buf(1 << 20);
    while (in) {
      in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
      if (in.gcount() > 0) chunk(reinterpret_cast<const uint8_t*>(buf.data()), static_cast<size_t>(in.gcount()));
    }
    return in.eof();
  };
}

Reader followed_by(Reader message, std::string after) {
  return [message = std::move(message), after = std::move(after)](const std::function<void(const uint8_t*, size_t)>& chunk) {
    if (!message(chunk)) return false;
    chunk(reinterpret_cast<const uint8_t*>(after.data()), after.size());
    return true;
  };
}

// ---- The field GF(2^255 - 19) ----

namespace {
using gf = int64_t[16];

void set(gf o, const gf a) { std::memcpy(o, a, sizeof(gf)); }
void small(gf o, int64_t v) {
  std::memset(o, 0, sizeof(gf));
  o[0] = v;
}

void carry(gf o) {
  for (int i = 0; i < 16; ++i) {
    o[i] += (int64_t{1} << 16);
    const int64_t c = o[i] >> 16;
    o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
    o[i] -= c * (int64_t{1} << 16);
  }
}

void select(gf p, gf q, int b) {  // swaps p and q if b, in constant time
  const int64_t c = ~(static_cast<int64_t>(b) - 1);
  for (int i = 0; i < 16; ++i) {
    const int64_t t = c & (p[i] ^ q[i]);
    p[i] ^= t, q[i] ^= t;
  }
}

void pack(uint8_t* o, const gf n) {
  gf m, t;
  set(t, n);
  carry(t), carry(t), carry(t);
  for (int j = 0; j < 2; ++j) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; ++i) {
      m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
      m[i - 1] &= 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
    const int b = static_cast<int>((m[15] >> 16) & 1);
    m[14] &= 0xffff;
    select(t, m, 1 - b);
  }
  for (int i = 0; i < 16; ++i) {
    o[2 * i] = static_cast<uint8_t>(t[i] & 0xff);
    o[2 * i + 1] = static_cast<uint8_t>(t[i] >> 8);
  }
}

bool equal(const gf a, const gf b) {
  uint8_t c[32], d[32];
  pack(c, a), pack(d, b);
  return std::memcmp(c, d, 32) == 0;
}

int parity(const gf a) {
  uint8_t d[32];
  pack(d, a);
  return d[0] & 1;
}

void unpack(gf o, const uint8_t* n) {
  for (int i = 0; i < 16; ++i) o[i] = n[2 * i] + (static_cast<int64_t>(n[2 * i + 1]) << 8);
  o[15] &= 0x7fff;
}

void add(gf o, const gf a, const gf b) {
  for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i];
}
void sub(gf o, const gf a, const gf b) {
  for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i];
}
void mul(gf o, const gf a, const gf b) {
  int64_t t[31] = {};
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
  for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
  for (int i = 0; i < 16; ++i) o[i] = t[i];
  carry(o), carry(o);
}
void square(gf o, const gf a) { mul(o, a, a); }

void invert(gf o, const gf in) {  // in^(p-2)
  gf c;
  set(c, in);
  for (int a = 253; a >= 0; --a) {
    square(c, c);
    if (a != 2 && a != 4) mul(c, c, in);
  }
  set(o, c);
}

void pow2523(gf o, const gf in) {  // in^((p-5)/8)
  gf c;
  set(c, in);
  for (int a = 250; a >= 0; --a) {
    square(c, c);
    if (a != 1) mul(c, c, in);
  }
  set(o, c);
}

// The curve's constants, from their definitions: d = -121665/121666, sqrt(-1) = 2^((p-1)/4),
// and the base point, whose y is 4/5 and whose x is even.
struct Curve {
  gf zero{}, one{}, d, d2, sqrtm1, bx, by;
  Curve();
};
bool recover_x(gf x, const gf y, int sign, const Curve& k);

Curve::Curve() {
  small(one, 1);
  gf a, b;
  small(a, 121665), small(b, 121666);
  invert(b, b);
  mul(d, a, b);
  sub(d, zero, d);
  add(d2, d, d);
  gf two;
  small(two, 2);
  pow2523(sqrtm1, two);
  square(sqrtm1, sqrtm1);
  mul(sqrtm1, sqrtm1, two);
  small(a, 4), small(b, 5);
  invert(b, b);
  mul(by, a, b);
  recover_x(bx, by, 0, *this);
}

const Curve& curve() {
  static const Curve k;
  return k;
}

// x from y on the curve, with this parity. False if there's no such point.
bool recover_x(gf x, const gf y, int sign, const Curve& k) {
  gf num, den, den2, den4, den6, t, chk;
  square(num, y);
  mul(den, num, k.d);
  sub(num, num, k.one);  // y^2 - 1
  add(den, k.one, den);  // d y^2 + 1
  square(den2, den);
  square(den4, den2);
  mul(den6, den4, den2);
  mul(t, den6, num);
  mul(t, t, den);
  pow2523(t, t);
  mul(t, t, num);
  mul(t, t, den);
  mul(t, t, den);
  mul(x, t, den);
  square(chk, x);
  mul(chk, chk, den);
  if (!equal(chk, num)) mul(x, x, k.sqrtm1);
  square(chk, x);
  mul(chk, chk, den);
  if (!equal(chk, num)) return false;
  if (parity(x) != sign) sub(x, k.zero, x);
  return true;
}

// ---- Points, in extended coordinates (X, Y, Z, T) ----

using Point = gf[4];

void point_add(Point p, const Point q) {
  const Curve& k = curve();
  gf a, b, c, d, t, e, f, g, h;
  sub(a, p[1], p[0]);
  sub(t, q[1], q[0]);
  mul(a, a, t);
  add(b, p[0], p[1]);
  add(t, q[0], q[1]);
  mul(b, b, t);
  mul(c, p[3], q[3]);
  mul(c, c, k.d2);
  mul(d, p[2], q[2]);
  add(d, d, d);
  sub(e, b, a);
  sub(f, d, c);
  add(g, d, c);
  add(h, b, a);
  mul(p[0], e, f);
  mul(p[1], h, g);
  mul(p[2], g, f);
  mul(p[3], e, h);
}

void point_swap(Point p, Point q, int b) {
  for (int i = 0; i < 4; ++i) select(p[i], q[i], b);
}

void point_pack(uint8_t* r, Point p) {
  gf zi, tx, ty;
  invert(zi, p[2]);
  mul(tx, p[0], zi);
  mul(ty, p[1], zi);
  pack(r, ty);
  r[31] ^= static_cast<uint8_t>(parity(tx) << 7);
}

void scalar_mult(Point p, Point q, const uint8_t* s) {  // p = s * q; q is used up
  const Curve& k = curve();
  set(p[0], k.zero), set(p[1], k.one), set(p[2], k.one), set(p[3], k.zero);
  for (int i = 255; i >= 0; --i) {
    const int b = (s[i / 8] >> (i & 7)) & 1;
    point_swap(p, q, b);
    point_add(q, p);
    point_add(p, p);
    point_swap(p, q, b);
  }
}

void scalar_base(Point p, const uint8_t* s) {
  const Curve& k = curve();
  Point q;
  set(q[0], k.bx), set(q[1], k.by), set(q[2], k.one);
  mul(q[3], k.bx, k.by);
  scalar_mult(p, q, s);
}

// The negation of the point packed in p (verification wants -A).
bool unpack_negated(Point r, const uint8_t* p) {
  const Curve& k = curve();
  set(r[2], k.one);
  unpack(r[1], p);
  if (!recover_x(r[0], r[1], (p[31] >> 7) ^ 1, k)) return false;
  mul(r[3], r[0], r[1]);
  return true;
}

// ---- Scalars mod L, the group order 2^252 + 27742317777372353535851937790883648493 ----

constexpr int64_t L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                           0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

void mod_l(uint8_t* r, int64_t x[64]) {
  for (int i = 63; i >= 32; --i) {
    int64_t c = 0;
    int j;
    for (j = i - 32; j < i - 12; ++j) {
      x[j] += c - 16 * x[i] * L[j - (i - 32)];
      c = (x[j] + 128) >> 8;
      x[j] -= c * 256;
    }
    x[j] += c;
    x[i] = 0;
  }
  int64_t c = 0;
  for (int j = 0; j < 32; ++j) {
    x[j] += c - (x[31] >> 4) * L[j];
    c = x[j] >> 8;
    x[j] &= 255;
  }
  for (int j = 0; j < 32; ++j) x[j] -= c * L[j];
  for (int i = 0; i < 32; ++i) {
    x[i + 1] += x[i] >> 8;
    r[i] = static_cast<uint8_t>(x[i] & 255);
  }
}

void reduce(uint8_t* r /* 64 in, 32 out */) {
  int64_t x[64];
  for (int i = 0; i < 64; ++i) x[i] = r[i];
  std::memset(r, 0, 64);
  mod_l(r, x);
}

// Whether s < L, so each message has one valid signature (RFC 8032 requires the check).
bool canonical(const uint8_t* s) {
  for (int i = 31; i >= 0; --i) {
    if (s[i] < L[i]) return true;
    if (s[i] > L[i]) return false;
  }
  return false;  // equal to L
}

std::array<uint8_t, 64> expand(const Seed& seed) {
  Sha512 h;
  h.update(seed.data(), seed.size());
  auto d = h.finish();
  d[0] &= 248, d[31] &= 127, d[31] |= 64;
  return d;
}

void wipe(void* p, size_t n) {
  volatile auto* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}
}  // namespace

PublicKey public_key(const Seed& seed) {
  auto d = expand(seed);
  Point p;
  scalar_base(p, d.data());
  PublicKey pk{};
  point_pack(pk.data(), p);
  wipe(d.data(), d.size());
  return pk;
}

std::optional<Signature> sign(const Seed& seed, const Reader& message) {
  auto d = expand(seed);
  const PublicKey pk = public_key(seed);
  auto feed = [&](Sha512& h) { return message([&](const uint8_t* p, size_t n) { h.update(p, n); }); };

  Sha512 hr;
  hr.update(d.data() + 32, 32);
  if (!feed(hr)) return std::nullopt;
  auto r = hr.finish();
  reduce(r.data());
  Point p;
  scalar_base(p, r.data());
  Signature sig{};
  point_pack(sig.data(), p);

  Sha512 hh;
  hh.update(sig.data(), 32);
  hh.update(pk.data(), 32);
  if (!feed(hh)) return std::nullopt;
  auto h = hh.finish();
  reduce(h.data());
  int64_t x[64] = {};
  for (int i = 0; i < 32; ++i) x[i] = r[i];
  for (int i = 0; i < 32; ++i)
    for (int j = 0; j < 32; ++j) x[i + j] += h[i] * static_cast<int64_t>(d[j]);
  mod_l(sig.data() + 32, x);
  wipe(d.data(), d.size()), wipe(r.data(), r.size()), wipe(x, sizeof x);
  return sig;
}

bool verify(const PublicKey& key, const Signature& sig, const Reader& message) {
  if (!canonical(sig.data() + 32)) return false;
  Point a;
  if (!unpack_negated(a, key.data())) return false;
  Sha512 hh;
  hh.update(sig.data(), 32);
  hh.update(key.data(), 32);
  if (!message([&](const uint8_t* p, size_t n) { hh.update(p, n); })) return false;
  auto h = hh.finish();
  reduce(h.data());
  Point p, q;
  scalar_mult(p, a, h.data());  // -h A
  scalar_base(q, sig.data() + 32);  // S B
  point_add(p, q);
  uint8_t r[32];
  point_pack(r, p);
  return std::memcmp(r, sig.data(), 32) == 0;
}

std::optional<Seed> generate() {
  Seed s{};
#if defined(_WIN32)
  if (BCryptGenRandom(nullptr, s.data(), static_cast<ULONG>(s.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return std::nullopt;
#elif defined(__APPLE__)
  if (SecRandomCopyBytes(kSecRandomDefault, s.size(), s.data()) != errSecSuccess) return std::nullopt;
#else
  const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return std::nullopt;
  size_t got = 0;
  while (got < s.size()) {
    const ssize_t n = ::read(fd, s.data() + got, s.size() - got);
    if (n <= 0) break;
    got += static_cast<size_t>(n);
  }
  ::close(fd);
  if (got != s.size()) return std::nullopt;
#endif
  return s;
}

// ---- Base64 ----

std::string base64(const uint8_t* data, size_t len) {
  static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((len + 2) / 3 * 4);
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = static_cast<uint32_t>(data[i]) << 16;
    if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
    if (i + 2 < len) v |= data[i + 2];
    out += table[(v >> 18) & 63];
    out += table[(v >> 12) & 63];
    out += i + 1 < len ? table[(v >> 6) & 63] : '=';
    out += i + 2 < len ? table[v & 63] : '=';
  }
  return out;
}

std::optional<std::string> unbase64(std::string_view text) {
  std::string out;
  uint32_t acc = 0;
  int bits = 0;
  bool padding = false;
  for (char c : text) {
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
    if (c == '=') {
      padding = true;
      continue;
    }
    if (padding) return std::nullopt;  // data after padding
    int v;
    if (c >= 'A' && c <= 'Z') v = c - 'A';
    else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
    else if (c >= '0' && c <= '9') v = c - '0' + 52;
    else if (c == '+' || c == '-') v = 62;
    else if (c == '/' || c == '_') v = 63;
    else return std::nullopt;
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out += static_cast<char>((acc >> bits) & 0xff);
    }
  }
  if (bits >= 6) return std::nullopt;  // a stray character
  return out;
}

}  // namespace tuihost::sign
