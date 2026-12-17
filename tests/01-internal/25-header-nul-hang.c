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
 * Regression test for a remote unauthenticated denial-of-service in the
 * request header parser (src/onion/request_parser.c).
 *
 * parse_headers_VALUE_multiline_if_space() peeks the next byte with
 * token_peek_next_char(), which returns '\0' both when the buffer is
 * exhausted and when the input actually contains a NUL byte.  On a real NUL
 * byte the function returns OCS_NEED_MORE_DATA without consuming anything
 * and reinstalls itself as the parser:
 *
 *     char peek = token_peek_next_char(data);
 *     if (peek == 0) { req->parser = parse_headers_VALUE_multiline_if_space;
 *                      return OCS_NEED_MORE_DATA; }
 *
 * onion_request_write() loops while (odata.size > odata.pos) and retries the
 * same parser at the same position forever:
 *
 *     GET / HTTP/1.1\r\nHost: x\r\n\0
 *
 * A NUL byte immediately after a header line therefore pins one worker
 * thread at 100% CPU permanently; closing the socket does not stop it, and a
 * handful of such requests exhaust the default O_POOL thread pool.
 *
 * The parser must distinguish "no more data yet" from an actual NUL byte and
 * reject the request instead of spinning.  A SIGALRM guard turns the infinite
 * loop into a prompt test failure rather than a ctest timeout.
 */

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <onion/onion.h>
#include <onion/request.h>
#include <onion/response.h>
#include <onion/handler.h>
#include <onion/log.h>

#include "../ctest.h"
#include "buffer_listen_point.h"

static onion_connection_status ok_handler(void *data, onion_request * req,
                                          onion_response * res) {
  return OCS_PROCESSED;
}

/* Exit immediately (and thus fail the test) if the parser is still spinning. */
static void on_alarm(int sig) {
  static const char msg[] =
      "\nTIMEOUT: request parser hung on a NUL byte in the headers\n";
  (void)sig;
  if (write(STDERR_FILENO, msg, sizeof(msg) - 1) < 0) {
    /* nothing we can do */
  }
  _exit(124);
}

static int feed_request(const char *request, size_t len) {
  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_new(ok_handler, NULL, NULL));

  onion_request *req = onion_request_new(lp);

  signal(SIGALRM, on_alarm);
  alarm(10);
  int ret = onion_request_write(req, request, len);
  alarm(0);

  onion_request_free(req);
  onion_free(server);
  return ret;
}

void t01_header_value_nul_byte_hang() {
  INIT_LOCAL();

  /* Control: a well-formed request must still be accepted, proving both the
   * harness and the parser work and that the alarm guard does not misfire. */
  static const char good[] = "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
  int ret = feed_request(good, sizeof(good) - 1);
  FAIL_IF_NOT_EQUAL_INT(ret, OCS_REQUEST_READY);

  /* Exact payload from the report: a NUL byte right after the header line.
   * On the vulnerable parser this call never returns (alarm fires, _exit 124).
   * On a fixed parser the NUL is rejected as a bad request. */
  static const char bad[] = "GET / HTTP/1.1\r\nHost: x\r\n\0";
  INFO("Feeding request with embedded NUL (%zu bytes)", sizeof(bad) - 1);
  ret = feed_request(bad, sizeof(bad) - 1);
  INFO("onion_request_write() returned %d", ret);
  FAIL_IF(ret != OCS_INTERNAL_ERROR);

  /* A NUL directly after a bare-LF header line takes the same path. */
  static const char bad_lf[] = "GET / HTTP/1.1\nHost: x\n\0";
  INFO("Feeding request with embedded NUL after bare LF (%zu bytes)",
       sizeof(bad_lf) - 1);
  ret = feed_request(bad_lf, sizeof(bad_lf) - 1);
  INFO("onion_request_write() returned %d", ret);
  FAIL_IF(ret != OCS_INTERNAL_ERROR);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_header_value_nul_byte_hang();

  END();
}
