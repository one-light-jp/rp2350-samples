// 素数を数えて、かかった時間を出す。Linux のふつうのプログラム
#include <stdio.h>
#include <stdlib.h>
#include <sys/utsname.h>
#include <time.h>

int main(int argc, char **argv) {
  unsigned limit = argc > 1 ? strtoul(argv[1], NULL, 0) : 10000, count = 1;
  struct timespec a, b;
  struct utsname u;

  uname(&u);
  printf("Hello from %s %s (%s)\n", u.sysname, u.release, u.machine);
  clock_gettime(CLOCK_MONOTONIC, &a);
  for (unsigned n = 3; n < limit; n += 2) {
    int prime = 1;
    for (unsigned d = 3; d * d <= n; d += 2) {
      if (n % d == 0) { prime = 0; break; }
    }
    count += prime;
  }
  clock_gettime(CLOCK_MONOTONIC, &b);
  printf("%u primes below %u, %ld ms\n", count, limit,
         (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000));
  return 0;
}
