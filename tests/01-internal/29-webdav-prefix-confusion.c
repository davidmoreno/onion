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
 * Regression test for the same prefix-only containment bug in the WebDAV
 * permission checker (src/onion/handlers/webdav.c,
 * onion_webdav_default_check_permissions()).
 *
 * The checker first rejects literal "/../" in the requested path and then
 * resolves the path with realpath() and verifies it with a bare string
 * prefix comparison:
 *
 *     if ((ret == 0) && strncmp(base, file, strlen(base)) != 0)
 *
 * When /srv/www is exported, a sibling directory whose name shares the same
 * prefix (/srv/www-private, /srv/www2, /srv/www.bak, ...) passes the check.
 * The "/../" filter does not prevent this: a symlink placed inside the
 * exported directory (e.g. www/private -> ../www-private) lets the client
 * request /private/secret.txt, which contains no "/../" but realpath()
 * resolves to the sibling /srv/www-private/secret.txt.  The WebDAV handler
 * then serves that file.
 *
 * The containment check must require either the terminating NUL or a '/'
 * immediately after the exported directory prefix, as in the exportlocal
 * handler fix.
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
#include <onion/handlers/webdav.h>
#include <onion/log.h>

#include "../ctest.h"
#include "buffer_listen_point.h"

static void write_file(const char *path, const char *contents) {
  FILE *f = fopen(path, "w");
  if (!f) {
    perror(path);
    abort();
  }
  fputs(contents, f);
  fclose(f);
}

void t01_webdav_symlink_to_sibling_directory_blocked() {
  INIT_LOCAL();

  char base[] = "/tmp/onion-webdav-XXXXXX";
  if (!mkdtemp(base)) {
    perror("mkdtemp");
    abort();
  }

  char www[PATH_MAX], priv[PATH_MAX];
  char index_path[PATH_MAX], secret_path[PATH_MAX], link_path[PATH_MAX];
  char requested[PATH_MAX];
  snprintf(www, sizeof(www), "%s/www", base);
  snprintf(priv, sizeof(priv), "%s/www-private", base);
  snprintf(index_path, sizeof(index_path), "%s/index.txt", www);
  snprintf(secret_path, sizeof(secret_path), "%s/secret.txt", priv);
  snprintf(link_path, sizeof(link_path), "%s/private", www);
  snprintf(requested, sizeof(requested), "%s/private/secret.txt", www);

  if (mkdir(www, 0755) || mkdir(priv, 0755)) {
    perror("mkdir");
    abort();
  }
  write_file(index_path, "PUBLIC");
  write_file(secret_path, "PRIVATE-SECRET");

  /* Symlink inside the exported directory pointing at a sibling directory
   * whose name shares the exported directory's prefix. */
  if (symlink(priv, link_path) != 0) {
    perror("symlink");
    abort();
  }

  /* Direct permission-check API: the legitimate file is allowed, the
   * symlink-resolved sibling must be denied. */
  FAIL_IF_NOT_EQUAL_INT(onion_webdav_default_check_permissions(www,
                                                               index_path,
                                                               NULL), 0);
  FAIL_IF_EQUAL_INT(onion_webdav_default_check_permissions(www, requested,
                                                           NULL), 0);

  /* End-to-end through the WebDAV handler: GET /private/secret.txt must not
   * return the sibling file's contents. */
  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_webdav(www, NULL));

  onion_request *req = onion_request_new(lp);
  static const char request[] =
      "GET /private/secret.txt HTTP/1.1\r\nHost: x\r\n\r\n";
  int ret = onion_request_write(req, request, sizeof(request) - 1);
  FAIL_IF_NOT_EQUAL_INT(ret, OCS_REQUEST_READY);
  onion_request_process(req);

  const char *buffer = onion_buffer_listen_point_get_buffer_data(req);
  INFO("WebDAV response:\n%.300s", buffer);
  FAIL_IF_NOT_STRSTR(buffer, "403 Forbidden");
  FAIL_IF_STRSTR(buffer, "PRIVATE-SECRET");

  onion_request_free(req);
  onion_free(server);

  unlink(link_path);
  unlink(index_path);
  unlink(secret_path);
  rmdir(www);
  rmdir(priv);
  rmdir(base);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_webdav_symlink_to_sibling_directory_blocked();

  END();
}
