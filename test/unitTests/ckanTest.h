#ifndef TEST_CKANTEST_H_
#define TEST_CKANTEST_H_

//
// FILE            ckanTest.h
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What the unit tests share: a portal - corRest's client replaced, its answers the test's - and the plugin registered
// and started as the broker does it. (The client itself, against a portal that listens, is what test/funcTests runs.)
//
#include "corBase/corUnitTest.h"                      // COR_TEST, COR_CHECK*
#include "corBridge/BridgeDriver.h"                   // BridgeDriver
#include "corBridge/bridgeTestBroker.h"               // testBroker, testBrokerSaid, testBrokerAwait



// -----------------------------------------------------------------------------
//
// The portal
//
// portalAnswers says what the next request gets, in order: a status and a body, or status 0: no connection, body the
// client's words for it (NULL: none). A request with no answer left waits - until portalForget, which has it fail.
//
extern void        portalAnswers(int status, const char* body);
extern bool        portalAwait(int requests, int timeoutMs);   // until that many have arrived
extern const char* portalAsked(void);                          // the requests so far, a line each: URL, timeouts, headers
extern void        portalForget(void);



// -----------------------------------------------------------------------------
//
// The plugin - "driver" once driverStart is called: bridgeRegister, and init with a file that holds config
//
extern BridgeDriver  driver;
extern int           driverStart(const char* config);
extern void          driverEnd(void);                 // close, and the portal's requests forgotten

#endif  // TEST_CKANTEST_H_
