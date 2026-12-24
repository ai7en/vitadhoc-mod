/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 VitAdhoc contributors */
/* selfup_fetch.c -- see selfup_fetch.h. */
#include "selfup_fetch.h"

#include <stdio.h>
#include <string.h>

static int request(su_fetch *f, const char *url)
{
   NpHttpsRequest rq;
   NpHttpsError err = NP_HTTPS_OK;
   memset(&rq, 0, sizeof(rq));
   rq.url = url;
   rq.file_path = f->path;
   rq.max_file = f->max;
   rq.connect_timeout_ms = 20000;
   rq.io_timeout_ms = 30000;
   rq.total_timeout_ms = NP_HTTPS_MAX_FILE_TIMEOUT_MS;
   f->h = np_https_start(&rq, &err);
   if (!f->h)
   {
      snprintf(f->why, sizeof(f->why), "start %s", np_https_error_name(err));
      return -1;
   }
   return 0;
}

int su_fetch_start(su_fetch *f, const char *url, const char *path, uint32_t max)
{
   memset(f, 0, sizeof(*f));
   if (!url || !path || strlen(path) >= sizeof(f->path) || !max)
   {
      snprintf(f->why, sizeof(f->why), "bad request");
      return -1;
   }
   snprintf(f->path, sizeof(f->path), "%s", path);
   f->max = max;
   return request(f, url);
}

int su_fetch_poll(su_fetch *f)
{
   static char next[NP_HTTPS_MAX_URL + 1];
   NpHttpsResult r;
   int rc;
   if (!f->h)
      return -1;
   rc = np_https_poll(f->h, &r);
   if (rc == 0)
   {
      f->got = (unsigned long)r.bytes_received;
      return 0;
   }
   if (rc < 0)
   {
      f->h = 0;
      snprintf(f->why, sizeof(f->why), "cancelled");
      return -1;
   }
   if (r.error == NP_HTTPS_OK)
   {
      f->got = (unsigned long)r.bytes_received;
      np_https_release(f->h);
      f->h = 0;
      if (r.http_status != 200)
      {
         snprintf(f->why, sizeof(f->why), "status %d", r.http_status);
         return -1;
      }
      return 1;
   }
   if (r.error == NP_HTTPS_E_REDIRECT && r.location &&
       !strncmp(r.location, "https://", 8) && f->hops < SU_FETCH_HOPS)
   {
      snprintf(next, sizeof(next), "%s", r.location);
      np_https_release(f->h);
      f->h = 0;
      f->hops++;
      return request(f, next) == 0 ? 0 : -1;
   }
   snprintf(f->why, sizeof(f->why), "%s %d %.60s",
            np_https_error_name(r.error), r.http_status, r.message);
   np_https_release(f->h);
   f->h = 0;
   return -1;
}

void su_fetch_cancel(su_fetch *f)
{
   if (!f->h)
      return;
   np_https_cancel(f->h);
   np_https_release(f->h);
   f->h = 0;
}
