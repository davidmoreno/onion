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
 * Regression test for a stack buffer overflow in the static file shortcut
 * (src/onion/shortcuts.c, onion_shortcut_response_file()).
 *
 * The function builds the ETag in a 64-byte stack buffer:
 *
 *     char etag[64];
 *     onion_shortcut_etag(&st, etag);          // ~9 bytes, e.g. "0006-5F3A"
 *     const char *range = onion_request_get_header(request, "Range");
 *     if (range) {
 *       strncat(etag, range, sizeof(etag) - 1);  // BUG
 *     }
 *
 * strncat()'s third argument is the maximum number of bytes to *append*, not
 * the total buffer size.  etag already contains the ETag, so any Range header
 * longer than about 55 bytes writes attacker-controlled bytes past etag[64].
 * The length check on `range + 6` at line 209 runs only after this copy.
 *
 * The function is reachable without authentication from the static file
 * export handler (and webdav) for any existing file.  On a build with
 * AddressSanitizer it is a stack-buffer-overflow WRITE; distro builds with
 * _FORTIFY_SOURCE abort the whole server process ("buffer overflow
 * detected"), giving a remote DoS.
 *
 * The fix bounds the append to the space actually remaining in etag:
 *     strncat(etag, range, sizeof(etag) - strlen(etag) - 1);
 */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include <onion/onion.h>
#include <onion/request.h>
#include <onion/response.h>
#include <onion/handler.h>
#include <onion/handlers/exportlocal.h>
#include <onion/shortcuts.h>
#include <onion/log.h>

#include "../ctest.h"
#include "buffer_listen_point.h"

void t01_etag_range_header_stack_overflow() {
  INIT_LOCAL();

  char base[] = "/tmp/onion-etag-XXXXXX";
  if (!mkdtemp(base)) {
    perror("mkdtemp");
    abort();
  }

  char file_path[PATH_MAX];
  snprintf(file_path, sizeof(file_path), "%s/f.txt", base);

  FILE *f = fopen(file_path, "w");
  if (!f) {
    perror(file_path);
    abort();
  }
  fputs("PUBLIC", f);
  fclose(f);

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_export_local_new(base));

  /*
   * Range header: a valid "bytes=0-3" prefix followed by 100 spaces.
   * Total header value is 109 bytes; the old strncat() appends up to 63
   * bytes after the ~9-byte ETag into etag[64], overflowing the stack.
   * The trailing spaces are parsed harmlessly by atol() in the range logic.
   */
  const char *range = "bytes=0-3              "
      "                                                            "
      "                              ";

  char request[512];
  int len = snprintf(request, sizeof(request),
                     "GET /f.txt HTTP/1.1\r\nHost: x\r\nRange: %s\r\n\r\n",
                     range);
  FAIL_IF_NOT(len > 0 && len < (int)sizeof(request));

  onion_request *req = onion_request_new(lp);
  int ret = onion_request_write(req, request, len);
  INFO("onion_request_write() returned %d", ret);
  FAIL_IF_NOT_EQUAL_INT(ret, OCS_REQUEST_READY);

  onion_request_process(req);

  const char *buffer = onion_buffer_listen_point_get_buffer_data(req);
  INFO("Response:\n%.300s", buffer);

  /* A correct build answers the (still valid) range request with 206 and the
   * requested prefix of the file, instead of crashing or overflowing. */
  FAIL_IF_NOT_STRSTR(buffer, "206 Partial Content");
  FAIL_IF_NOT_STRSTR(buffer, "PUBL");

  onion_request_free(req);
  onion_free(server);

  unlink(file_path);
  rmdir(base);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_etag_range_header_stack_overflow();

  END();
}
