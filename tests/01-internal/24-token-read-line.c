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
 * Regression test for the out-of-bounds array index in token_read_LINE()
 * (src/onion/request_parser.c), reported as GitHub issue #318.
 *
 * When a header value line is empty and terminated by a bare LF, the line
 * tokenizer leaves token->pos == 0 and then reads token->str[token->pos - 1]:
 *
 *     if (token->str[token->pos - 1] == '\r')   // token->str[-1]
 *
 * token->str is the first member of the heap-allocated onion_token, so this
 * reads one byte before the allocation (and would write there if the byte
 * happened to be '\r').  It is reachable from an unauthenticated request.
 *
 * The issue's payload is the 7-byte "GET \n:\n".  The same path is reached
 * with an otherwise valid request line and an empty header value, e.g.
 * "GET / HTTP/1.1\nX:\n".
 *
 * This is detected by AddressSanitizer / UndefinedBehaviorSanitizer as a
 * heap-buffer-overflow READ (or "index -1 out of bounds for type 'char[8192]'").
 * In a plain build the read lands on adjacent heap metadata and is silent, so
 * run this test with a sanitizer build to observe the failure.
 */

#include <stdlib.h>
#include <string.h>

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

static void feed_request(const char *request) {
  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_new(ok_handler, NULL, NULL));

  onion_request *req = onion_request_new(lp);

  INFO("Feeding %zu bytes", strlen(request));
  int ret = onion_request_write(req, request, strlen(request));
  INFO("onion_request_write() returned %d", ret);

  /* On a correct build the malformed request must not raise an internal error. */
  FAIL_IF_EQUAL_INT(ret, OCS_INTERNAL_ERROR);

  onion_request_free(req);
  onion_free(server);
}

void t01_token_read_LINE_empty_value_line() {
  INIT_LOCAL();

  /* Exact payload from issue #318. */
  feed_request("GET \n:\n");

  /* Same defect through an otherwise well-formed request line. */
  feed_request("GET / HTTP/1.1\nX:\n");

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_token_read_LINE_empty_value_line();

  END();
}
