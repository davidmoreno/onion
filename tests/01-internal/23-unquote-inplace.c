/**
  Onion HTTP server library
  Copyright (C) 2010-2018 David Moreno Montero and others

  This library is free software; you can redistribute it and/or
  modify it under the terms of, at your choice:

  a. the Apache License Version 2.0.

  b. the GNU General Public License as published by the
  Free Software Foundation; either version 2.0 of the License,
  or (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of both licenses, if not see
  <http://www.gnu.org/licenses/> and
  <http://www.apache.org/licenses/LICENSE-2.0>.
*/

/*
 * Regression test for the out-of-bounds read in onion_unquote_inplace()
 * (src/onion/codecs.c), reported as GitHub issue #317.
 *
 * onion_unquote_inplace() decodes %XX three characters at a time without
 * checking that the sequence is complete.  When the string ends in a bare
 * '%' or in '%X', it reads the byte(s) after the terminating NUL:
 *
 *     if (*r == '%') {
 *       r++;
 *       tmp[0] = *r++;   // may read the NUL
 *       tmp[1] = *r;     // may read past the NUL -> heap OOB read
 *     }
 *
 * The function runs on the request path (parse_headers_URL ->
 * onion_request_parse_query -> onion_unquote_inplace), so an unauthenticated
 * client can reach it with a request target such as "/%".
 *
 * t01 exercises the real request path.  It is detected by AddressSanitizer
 * as a heap-buffer-overflow READ at codecs.c:261.
 *
 * t02 makes the same read deterministically fatal without a sanitizer: the
 * decoded string is placed so its terminating NUL is the last byte before an
 * inaccessible guard page, so the stray read faults immediately.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <onion/onion.h>
#include <onion/request.h>
#include <onion/response.h>
#include <onion/handler.h>
#include <onion/codecs.h>
#include <onion/log.h>

#include "../ctest.h"
#include "buffer_listen_point.h"

static onion_connection_status ok_handler(void *data, onion_request * req,
                                          onion_response * res) {
  return OCS_PROCESSED;
}

/*
 * Builds a request with a request-target ending in a bare '%'.  Without the
 * fix this walks off the heap buffer allocated for req->fullpath.
 */
void t01_request_url_bare_percent() {
  INIT_LOCAL();

  const char *request = "GET /% HTTP/1.1\r\nHost: localhost\r\n\r\n";

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_new(ok_handler, NULL, NULL));

  onion_request *req = onion_request_new(lp);

  /*
   * On the vulnerable build AddressSanitizer aborts here with a
   * heap-buffer-overflow READ in onion_unquote_inplace (codecs.c:261).
   */
  int ret = onion_request_write(req, request, strlen(request));

  INFO("onion_request_write() returned %d", ret);
  FAIL_IF_EQUAL_INT(ret, OCS_INTERNAL_ERROR);

  onion_request_free(req);
  onion_free(server);

  END_LOCAL();
}

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#include <sys/mman.h>

/*
 * Returns a copy of `s` whose terminating NUL is the last readable byte
 * before an unmapped (PROT_NONE) guard page.  Any read past the NUL faults.
 */
static char *guarded_string(const char *s, void **base_out,
                            size_t * len_out) {
  long page = sysconf(_SC_PAGESIZE);
  if (page <= 0)
    return NULL;
  size_t pagesize = (size_t) page;
  size_t total = pagesize * 2;

  char *base = mmap(NULL, total, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (base == MAP_FAILED)
    return NULL;
  if (mprotect(base + pagesize, pagesize, PROT_NONE) != 0) {
    munmap(base, total);
    return NULL;
  }

  size_t n = strlen(s) + 1;
  char *p = base + pagesize - n;
  memcpy(p, s, n);

  *base_out = base;
  *len_out = total;
  return p;
}

void t02_unquote_inplace_guard_page() {
  INIT_LOCAL();

  /* Bare '%' (reads NUL then one past it) and '%X' (reads one past the NUL). */
  const char *cases[] = { "%", "%A", "/dir/%", "/dir/%4" };

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    void *base = NULL;
    size_t total = 0;
    char *buf = guarded_string(cases[i], &base, &total);
    if (!buf) {
      FAIL("Could not map a guarded page for '%s'", cases[i]);
      continue;
    }

    INFO("Decoding with a guard page right after the NUL: \"%s\"", cases[i]);

    /* On the vulnerable build this reads into the guard page and SIGSEGVs. */
    onion_unquote_inplace(buf);

    /* A fixed implementation returns normally; verify the NUL is intact. */
    FAIL_IF_NOT(strlen(buf) < (size_t) (total / 2));

    munmap(base, total);
    SUCCESS();
  }

  END_LOCAL();
}
#else
void t02_unquote_inplace_guard_page() {
  INIT_LOCAL();
  INFO("mmap guard pages unavailable; rely on ASan for t01 on this platform");
  END_LOCAL();
}
#endif

/* The fix must not change decoding of well-formed %XX sequences. */
void t03_unquote_inplace_valid() {
  INIT_LOCAL();

  char buf[64];
  strcpy(buf, "/a%20b%2Fc+d%41");
  onion_unquote_inplace(buf);
  FAIL_IF_NOT_EQUAL_STR(buf, "/a b/c dA");

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_request_url_bare_percent();
  t02_unquote_inplace_guard_page();
  t03_unquote_inplace_valid();

  END();
}
