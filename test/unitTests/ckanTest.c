//
// FILE            ckanTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#define _GNU_SOURCE                                   // pthread_cond_clockwait
#include <pthread.h>                                  // pthread_mutex_*, pthread_cond_*
#include <stdio.h>                                    // snprintf, fopen, fputs
#include <stdlib.h>                                   // mkstemp
#include <string.h>                                   // memset, strlen
#include <time.h>                                     // clock_gettime
#include <unistd.h>                                   // unlink, close

#include "corRest/corRestClient.h"                    // corRestClient* - defined here

#include "ckanTest.h"                                 // Own interface

extern void bridgeRegister(BridgeDriver* driverP);

BridgeDriver  driver;

static pthread_mutex_t  portalMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t   portalCond  = PTHREAD_COND_INITIALIZER;
static struct { int status; const char* body; } answerV[32];
static int              answers;
static int              asked;                        // requests so far
static bool             gone;                         // portalForget: a request that waits fails
static char             said[16 * 1024];



// -----------------------------------------------------------------------------
//
// The client
//
void corRestClientRequestInit(CorRestClientRequest* req, CorRestVerb verb, const char* url, CorAlloc* allocP)
{
  memset(req, 0, sizeof(*req));
  req->verb    = verb;
  req->url     = (char*) url;
  req->allocP  = allocP;
  req->headerV = req->headers;
}

void corRestClientRequestHeader(CorRestClientRequest* req, const char* name, const char* value)
{
  req->headerV[req->headerCount].key     = (char*) name;
  req->headerV[req->headerCount++].value = (char*) value;
}

void corRestClientRequestTimeout(CorRestClientRequest* req, int connectMs, int requestMs)
{
  req->connectTimeoutMs = connectMs;
  req->requestTimeoutMs = requestMs;
}

int corRestClientSend(CorRestClientRequest* req, CorRestClientResponse* resp)
{
  int r = CORR_ERR_CLOSED;

  pthread_mutex_lock(&portalMutex);

  int len = strlen(said);
  len += snprintf(&said[len], sizeof(said) - len, "%s %d %d", req->url, req->connectTimeoutMs, req->requestTimeoutMs);
  for (int ix = 0; ix < req->headerCount; ix++)
    len += snprintf(&said[len], sizeof(said) - len, " %s=%s", req->headerV[ix].key, req->headerV[ix].value);
  snprintf(&said[len], sizeof(said) - len, "\n");

  int mine = asked++;
  pthread_cond_broadcast(&portalCond);

  while ((mine >= answers) && (gone == false))
    pthread_cond_wait(&portalCond, &portalMutex);

  if (mine < answers)
  {
    const char* body = answerV[mine].body;

    if (answerV[mine].status == 0)
    {
      r = CORR_ERR_CONNECT;
      snprintf(resp->errorDetail, sizeof(resp->errorDetail), "%s", (body != NULL) ? body : "");
    }
    else
    {
      r                = CORR_OK;
      resp->statusCode = answerV[mine].status;
      resp->body       = (char*) body;
      resp->bodyLen    = (body != NULL) ? strlen(body) : 0;
    }
  }

  pthread_mutex_unlock(&portalMutex);
  return r;
}

void corRestClientResponseCleanup(CorRestClientResponse* resp)
{
  resp->body = NULL;                                  // not to be read any more
}

void corRestClientRequestCleanup(CorRestClientRequest* req)
{
  (void) req;
}



// -----------------------------------------------------------------------------
//
// The portal
//
void portalAnswers(int status, const char* body)
{
  pthread_mutex_lock(&portalMutex);
  answerV[answers].status = status;
  answerV[answers].body   = body;
  answers += 1;
  pthread_cond_broadcast(&portalCond);
  pthread_mutex_unlock(&portalMutex);
}

bool portalAwait(int requests, int timeoutMs)
{
  struct timespec until;

  clock_gettime(CLOCK_MONOTONIC, &until);
  until.tv_sec  += timeoutMs / 1000 + 1;

  pthread_mutex_lock(&portalMutex);
  while ((asked < requests) && (pthread_cond_clockwait(&portalCond, &portalMutex, CLOCK_MONOTONIC, &until) == 0))
    ;
  bool there = (asked >= requests);
  pthread_mutex_unlock(&portalMutex);

  return there;
}

const char* portalAsked(void)
{
  static char copy[sizeof(said)];

  pthread_mutex_lock(&portalMutex);
  strcpy(copy, said);
  pthread_mutex_unlock(&portalMutex);
  return copy;
}

void portalForget(void)
{
  pthread_mutex_lock(&portalMutex);
  gone = true;
  pthread_cond_broadcast(&portalCond);
  pthread_mutex_unlock(&portalMutex);
}



// -----------------------------------------------------------------------------
//
// The plugin
//
int driverStart(const char* config)
{
  char  path[] = "/tmp/ckanTestXXXXXX";
  FILE* fP     = fdopen(mkstemp(path), "w");

  fputs(config, fP);
  fclose(fP);

  driver            = (BridgeDriver) { 0 };
  driver.abiVersion = BRIDGE_ABI_VERSION;
  bridgeRegister(&driver);

  int r = driver.init(path, &testBroker);
  unlink(path);
  return r;
}

void driverEnd(void)
{
  portalForget();
  driver.close();

  answers = 0;
  asked   = 0;
  gone    = false;
  said[0] = 0;
}
