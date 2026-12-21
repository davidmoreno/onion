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
 * Regression test for issue #311: the HTTPS handshake used to be done
 * synchronously in onion_https_request_init() on a blocking socket, looping
 * forever while gnutls_handshake() returned non-fatal GNUTLS_E_AGAIN. A
 * client that connected and sent nothing pinned a worker thread forever, so
 * with a single poller thread the whole server stopped answering.
 *
 * The handshake is now driven asynchronously from the poller, and the
 * connection is closed when the server timeout expires. This test:
 *  1. starts an HTTPS server with a single poller thread,
 *  2. opens a raw TCP connection and sends nothing (stalled handshake),
 *  3. checks that a normal TLS client is still served promptly,
 *  4. checks that the stalled connection is closed after the server timeout.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <gnutls/gnutls.h>

#include <onion/onion.h>
#include <onion/request.h>
#include <onion/response.h>
#include <onion/handler.h>
#include <onion/log.h>

#include "../ctest.h"

#define TEST_PORT "18089"

static void on_alarm(int sig) {
  static const char msg[] = "\nTIMEOUT: HTTPS handshake test hung\n";
  (void)sig;
  if (write(STDERR_FILENO, msg, sizeof(msg) - 1) < 0) {
    /* nothing we can do */
  }
  _exit(124);
}

static int try_connect(void) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(atoi(TEST_PORT));
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static onion_connection_status ok_handler(void *data, onion_request * req,
                                          onion_response * res) {
  onion_response_write0(res, "OK");
  return OCS_PROCESSED;
}

static void t01_stalled_handshake_does_not_block_server() {
  INIT_LOCAL();

  signal(SIGALRM, on_alarm);
  alarm(30);

  onion *o = onion_new(O_THREADED | O_DETACH_LISTEN | O_NO_SIGTERM);
  onion_set_max_threads(o, 1);
  onion_set_hostname(o, "127.0.0.1");
  onion_set_port(o, TEST_PORT);
  onion_set_timeout(o, 1000);
  onion_set_root_handler(o, onion_handler_new(ok_handler, NULL, NULL));
  FAIL_IF_NOT_EQUAL_INT(onion_set_certificate(o, O_SSL_CERTIFICATE_KEY,
                                              "mycert.pem", "mycert.pem"), 0);
  FAIL_IF_NOT_EQUAL_INT(onion_listen(o), 0);

  /* Connect a client that never sends a ClientHello. */
  int stalled = -1;
  for (int i = 0; i < 100 && stalled < 0; i++) {
    stalled = try_connect();
    if (stalled < 0)
      usleep(20000);
  }
  FAIL_IF(stalled < 0);
  if (stalled < 0) {
    onion_free(o);
    return;
  }

  /* While the stalled connection is pending, a normal HTTPS client must be
   * attended. With the single poller thread stuck in the old handshake loop
   * this would time out. */
  gnutls_session_t cs;
  gnutls_certificate_credentials_t cred;
  gnutls_global_init();
  gnutls_certificate_allocate_credentials(&cred);
  gnutls_init(&cs, GNUTLS_CLIENT);
  gnutls_set_default_priority(cs);
  gnutls_credentials_set(cs, GNUTLS_CRD_CERTIFICATE, cred);

  int fd = try_connect();
  FAIL_IF(fd < 0);
  struct timeval tv = { 3, 0 };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  gnutls_transport_set_ptr(cs, (gnutls_transport_ptr_t) (long)fd);

  int ret;
  do {
    ret = gnutls_handshake(cs);
  } while (ret < 0 && gnutls_error_is_fatal(ret) == 0
           && ret != GNUTLS_E_AGAIN && ret != GNUTLS_E_INTERRUPTED);
  INFO("client handshake ret=%d (%s)", ret, gnutls_strerror(ret));
  FAIL_IF_NOT_EQUAL_INT(ret, 0);

  if (ret == 0) {
    static const char request[] =
        "GET / HTTP/1.1\r\nHost: x\r\nConnection: Close\r\n\r\n";
    gnutls_record_send(cs, request, sizeof(request) - 1);
    char buf[2048];
    size_t off = 0;
    int got_ok = 0;
    while (off < sizeof(buf) - 1) {
      ssize_t r = gnutls_record_recv(cs, buf + off, sizeof(buf) - 1 - off);
      if (r <= 0)
        break;
      off += (size_t)r;
      buf[off] = '\0';
      if (strstr(buf, "OK")) {
        got_ok = 1;
        break;
      }
    }
    INFO("HTTPS response:\n%.200s", buf);
    FAIL_IF_NOT(got_ok);
  }

  gnutls_deinit(cs);
  gnutls_certificate_free_credentials(cred);
  close(fd);
  gnutls_global_deinit();

  /* The stalled connection must be closed once the server timeout expires
   * (1000 ms -> poller resolution 1 s). */
  struct pollfd pfd = {.fd = stalled, .events = POLLIN};
  int pr = poll(&pfd, 1, 4000);
  INFO("poll stalled: %d (revents %X)", pr, pfd.revents);
  FAIL_IF_NOT(pr > 0);
  char c;
  ssize_t n = recv(stalled, &c, 1, MSG_DONTWAIT);
  INFO("recv stalled: %zd (errno %d)", n, errno);
  FAIL_IF(n > 0);

  close(stalled);
  onion_listen_stop(o);
  onion_free(o);
  alarm(0);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_stalled_handshake_does_not_block_server();

  END();
}
