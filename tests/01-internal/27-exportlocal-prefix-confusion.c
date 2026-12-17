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
 * Regression test for a path-containment bug in the static file export handler
 * (src/onion/handlers/exportlocal.c, onion_handler_export_local_handler()).
 *
 * The handler resolves the requested path with realpath() and then checks
 * that it is inside the exported directory using a bare string prefix:
 *
 *     if (!ret || strncmp(realp, d->localpath, strlen(d->localpath)) != 0)
 *
 * strncmp() only compares characters, not path components.  When /srv/www is
 * exported, a sibling directory whose name shares the same prefix
 * (/srv/www-private, /srv/www2, /srv/www.bak, ...) passes the check:
 *
 *     GET /../www-private/secret.txt   -> 200 OK <secret>
 *
 * The URL decoder leaves ".." alone, so an unauthenticated client can read
 * files and list directories outside the exported tree (CWE-22).
 *
 * The containment check must require either the end of the resolved path or
 * a '/' right after the exported directory prefix.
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

static const char *do_request(onion_listen_point * lp, const char *path) {
  onion_request *req = onion_request_new(lp);

  char request[512];
  int len = snprintf(request, sizeof(request), "GET %s HTTP/1.1\r\nHost: x\r\n\r\n",
                     path);
  if (len <= 0 || len >= (int)sizeof(request))
    abort();

  int ret = onion_request_write(req, request, len);
  if (ret == OCS_REQUEST_READY)
    onion_request_process(req);
  else
    FAIL("Request %s was not parsed (status %d)", path, ret);

  const char *buffer = onion_buffer_listen_point_get_buffer_data(req);
  INFO("Response for %s:\n%.200s", path, buffer);

  /* The buffer belongs to req and is freed by onion_request_free(); duplicate
   * the part we care about so callers can inspect it after the request dies. */
  static char copy[4096];
  snprintf(copy, sizeof(copy), "%s", buffer);
  onion_request_free(req);
  return copy;
}

void t01_exportlocal_sibling_directory_leak() {
  INIT_LOCAL();

  char base[] = "/tmp/onion-exportlocal-XXXXXX";
  if (!mkdtemp(base)) {
    perror("mkdtemp");
    abort();
  }

  char www[PATH_MAX], priv[PATH_MAX];
  char index_path[PATH_MAX], secret_path[PATH_MAX];
  snprintf(www, sizeof(www), "%s/www", base);
  snprintf(priv, sizeof(priv), "%s/www-private", base);
  snprintf(index_path, sizeof(index_path), "%s/index.txt", www);
  snprintf(secret_path, sizeof(secret_path), "%s/secret.txt", priv);

  if (mkdir(www, 0755) || mkdir(priv, 0755)) {
    perror("mkdir");
    abort();
  }
  write_file(index_path, "PUBLIC");
  write_file(secret_path, "PRIVATE-SIBLING");

  onion *server = onion_new(0);
  onion_listen_point *lp = onion_buffer_listen_point_new();
  onion_add_listen_point(server, NULL, NULL, lp);
  onion_set_root_handler(server, onion_handler_export_local_new(www));

  /* Control: the exported file is served. */
  const char *pub = do_request(lp, "/index.txt");
  FAIL_IF_NOT_STRSTR(pub, "PUBLIC");
  FAIL_IF_STRSTR(pub, "PRIVATE-SIBLING");

  /* Sibling directory with the same prefix must NOT be reachable. */
  const char *leak = do_request(lp, "/../www-private/secret.txt");
  FAIL_IF_STRSTR(leak, "PRIVATE-SIBLING");

  /* URL-encoded traversal must not bypass the fixed check either. */
  const char *leak2 = do_request(lp, "/%2e%2e/www-private/secret.txt");
  FAIL_IF_STRSTR(leak2, "PRIVATE-SIBLING");

  /* Directory listing of the sibling must not expose its entries. */
  const char *list = do_request(lp, "/../www-private/");
  FAIL_IF_STRSTR(list, "secret.txt");

  onion_free(server);

  unlink(index_path);
  unlink(secret_path);
  rmdir(www);
  rmdir(priv);
  rmdir(base);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_exportlocal_sibling_directory_leak();

  END();
}
