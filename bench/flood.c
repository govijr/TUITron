// Prints a lot of coloured log lines, then asks the terminal where the cursor is. The answer comes only once everything
// before it has been read, so the time is the terminal's own, whatever terminal it is.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
static double now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }
int main(int c, char** v) {
  size_t mb = c > 1 ? atoi(v[1]) : 100, total = mb * 1000000, cap = 4000000, n = 0; char* b = malloc(cap + 400); int line = 0;
  const char* lv[] = {"\033[32mINFO \033[0m", "\033[33mWARN \033[0m", "\033[36mDEBUG\033[0m", "\033[31mERROR\033[0m"};
  while (n < cap) n += sprintf(b + n, "\033[90m12:%02d:%02d.%03d\033[0m %s worker-%02d  request %08x handled in %d ms, %d rows\r\n", line / 60 % 60, line % 60, line * 7 % 1000, lv[line % 7 == 0 ? 1 : line % 23 == 0 ? 3 : line % 3 ? 0 : 2], line % 16, line * 2654435761u, line * 13 % 400, line * 31 % 9000), line++;
  struct termios o, r; tcgetattr(0, &o); r = o; cfmakeraw(&r); tcsetattr(0, TCSANOW, &r); usleep(1200000);
  double t0 = now(); size_t sent = 0; long lines = 0;
  while (sent < total) { size_t k = total - sent < n ? total - sent : n; for (size_t a = 0; a < k;) { ssize_t w = write(1, b + a, k - a); if (w <= 0) return 1; a += w; } sent += k; }
  write(1, "\033[6n", 4); char q; do if (read(0, &q, 1) != 1) return 1; while (q != 'R');
  double t1 = now(), ms = t1 - t0; lines = (long)((double)line * sent / n);
  FILE* f = fopen(getenv("FLOOD_OUT") ? getenv("FLOOD_OUT") : "/tmp/flood.txt", "a"); fprintf(f, "%.1f %ld %.2f %.2f\n", ms, lines, t0, t1); fclose(f);
  tcsetattr(0, TCSANOW, &o); if (getenv("STAY")) { sleep(30); } return 0;
}
