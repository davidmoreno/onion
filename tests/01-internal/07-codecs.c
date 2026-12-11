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

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <onion/codecs.h>
#include <onion/block.h>
#include <onion/low.h>
#include <onion/log.h>

#include "../ctest.h"

void t01_codecs_base64_decode() {
  INIT_LOCAL();
  {
    /// Text from wikipedia. Leviathan by Hobbes.
    char *orig = "dGVz dDph YWE=\n";
    char *realtext = "test:aaa";

    int len;
    char *res = onion_base64_decode(orig, &len);
    FAIL_IF_NOT_EQUAL_STR(res, realtext);
    FAIL_IF_NOT_EQUAL_INT(len, 8);
    free(res);
  }
  // END_LOCAL();
  // return;
  {
    int len = 0;
    char *res;
    res = onion_base64_decode("", &len);
    FAIL_IF_NOT_EQUAL(res, NULL);
    FAIL_IF_NOT_EQUAL_INT(len, 0);
    res = onion_base64_decode("A", &len);
    FAIL_IF_NOT_EQUAL(res, NULL);
    FAIL_IF_NOT_EQUAL_INT(len, 0);
    res = onion_base64_decode("AA", &len);
    FAIL_IF_NOT_EQUAL(res, NULL);
    FAIL_IF_NOT_EQUAL_INT(len, 0);
    res = onion_base64_decode("AAA", &len);
    FAIL_IF_NOT_EQUAL(res, NULL);
    FAIL_IF_NOT_EQUAL_INT(len, 0);

    res = onion_base64_decode("MQ==", &len);
    FAIL_IF_NOT_EQUAL_STR(res, "1");
    FAIL_IF_NOT_EQUAL_INT(len, 1);
    free(res);
    res = onion_base64_decode("MTI=", &len);
    FAIL_IF_NOT_EQUAL_STR(res, "12");
    FAIL_IF_NOT_EQUAL_INT(len, 2);
    free(res);
    res = onion_base64_decode("MTIz", &len);
    FAIL_IF_NOT_EQUAL_STR(res, "123");
    FAIL_IF_NOT_EQUAL_INT(len, 3);
    free(res);
    res = onion_base64_decode("MTIzNA==", &len);
    FAIL_IF_NOT_EQUAL_STR(res, "1234");
    FAIL_IF_NOT_EQUAL_INT(len, 4);
    free(res);
    res = onion_base64_decode("MTIzNDU=", &len);
    FAIL_IF_NOT_EQUAL_STR(res, "12345");
    FAIL_IF_NOT_EQUAL_INT(len, 5);
    free(res);
    res = onion_base64_decode("11111", &len);
    FAIL_IF_NOT_EQUAL(res, NULL);
  }
  {
    /// Text from wikipedia. Leviathan by Hobbes.
    char *orig =
        "TWFuIGlzIGR pc3Rpbmd1aX NoZWQsIG5vdCBvbmx5IGJ5IGhpcy  ByZWFzb24sIGJ1dCBieSB0aGlz\n"
        "IHNpbmd 1bGFyIHBhc3Npb24gZnJ vbSBvdGhlciBhbmltYWxzLCB3 aGljaCBpcyBhIGx1c3Qgb2Yg\n"
        "dGhlIG1pbmQ sIHRoYXQgYnkgYSBwZXJzZXZlcmFuY2Ugb2 YgZGVsaWdodCBpbiB0aGUgY29udGlu\n"
        "dWVkIGF  uZCBpbmRlZmF0aWdhYmxlIGdlbmVyYXRpb24gb2Yga25vd2xlZGdlLCBleGNlZWRzIHRo\n"
        "ZSBzaG9ydCB2Z WhlbWVuY2Ugb2YgYW55IG Nhcm5hbCBw bGVhc3VyZS4=\n";
    char *realtext =
        "Man is distinguished, not only by his reason, but by this singular passion from other animals,"
        " which is a lust of the mind, that by a perseverance of delight in the continued and"
        " indefatigable generation of knowledge, exceeds the short vehemence of any carnal pleasure.";

    int l;
    char *res = onion_base64_decode(orig, &l);
    //fprintf(stderr,"l %d len %ld\n",l,strlen(realtext));
    FAIL_IF_NOT_EQUAL_INT(l, strlen(realtext));
    FAIL_IF_NOT_EQUAL_STR(res, realtext);
    free(res);
  }
  END_LOCAL();
}

void t02_codecs_base64_encode() {
  INIT_LOCAL();
  /// Text from wikipedia. Leviathan by Hobbes.
  char *orig =
      "TWFuIGlzIGRpc3Rpbmd1aXNoZWQsIG5vdCBvbmx5IGJ5IGhpcyByZWFzb24sIGJ1dCBieSB0aGlz\n"
      "IHNpbmd1bGFyIHBhc3Npb24gZnJvbSBvdGhlciBhbmltYWxzLCB3aGljaCBpcyBhIGx1c3Qgb2Yg\n"
      "dGhlIG1pbmQsIHRoYXQgYnkgYSBwZXJzZXZlcmFuY2Ugb2YgZGVsaWdodCBpbiB0aGUgY29udGlu\n"
      "dWVkIGFuZCBpbmRlZmF0aWdhYmxlIGdlbmVyYXRpb24gb2Yga25vd2xlZGdlLCBleGNlZWRzIHRo\n"
      "ZSBzaG9ydCB2ZWhlbWVuY2Ugb2YgYW55IGNhcm5hbCBwbGVhc3VyZS4=\n";
  char *realtext =
      "Man is distinguished, not only by his reason, but by this singular passion from other animals,"
      " which is a lust of the mind, that by a perseverance of delight in the continued and"
      " indefatigable generation of knowledge, exceeds the short vehemence of any carnal pleasure.";

  int l = strlen(realtext);
  char *res = onion_base64_encode(realtext, l);
  FAIL_IF_NOT_EQUAL(strlen(res), strlen(orig));
  FAIL_IF_NOT_EQUAL_STR(res, orig);
  free(res);

  END_LOCAL();
}

void t03_codecs_base64_encode_decode_10() {
  INIT_LOCAL();

  char text[11];
  int i, j;
  int l;
  for (i = 0; i < 10; i++) {
    //memset(text,0,sizeof(text));
    for (j = 0; j < i; j++)
      text[j] = '1' + j;
    text[j] = '\0';

    char *enc = onion_base64_encode(text, i);
    char *res = onion_base64_decode(enc, &l);
    //fprintf(stderr, "%s:%d Encoded '%s', is '%s', decoded as '%s'\n",__FILE__,__LINE__,text, enc, res);
    FAIL_IF_NOT_EQUAL(l, i);
    FAIL_IF(memcmp(res, text, l) != 0);
    free(res);
    free(enc);
  }

  END_LOCAL();
}

void t04_codecs_base64_encode_decode() {
  INIT_LOCAL();

  char text[1025];
  int tlength = 0;
  int i, j;
  int l;
  for (i = 0; i < 100; i++) {
    tlength = 1024 * (rand() / ((double)RAND_MAX));
    for (j = 0; j < tlength; j++)
      text[j] = rand() & 0x0FF;
    text[j] = 0;
    char *enc = onion_base64_encode(text, tlength);
    char *res = onion_base64_decode(enc, &l);
    FAIL_IF_NOT_EQUAL(l, tlength);
    FAIL_IF(memcmp(res, text, l) != 0);
    free(res);
    free(enc);
  }

  END_LOCAL();
}

// Just dont segfault
void t05_codecs_base64_decode_trash() {
  INIT_LOCAL();

  char text[1024];
  int tlength = 0;
  int i, j;
  int l;
  for (i = 0; i < 100; i++) {
    tlength = 1024 * (rand() / ((double)RAND_MAX));
    for (j = 0; j < tlength; j++)
      text[j] = rand() & 0x0FF;
    text[j] = 0;
    char *res = onion_base64_decode(text, &l);
    free(res);
  }

  END_LOCAL();
}

void t06_codecs_c_unicode() {
  INIT_LOCAL();

  const char *text = "\302Hola!";
  char *res = onion_c_quote_new(text);

  FAIL_IF_NOT_STRSTR(res, "\\302");
  FAIL_IF_NOT_STRSTR(res, "\\302Hola!");

  free(res);

  text = "€";
  res = onion_c_quote_new(text);

  FAIL_IF_NOT_STRSTR(text, "€");
  FAIL_IF_NOT_EQUAL_STR(res, "\"\\342\\202\\254\"");

  free(res);

  text = "\377";
  res = onion_c_quote_new(text);

  FAIL_IF_NOT_EQUAL_STR(res, "\"\\377\"");

  free(res);

  END_LOCAL();
}

void t07_codecs_html() {
  INIT_LOCAL();

  char *encoded = onion_html_quote("<\"Hello\"> Quote: '");
  FAIL_IF_NOT_EQUAL_STR(encoded, "&lt;&quot;Hello&quot;&gt; Quote: &#39;");
  free(encoded);

  // From bug #108 . Thanks bstarynk.
  encoded = onion_html_quote("/foo?xx=1&yy=2");
  FAIL_IF_NOT_EQUAL_STR(encoded, "/foo?xx=1&amp;yy=2");
  free(encoded);

  encoded = onion_html_quote("foo");
  FAIL_IF_NOT_EQUAL(encoded, NULL);
  free(encoded);

  END_LOCAL();
}

void t08_codecs_utf16() {
  INIT_LOCAL();

  onion_block *b = onion_block_new();
  onion_json_quote_add(b, "\xd8\x00\xdc\x00");
  FAIL_IF_NOT_EQUAL_STR(onion_block_data(b), "\xd8\x00\xdc\x00");
  onion_block_clear(b);

  onion_json_quote_add(b, "\x01\x02\b\f\n\r\t");
  FAIL_IF_NOT_EQUAL_STR(onion_block_data(b), "\\u0001\\u0002\\b\\f\\n\\r\\t");
  onion_block_clear(b);

  onion_block_free(b);

  END_LOCAL();
}

void t09_minimal_payload() {
  INIT_LOCAL();

  int l = -1;
  char *txt;

  txt = onion_base64_decode("YTpi", &l);
  FAIL_IF_NOT_EQUAL_INT(l, 3);
  FAIL_IF_NOT_EQUAL_STR("a:b", txt);
  onion_low_free(txt);

  l = -1;
  txt = onion_base64_decode("YQ==", &l);
  FAIL_IF_NOT_EQUAL_INT(l, 1);
  FAIL_IF_NOT_EQUAL_STR("a", txt);
  onion_low_free(txt);

  END_LOCAL();
}

// Regression: bytes >= 0x80 must not index past the 128-entry db64 table
// (global-buffer-overflow read in onion_base64_decode_get_next).
void t10_codecs_base64_decode_high_bytes() {
  INIT_LOCAL();

  int l = -1;
  char *txt = onion_base64_decode("\x80\x80\x80\x80", &l);
  FAIL_IF_EQUAL(txt, NULL);
  onion_low_free(txt);

  l = -1;
  txt = onion_base64_decode("AA\xff\xfe", &l);
  FAIL_IF_EQUAL(txt, NULL);
  onion_low_free(txt);

  END_LOCAL();
}

int main(int argc, char **argv) {
  START();

  t01_codecs_base64_decode();
  t02_codecs_base64_encode();
  t03_codecs_base64_encode_decode_10();
  t04_codecs_base64_encode_decode();
  t05_codecs_base64_decode_trash();
  t06_codecs_c_unicode();
  t07_codecs_html();
  t08_codecs_utf16();
  t09_minimal_payload();
  t10_codecs_base64_decode_high_bytes();

  END();
}
