//
// FILE            ckanRegisterTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The seam: the plugin registered, started, given resources and stopped as the broker does it
//
#include <stdio.h>                                    // snprintf, FILE
#include <string.h>                                   // memset

#include "mocks.h"                                    // strdupMock, freadMock
#include "ckanTest.h"                                 // driver, driverStart, portal*

extern void bridgeRegister(BridgeDriver* driverP);

#define CONFIG "{ \"ckan\": { \"server\": { \"url\": \"http://portal\" } } }"
#define PAGE(records) "{\"success\":true,\"result\":{\"records\":[" records "]}}"
#define ASKED(id, limit) "http://portal/api/3/action/datastore_search?resource_id=" id "&limit=" limit "&offset=0&sort=_id 30000 30000 Accept=application/json\n"



COR_TEST(registerFillsWhatTheBrokerHas)
{
  BridgeDriver old = { 0 };

  bridgeRegister(&old);                               // a broker from before the handshake: no channelAddInfo slot
  COR_CHECK_STR(old.alias, "ckan");
  COR_CHECK(old.channelAddInfo == NULL);
  COR_CHECK(old.channelAdd != NULL);
  COR_CHECK(old.publish == NULL);                     // nothing is written to a portal
  COR_CHECK_INT(old.abiVersion, BRIDGE_ABI_VERSION);
  COR_CHECK_STR(old.versionInfo(), "ckan 0.1.0 (CKAN Action API: datastore_search; mode once)");

  BridgeDriver current = { .abiVersion = BRIDGE_ABI_VERSION };
  bridgeRegister(&current);
  COR_CHECK(current.channelAddInfo != NULL);
}



COR_TEST(aResourceReadAndHandedOver)
{
  COR_CHECK_INT(driverStart(CONFIG), BRIDGE_OK);
  portalAnswers(200, PAGE("{\"_id\":1,\"Name\":\"Fan Pier\"},{\"_id\":2,\"Name\":null}"));
  COR_CHECK_INT(driver.channelAdd("stations", BridgeChannelTopic, BridgeDirectionIn), BRIDGE_OK);
  COR_CHECK(testBrokerAwait("sampleIn ckan stations {\"_id\":2,\"Name\":null} 0\n", 2000));

  portalAnswers(200, PAGE("{\"_id\":3,\"Seen\":\"1970-01-01T00:00:01Z\"}"));
  COR_CHECK_INT(driver.channelAddInfo("seen", BridgeChannelTopic, BridgeDirectionIn,
                                      "[{\"key\":\"mode\",\"value\":\"once\"},{\"key\":\"pageSize\",\"value\":\"32000\"},{\"key\":\"timeColumn\",\"value\":\"Seen\"}]"), BRIDGE_OK);
  COR_CHECK(testBrokerAwait("sampleIn ckan seen {\"_id\":3,\"Seen\":\"1970-01-01T00:00:01Z\"} 1000000000\n", 2000));

  COR_CHECK_STR(portalAsked(), ASKED("stations", "100") ASKED("seen", "32000"));
  COR_CHECK_INT(driver.channelDel("nowhere"), BRIDGE_NOT_FOUND);
  driverEnd();
  COR_CHECK_STR(testBrokerSaid(), "sampleIn ckan stations {\"_id\":1,\"Name\":\"Fan Pier\"} 0\n"
                                  "sampleIn ckan stations {\"_id\":2,\"Name\":null} 0\n"
                                  "sampleIn ckan seen {\"_id\":3,\"Seen\":\"1970-01-01T00:00:01Z\"} 1000000000\n");
}



COR_TEST(aRecordTheBrokerDoesNotTake)
{
  COR_CHECK_INT(driverStart(CONFIG), BRIDGE_OK);
  testBrokerAnswer = BRIDGE_NOT_FOUND;                // a warning, and the read goes on
  portalAnswers(200, PAGE("{\"_id\":1},{\"_id\":2}"));
  COR_CHECK_INT(driver.channelAdd("a", BridgeChannelTopic, BridgeDirectionIn), BRIDGE_OK);
  COR_CHECK(testBrokerAwait("sampleIn ckan a {\"_id\":2} 0\n", 2000));
  driverEnd();
}



//
// refused - a channelInfo with this key and value: refused, with this reason
//
static void refused(const char* key, const char* value, const char* reason)
{
  char info[1024];
  char said[1024];

  snprintf(info, sizeof(info), "[{\"key\":\"%s\",\"value\":\"%s\"}]", key, value);
  snprintf(said, sizeof(said), "channelStatusIn ckan r 1 %s\n", reason);
  testBrokerForget();
  COR_CHECK_INT(driver.channelAddInfo("r", BridgeChannelTopic, BridgeDirectionIn, info), BRIDGE_BAD_INPUT);
  COR_CHECK_STR(testBrokerSaid(), said);
}

COR_TEST(aRefusedChannelSaysWhy)
{
  char longName[257];

  memset(longName, 'c', 256);
  longName[256] = 0;

  COR_CHECK_INT(driverStart(CONFIG), BRIDGE_OK);

  COR_CHECK_INT(driver.channelAdd("s", BridgeChannelService, BridgeDirectionIn), BRIDGE_UNSUPPORTED);
  COR_CHECK_INT(driver.channelAdd("o", BridgeChannelTopic, BridgeDirectionOut), BRIDGE_UNSUPPORTED);
  COR_CHECK_INT(driver.channelAdd("b", BridgeChannelTopic, BridgeDirectionBoth), BRIDGE_UNSUPPORTED);
  COR_CHECK_INT(driver.channelAdd("a/b", BridgeChannelTopic, BridgeDirectionIn), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(driver.channelAddInfo("i", BridgeChannelTopic, BridgeDirectionIn, "{}"), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(driver.channelAddInfo("j", BridgeChannelTopic, BridgeDirectionIn, "[{\"key\":1,\"value\":2}]"), BRIDGE_BAD_INPUT);
  COR_CHECK_STR(testBrokerSaid(), "channelStatusIn ckan s 1 this bridge reads resources - a service or an action is not one\n"
                                  "channelStatusIn ckan o 1 this bridge reads resources, and writes none - a DataChannel is inbound\n"
                                  "channelStatusIn ckan b 1 this bridge reads resources, and writes none - a DataChannel is inbound\n"
                                  "channelStatusIn ckan a/b 1 not a CKAN resource id - a UUID or a DataStore alias: letters, digits, '.', '_', '-'\n"
                                  "channelStatusIn ckan i 1 channelInfo is not an array of {key, value}\n"
                                  "channelStatusIn ckan j 1 unknown channelInfo key '' (mode, pageSize, timeColumn)\n");

  refused("mode", "poll", "mode 'poll' is not built yet - 'once' is");
  refused("mode", "push", "mode 'push' is not built yet - 'once' is");
  refused("mode", "always", "mode 'always' - the modes are once, poll and push, and once is the one built");
  refused("pageSize", "",      "pageSize '' - an integer from 1 to 32000");
  refused("pageSize", "0",     "pageSize '0' - an integer from 1 to 32000");
  refused("pageSize", "32001", "pageSize '32001' - an integer from 1 to 32000");
  refused("pageSize", "20x",   "pageSize '20x' - an integer from 1 to 32000");
  refused("timeColumn", "",       "timeColumn - the name of a column");
  refused("timeColumn", longName, "timeColumn - the name of a column");
  refused("Authorization", "x", "'Authorization' in channelInfo - an API key goes in server.apiKey (or server.apiKeyEnv): channelInfo is shown on GET /ngsi-ld/ex/v1/dataChannels");
  refused("qos", "1", "unknown channelInfo key 'qos' (mode, pageSize, timeColumn)");

  testBrokerForget();
  testBroker.abiVersion = 11;                         // a broker with no channelStatusIn: the log has the reason
  COR_CHECK_INT(driver.channelAdd("s", BridgeChannelService, BridgeDirectionIn), BRIDGE_UNSUPPORTED);
  COR_CHECK_STR(testBrokerSaid(), "");

  COR_CHECK_STR(portalAsked(), "");
  driverEnd();
}



static char* noCopy(const char* s)
{
  (void) s;
  return NULL;
}

static size_t halfRead(void* buf, size_t size, size_t n, FILE* fP)
{
  (void) buf;
  (void) size;
  (void) fP;
  return n / 2;
}

COR_TEST(aConfigurationThatCannotBeUsed)
{
  COR_CHECK_INT(driverStart("{}"), BRIDGE_ERR);
  COR_CHECK_INT(driverStart("{ \"ckan\": {} }"), BRIDGE_ERR);
  COR_CHECK_INT(driver.init(NULL, &testBroker), BRIDGE_ERR);
  COR_CHECK_INT(driver.init("/no/such/file", &testBroker), BRIDGE_ERR);

  freadMock = halfRead;
  COR_CHECK_INT(driverStart(CONFIG), BRIDGE_ERR);
}



COR_TEST(noMemoryForChannelInfo)
{
  COR_CHECK_INT(driverStart(CONFIG), BRIDGE_OK);
  strdupMock = noCopy;
  COR_CHECK_INT(driver.channelAddInfo("a", BridgeChannelTopic, BridgeDirectionIn, "[]"), BRIDGE_ERR);   // not BRIDGE_BAD_INPUT: nothing is wrong with it
  COR_CHECK_STR(testBrokerSaid(), "channelStatusIn ckan a 1 out of memory\n");
  strdupMock = NULL;
  driverEnd();
}
