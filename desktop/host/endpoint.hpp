// Where other programs of this user reach the app: a Unix socket, or a named pipe on Windows. A thread does the
// reading and writing, so the window never waits for the other side.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tuihost {

class Endpoint {
 public:
  // Something that happened to a client: it connected (no data), sent data, or went away (closed).
  struct Chunk {
    int client = 0;
    std::string data;
    bool closed = false;
  };

  // wake is called from the thread when there's something to take.
  explicit Endpoint(std::function<void()> wake);
  ~Endpoint();
  Endpoint(const Endpoint&) = delete;
  Endpoint& operator=(const Endpoint&) = delete;

  // Only this user's programs can connect, `most` at a time. False, with the reason, if it can't listen.
  bool listen(const std::string& path, int most, std::string& error);

  // The rest are for one thread, the main one.
  std::vector<Chunk> take();
  void send(int client, const std::string& data);
  // Closes a connection at once. No closed chunk comes for it.
  void close(int client);

 private:
  struct Impl;
  std::unique_ptr<Impl> p_;
};

}  // namespace tuihost
