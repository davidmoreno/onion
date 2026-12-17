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
 * Regression test for an out-of-bounds read and POST value corruption in the
 * multipart/form-data parser (src/onion/request_parser.c,
 * parse_POST_multipart_data()).
 *
 * When a partial boundary has matched and the next byte does not match, the
 * parser has to re-emit the bytes that it thought were part of the boundary.
 * Those bytes are the beginning of multipart->boundary, but the vulnerable
 * code copies from the *current* (mismatching) position instead:
 *
 *     if (multipart->pos != 0) {
 *       ...
 *       memcpy(d, p, multipart->pos);   // p is the mismatching byte!
 *       d += multipart->pos;
 *
 * p points at the byte that failed to match, so memcpy() reads multipart->pos
 * bytes forward from there.  The attacker picks a long boundary and makes the
 * mismatching byte land at the end of a read/segment, which makes the copy
 * read past the end of the buffer (heap-buffer-overflow under AddressSanitizer;
 * in the server it is the 1500-byte stack buffer of onion_http_read_ready()).
 * The copied bytes are also written into the POST value, so stale memory from
 * earlier requests on the same worker thread can be reflected back to the
 * client.  Even without the out-of-bounds read, the restored value contains
 * the wrong bytes and duplicates the mismatching character.
 *
 * The correct restoration is the matched prefix of multipart->boundary.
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

#define TOKEN_LEN 300
#define MATCH_LEN 295

static char mp_token[TOKEN_LEN + 1];

static void init_token(void) {
  memset(mp_token, 'B', TOKEN_LEN);
  mp_token[TOKEN_LEN] = '\0';
}

static onion_connection_status ok_handler(void *data, onion_request * req,
                                          onion_response * res) {
  return OCS_PROCESSED;
}

/*
 * Build the body of the multipart POST.
 *
 * Layout:
 *   --<token>\r\n
 *   Content-Disposition: form-data; name="a"\r\n
 *   \r\n
 *   \r\n--<MATCH_LEN * 'B'>Z              <- value: matches MATCH_LEN+4 bytes
 *                                            of the boundary, then mismatches
 *   [\r\n--<token>--]                      <- optional closing boundary
 */
static char *build_body(int with_end, size_t *out_len) {
  const char *start_fmt = "--%s\r\n";
  const char *part_hdr =
      "Content-Disposition: form-data; name=\"a\"\r\n\r\n";
  const char *end_fmt = "\r\n--%s--";

  size_t start_len = 2 + TOKEN_LEN + 2;
  size_t hdr_len = strlen(part_hdr);
  size_t value_len = 2 + 2 + MATCH_LEN + 1;    /* \r\n-- + Bs + Z */
  size_t end_len = with_end ? (2 + 2 + TOKEN_LEN + 2) : 0;

  size_t total = start_len + hdr_len + value_len + end_len;
  char *body = malloc(total + 1);
  if (!body)
    abort();

  char *q = body;
  q += sprintf(q, start_fmt, mp_token);
  memcpy(q, part_hdr, hdr_len);
  q += hdr_len;
  memcpy(q, "\r\n--", 4);
  q += 4;
  memset(q, 'B', MATCH_LEN);
  q += MATCH_LEN;
  *q++ = 'Z';
  if (with_end) {
    q += sprintf(q, end_fmt, mp_token);
  }
  *q = '\0';

  if ((size_t)(q - body) != total)
    abort();

  *out_len = total;
  return body;
}

void t01_multipart_partial_boundary_oob_read() {
  INIT_LOCAL();

  init_token();

  char header[1024];
  int header_len = snprintf(header, sizeof(header),
                            "POST / HTTP/1.1\r\n"
                            "Content-Type: multipart/form-data; boundary=%s\r\n"
                            "Content-Length: 4096\r\n\r\n", mp_token);
  FAIL_IF_NOT(header_len > 0);

  /*
   * Body ends right at the mismatching 'Z', so the first matching-boundary
   * segment has 299 bytes of partial boundary (4 + 295) followed by 'Z'.
   * The vulnerable memcpy(d, p, multipart->pos) reads 299 bytes starting at
   * 'Z', i.e. 298 bytes past the end of this exact-sized allocation.
   * AddressSanitizer reports a heap-buffer-overflow READ here.
   */
  size_t body_len = 0;
  char *body = build_body(0, &body_len);

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_new(ok_handler, NULL, NULL));
  onion_request *req = onion_request_new(lp);

  int ret = onion_request_write(req, header, header_len);
  FAIL_IF_EQUAL_INT(ret, OCS_REQUEST_READY);
  FAIL_IF_EQUAL_INT(ret, OCS_INTERNAL_ERROR);

  ret = onion_request_write(req, body, body_len);
  INFO("onion_request_write() returned %d", ret);
  /* Incomplete multipart (no closing boundary): must simply wait for more. */
  FAIL_IF_NOT_EQUAL_INT(ret, OCS_NEED_MORE_DATA);

  onion_request_free(req);
  onion_free(server);
  free(body);

  END_LOCAL();
}

void t02_multipart_partial_boundary_value_correct() {
  INIT_LOCAL();

  init_token();

  char header[1024];
  int header_len = snprintf(header, sizeof(header),
                            "POST / HTTP/1.1\r\n"
                            "Content-Type: multipart/form-data; boundary=%s\r\n"
                            "Content-Length: 4096\r\n\r\n", mp_token);
  FAIL_IF_NOT(header_len > 0);

  size_t body_len = 0;
  char *body = build_body(1, &body_len);

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_new(ok_handler, NULL, NULL));
  onion_request *req = onion_request_new(lp);

  int ret = onion_request_write(req, header, header_len);
  FAIL_IF_EQUAL_INT(ret, OCS_REQUEST_READY);

  ret = onion_request_write(req, body, body_len);
  INFO("onion_request_write() returned %d", ret);
  FAIL_IF_NOT_EQUAL_INT(ret, OCS_REQUEST_READY);

  const char *value = onion_request_get_post(req, "a");
  INFO("Parsed POST value length: %zu", value ? strlen(value) : 0);

  /* Expected value is exactly what was sent: "\r\n--" + 295 'B's + 'Z'. */
  char expected[4 + MATCH_LEN + 1 + 1];
  memcpy(expected, "\r\n--", 4);
  memset(expected + 4, 'B', MATCH_LEN);
  expected[4 + MATCH_LEN] = 'Z';
  expected[4 + MATCH_LEN + 1] = '\0';

  FAIL_IF(value == NULL);
  if (value) {
    FAIL_IF_NOT_EQUAL_INT((int)strlen(value), (int)strlen(expected));
    FAIL_IF_NOT_EQUAL_STR(value, expected);
  }

  onion_request_free(req);
  onion_free(server);
  free(body);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_multipart_partial_boundary_oob_read();
  t02_multipart_partial_boundary_value_correct();

  END();
}
