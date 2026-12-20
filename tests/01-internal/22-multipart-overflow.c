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
 * Regression test for an unauthenticated multipart/form-data heap buffer
 * overflow in src/onion/request_parser.c.
 *
 * prepare_POST() allocates the multipart scratch area using the *declared*
 * Content-Length:
 *
 *     allocation = Content-Length + sizeof(onion_multipart_buffer)
 *                  + boundary_length + 2
 *     multipart->data  = allocation + sizeof(...) + boundary_length + 1
 *     -> usable data region = Content-Length - 3 bytes
 *
 * parse_POST_multipart_content_type() copies each part's `name=` /
 * `filename=` metadata into that same region and advances multipart->data,
 * but it never decrements multipart->post_total_size for those copies (only
 * body bytes decrement it).  The only guard is:
 *
 *     if (l > multipart->post_total_size) reject;
 *
 * so the copy length is measured against a budget that does not account for
 * the space already consumed by earlier part names.  On top of that,
 * onion_request_write() processes every byte it is handed without ever
 * comparing the received body length against Content-Length.
 *
 * Consequently a client that declares a small Content-Length but sends a
 * larger multipart body can walk multipart->data past the end of the
 * allocation and then trigger an out-of-bounds memcpy() at
 * request_parser.c:595.  Before the fix this aborts the process (glibc
 * "malloc(): ..." abort) or is caught by AddressSanitizer as a
 * heap-buffer-overflow; both happen before any request handler runs.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <onion/onion.h>
#include <onion/request.h>
#include <onion/response.h>
#include <onion/handler.h>
#include <onion/log.h>

#include "../ctest.h"
#include "buffer_listen_point.h"

static int handler_called = 0;

static onion_connection_status overflow_handler(void *data,
                                                onion_request * req,
                                                onion_response * res) {
  handler_called = 1;
  return OCS_PROCESSED;
}

static char *make_filled_string(size_t len, char c) {
  char *s = malloc(len + 1);
  if (!s)
    abort();
  memset(s, c, len);
  s[len] = '\0';
  return s;
}

/*
 * Append one multipart part with an empty body.
 *
 * Wire format produced (matching what the parser expects):
 *
 *   [ "--end\r\n" is written by the first call ]
 *   Content-Disposition: form-data; name="<value>"\r\n
 *   \r\n
 *   \r\n--end\r\n          (or "\r\n--end--" for the last part)
 *
 * The parser copies the value into the shared buffer and advances its data
 * cursor by strlen(value) + 4 bytes: strlen(value) + 3 for the name copy
 * (quote stripping included) plus 1 for the terminating NUL written by the
 * body parser.
 */
static void add_part(char **body, size_t *len, size_t *cap, const char *value,
                     int last) {
  const char *prefix = "Content-Disposition: form-data; name=\"";
  const char *suffix = last ? "\"\r\n\r\n\r\n--end--"
                            : "\"\r\n\r\n\r\n--end\r\n";
  size_t plen = strlen(prefix);
  size_t vlen = strlen(value);
  size_t slen = strlen(suffix);
  size_t need = *len + plen + vlen + slen + 1;

  if (!*body) {
    *cap = need * 2;
    *body = malloc(*cap);
    if (!*body)
      abort();
    memcpy(*body, "--end\r\n", 7);
    *len = 7;
  } else if (need > *cap) {
    *cap = need * 2;
    *body = realloc(*body, *cap);
    if (!*body)
      abort();
  }

  memcpy(*body + *len, prefix, plen);
  *len += plen;
  memcpy(*body + *len, value, vlen);
  *len += vlen;
  memcpy(*body + *len, suffix, slen);
  *len += slen;
  (*body)[*len] = '\0';
}

/*
 * The declared Content-Length. The multipart scratch area only offers
 * (declared - 3) usable data bytes, yet the request body we send is much
 * larger, which onion_request_write() happily feeds to the parser.
 */
#define DECLARED_CL 8000

void t01_multipart_name_heap_overflow() {
  INIT_LOCAL();

  const size_t declared = DECLARED_CL;
  /* multipart->data region is exactly (declared - 3) bytes. */
  const size_t region = declared - 3;

  char *body = NULL;
  size_t body_len = 0, body_cap = 0;

  /*
   * Part 1 (filler): advance the data cursor to exactly region end.
   * Each part advances the cursor by strlen(value) + 4, so choose
   * value length = region - 4. Its own copy stays inside the region.
   */
  char *filler = make_filled_string(region - 4, 'A');
  add_part(&body, &body_len, &body_cap, filler, 0);
  free(filler);

  /*
   * Part 2 (trigger): l = strlen(value) + 3 == declared, so the
   * "l > post_total_size" check passes (post_total_size is still the full
   * declared length) and memcpy() writes `declared` bytes starting exactly
   * at the end of the allocation.
   */
  char *trigger = make_filled_string(declared - 3, 'B');
  add_part(&body, &body_len, &body_cap, trigger, 1);
  free(trigger);

  /* Sanity check on the fixture: we lie about Content-Length. */
  INFO("declared Content-Length=%zu, multipart body sent=%zu",
       declared, body_len);
  FAIL_IF_NOT_EQUAL_INT((int)declared, (int)DECLARED_CL);
  FAIL_IF_NOT(body_len > declared);

  char header[512];
  int header_len = snprintf(header, sizeof(header),
                            "POST / HTTP/1.1\r\n"
                            "Content-Type: multipart/form-data; boundary=end\r\n"
                            "Content-Length: %zu\r\n\r\n", declared);
  FAIL_IF_NOT(header_len > 0);

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server,
                         onion_handler_new(overflow_handler, NULL, NULL));

  onion_request *req = onion_request_new(lp);

  /*
   * On a vulnerable build the second write corrupts the heap and either the
   * sanitizer reports a heap-buffer-overflow at request_parser.c:595 or
   * glibc aborts while allocating; in both cases this test binary dies and
   * ctest reports a failure.
   *
   * On a fixed build the over-long body must be rejected safely: the parser
   * returns an error status and the application handler is never invoked
   * with an over-long / truncated body.
   */
  int ret = onion_request_write(req, header, header_len);
  FAIL_IF_EQUAL_INT(ret, OCS_REQUEST_READY);    /* headers alone are not a request */

  ret = onion_request_write(req, body, body_len);

  INFO("onion_request_write() returned %d, handler_called=%d", ret,
       handler_called);

  /* A correct implementation must not accept a body longer than the buffer. */
  FAIL_IF_EQUAL_INT(ret, OCS_REQUEST_READY);
  FAIL_IF_EQUAL_INT(handler_called, 1);

  onion_request_free(req);
  onion_free(server);
  free(body);

  END_LOCAL();
}

/*
 * A minimal Content-Length (3) still has to fit the boundary string and its
 * terminating NUL. Before the fix prepare_POST() allocated one byte short of
 * the layout it builds, so the boundary strcpy() NUL landed past the chunk.
 */
void t02_multipart_small_content_length_boundary_nul() {
  INIT_LOCAL();

  handler_called = 0;
  const char *header =
      "POST / HTTP/1.1\r\n"
      "Content-Type: multipart/form-data; boundary=abc\r\n"
      "Content-Length: 3\r\n\r\n";

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server,
                         onion_handler_new(overflow_handler, NULL, NULL));

  onion_request *req = onion_request_new(lp);
  int ret = onion_request_write(req, header, strlen(header));
  FAIL_IF_EQUAL_INT(ret, OCS_REQUEST_READY);

  const char *body = "--a";
  ret = onion_request_write(req, body, strlen(body));
  INFO("onion_request_write() returned %d, handler_called=%d", ret,
       handler_called);
  FAIL_IF_EQUAL_INT(ret, OCS_REQUEST_READY);
  FAIL_IF_EQUAL_INT(handler_called, 1);

  onion_request_free(req);
  onion_free(server);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_multipart_name_heap_overflow();
  t02_multipart_small_content_length_boundary_nul();

  END();
}
