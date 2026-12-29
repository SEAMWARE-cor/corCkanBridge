//
// FILE            ckanTransportTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The transport: the portal's settings, a resource read page by page, what a portal can answer, and a record's time
//
#include <stdio.h>                                    // snprintf
#include <stdlib.h>                                   // setenv, unsetenv
#include <string.h>                                   // memset, strcmp, strstr

#include "../../src/ckanTransport.h"                  // ckanTransport*, ckanTimeParse
#include "mocks.h"                                    // mallocMock, callocMock, strdupMock, pthread_createMock
#include "ckanTest.h"                                 // driver*, portal*

#define SERVER(members)        "{ \"ckan\": { \"server\": { " members " } } }"
#define URL                    "\"url\": \"http://portal\""
#define SEARCH(id, limit, off) "/api/3/action/datastore_search?resource_id=" id "&limit=" limit "&offset=" off "&sort=_id"
#define ASKED(id, limit, off)  "http://portal" SEARCH(id, limit, off) " 30000 30000 Accept=application/json\n"
#define PAGE(records)          "{\"success\":true,\"result\":{\"records\":[" records "]}}"
#define PAGEOF(records, rest)  "{\"success\":true,\"result\":{" rest ",\"records\":[" records "]}}"
#define PAGESIZE2              "[{\"key\":\"pageSize\",\"value\":\"2\"}]"



static int resourceAdd(const char* id, const char* info)
{
  return driver.channelAddInfo(id, BridgeChannelTopic, BridgeDirectionIn, info);
}



COR_TEST(serverIsChecked)
{
  const char* bad[] =
  {
    SERVER("\"timeoutMs\": 1000"),
    SERVER("\"url\": 7"),
    SERVER("\"url\": \"ftp://portal\""),
    SERVER("\"url\": \"portal\""),
    SERVER(URL ", \"apiKey\": \"k\", \"apiKeyEnv\": \"K\""),
    SERVER(URL ", \"apiKey\": \"\""),
    SERVER(URL ", \"apiKey\": 7"),
    SERVER(URL ", \"apiKeyEnv\": \"\""),
    SERVER(URL ", \"apiKeyEnv\": 7"),
    SERVER(URL ", \"apiKeyEnv\": \"CKAN_TEST_NO_SUCH_KEY\""),
    SERVER(URL ", \"apiKeyEnv\": \"CKAN_TEST_EMPTY_KEY\""),
    SERVER(URL ", \"timeoutMs\": 99"),
    SERVER(URL ", \"timeoutMs\": 600001"),
    SERVER(URL ", \"apiKey\": \"k\", \"timeoutMs\": \"1000\"")
  };

  setenv("CKAN_TEST_EMPTY_KEY", "", 1);
  for (int ix = 0; ix < (int) (sizeof(bad) / sizeof(bad[0])); ix++)
    COR_CHECK_INT(driverStart(bad[ix]), BRIDGE_ERR);

  char config[1200] = "{ \"ckan\": { \"server\": { \"url\": \"http://";   // 1025 characters: the request's URL would be cut
  int  len          = strlen(config);
  memset(&config[len], 'p', 1025 - 7);
  strcpy(&config[len + 1025 - 7], "\" } } }");
  COR_CHECK_INT(driverStart(config), BRIDGE_ERR);
}



COR_TEST(theKeyAndTheTimeoutAreSent)
{
  COR_CHECK_INT(driverStart(SERVER("\"url\": \"https://portal/data//\", \"apiKey\": \"k1\", \"timeoutMs\": 100, \"other\": 1")), BRIDGE_OK);
  portalAnswers(200, PAGE(""));
  resourceAdd("a.b_c-D9", NULL);
  COR_CHECK(portalAwait(1, 2000));
  COR_CHECK_STR(portalAsked(), "https://portal/data" SEARCH("a.b_c-D9", "100", "0") " 100 100 Accept=application/json Authorization=k1\n");
  driverEnd();

  setenv("CKAN_TEST_KEY", "k2", 1);
  COR_CHECK_INT(driverStart(SERVER(URL ", \"apiKeyEnv\": \"CKAN_TEST_KEY\"")), BRIDGE_OK);
  portalAnswers(200, PAGE(""));
  resourceAdd("a", NULL);
  COR_CHECK(portalAwait(1, 2000));
  COR_CHECK_STR(portalAsked(), "http://portal" SEARCH("a", "100", "0") " 30000 30000 Accept=application/json Authorization=k2\n");
  driverEnd();
}



COR_TEST(pageByPage)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);

  portalAnswers(200, PAGE("{\"_id\":1},{\"_id\":2}"));                    // no total: a page that is not full is the last
  portalAnswers(200, PAGE("7,{\"_id\":3}"));                             // and what is not a record is passed over
  portalAnswers(200, PAGE("{\"_id\":4}"));
  resourceAdd("short", PAGESIZE2);
  COR_CHECK(testBrokerAwait("{\"_id\":4}", 2000));

  portalAnswers(200, PAGEOF("{\"_id\":5},{\"_id\":6}", "\"total\":2"));   // a total: no request more than it takes
  resourceAdd("total", PAGESIZE2);
  COR_CHECK(testBrokerAwait("{\"_id\":6}", 2000));

  portalAnswers(200, PAGEOF("{\"_id\":7},{\"_id\":8}", "\"total\":4"));   // rows gone since: an empty page ends it
  portalAnswers(200, PAGEOF("", "\"total\":4"));
  resourceAdd("fewer", PAGESIZE2);
  COR_CHECK(portalAwait(6, 2000));

  driverEnd();
  COR_CHECK_STR(portalAsked(), "");
  COR_CHECK_STR(testBrokerSaid(), "sampleIn ckan short {\"_id\":1} 0\nsampleIn ckan short {\"_id\":2} 0\n"
                                  "sampleIn ckan short {\"_id\":3} 0\nsampleIn ckan short {\"_id\":4} 0\n"
                                  "sampleIn ckan total {\"_id\":5} 0\nsampleIn ckan total {\"_id\":6} 0\n"
                                  "sampleIn ckan fewer {\"_id\":7} 0\nsampleIn ckan fewer {\"_id\":8} 0\n");
}



//
// CKAN's ckan.datastore.search.rows_max: a limit above it is lowered, and the answer's "limit" says to what
//
COR_TEST(aPortalThatLowersTheLimit)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);

  portalAnswers(200, PAGEOF("{\"_id\":1}", "\"limit\":1,\"total\":2"));
  portalAnswers(200, PAGEOF("{\"_id\":2}", "\"limit\":1,\"total\":2"));
  resourceAdd("a", NULL);
  COR_CHECK(testBrokerAwait("sampleIn ckan a {\"_id\":2} 0\n", 2000));

  portalAnswers(200, PAGEOF("{\"_id\":3}", "\"limit\":1"));               // no total
  portalAnswers(200, PAGEOF("{\"_id\":4}", "\"limit\":1"));
  portalAnswers(200, PAGEOF("", "\"limit\":1"));
  resourceAdd("b", NULL);
  COR_CHECK(testBrokerAwait("sampleIn ckan b {\"_id\":4} 0\n", 2000));
  COR_CHECK(portalAwait(5, 2000));

  COR_CHECK_STR(portalAsked(), ASKED("a", "100", "0") ASKED("a", "100", "1") ASKED("b", "100", "0") ASKED("b", "100", "1") ASKED("b", "100", "2"));
  driverEnd();
}



//
// answered - what a resource says of itself when the portal's answer is this one
//
static void answered(int status, const char* body, const char* reason)
{
  char said[1024];

  testBrokerForget();
  portalAnswers(status, body);
  COR_CHECK_INT(resourceAdd("r", NULL), BRIDGE_OK);
  snprintf(said, sizeof(said), "channelStatusIn ckan r 1 %s\n", reason);
  COR_CHECK(testBrokerAwait("channelStatusIn", 2000));
  COR_CHECK_STR(testBrokerSaid(), said);
}

COR_TEST(whatAPortalCanAnswer)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);

  answered(404, "{\"success\":false,\"error\":{\"__type\":\"Not Found Error\",\"message\":\"Not found: x\"}}", "the portal answered 404 - Not Found Error: Not found: x");
  answered(409, "{\"success\":false,\"error\":{\"limit\":[\"Must be a natural number\"],\"__type\":\"Validation Error\"}}",
           "the portal answered 409 - Validation Error: Must be a natural number");
  answered(403, "{\"success\":false,\"error\":{\"__type\":\"Authorization Error\",\"x\":[],\"y\":[7]}}", "the portal answered 403 - Authorization Error");
  answered(400, "{\"success\":false,\"error\":{\"message\":\"Bad request\"}}", "the portal answered 400 - Bad request");
  answered(400, "{\"success\":false,\"error\":\"no\"}", "the portal answered 400, and not as CKAN's Action API does");
  answered(400, "\"Bad request - Action name not known\"", "the portal answered 400, and not as CKAN's Action API does");
  answered(200, "{\"success\":false}", "the portal answered 200, and not as CKAN's Action API does");
  answered(200, "{\"success\":\"true\"}", "the portal answered 200, and not as CKAN's Action API does");
  answered(200, "[]", "the portal answered 200, and not as CKAN's Action API does");
  answered(200, "{\"success\":true,\"result\":\"x\"}", "the portal's answer has no result.records - not a DataStore resource?");
  answered(200, "{\"success\":true,\"result\":{\"records\":\"x\"}}", "the portal's answer has no result.records - not a DataStore resource?");
  answered(301, "<html></html>", "the portal answered 301, and not with JSON");
  answered(204, NULL, "the portal answered 204, and not with JSON");

  driverEnd();
}



//
// Three tries: 1 s, then 3 s between them - and close does not wait for either
//
COR_TEST(aPortalThatIsNotThere)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);
  portalAnswers(0,   "Connection failed");
  portalAnswers(503, "{}");
  portalAnswers(0,   NULL);
  resourceAdd("a", NULL);
  COR_CHECK(testBrokerAwait("channelStatusIn ckan a 1 the portal cannot be reached: no answer (-2)\n", 6000));
  COR_CHECK_STR(portalAsked(), ASKED("a", "100", "0") ASKED("a", "100", "0") ASKED("a", "100", "0"));

  portalAnswers(500, "");
  resourceAdd("b", NULL);
  COR_CHECK(portalAwait(4, 2000));
  driver.close();                                     // while it waits to try again
  COR_CHECK_STR(testBrokerSaid(), "channelStatusIn ckan a 1 the portal cannot be reached: no answer (-2)\n");
  driverEnd();
}



//
// A resource taken away: while its request is out, while it waits in the queue, between two records
//
static CkanEndpoint config = { CkanModeOnce, 100, NULL };
static int          received;

static bool receiveAndDelete(const char* endpoint, const char* json, int64_t timeNs)
{
  (void) json;
  (void) timeNs;
  received += 1;
  ckanTransportEndpointDel(endpoint);
  return true;
}

static void status(const char* endpoint, bool carrying, const char* reason)
{
  testBroker.channelStatusIn("ckan", endpoint, carrying, reason);
}

COR_TEST(aResourceTakenAway)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);
  resourceAdd("a", NULL);
  COR_CHECK(portalAwait(1, 2000));                    // a's request is out
  resourceAdd("b", NULL);
  resourceAdd("c", NULL);
  resourceAdd("d", NULL);
  COR_CHECK_INT(driver.channelDel("a"), BRIDGE_OK);
  COR_CHECK_INT(driver.channelDel("c"), BRIDGE_OK);
  portalAnswers(404, "{}");                           // a's: nobody is told
  portalAnswers(200, PAGE("{\"_id\":2}"));
  portalAnswers(503, "");                             // d's: taken away before it is tried again
  COR_CHECK(portalAwait(3, 2000));
  COR_CHECK_INT(driver.channelDel("d"), BRIDGE_OK);
  resourceAdd("e", NULL);
  portalAnswers(200, PAGE("{\"_id\":5}"));
  COR_CHECK(testBrokerAwait("sampleIn ckan e {\"_id\":5} 0\n", 5000));
  COR_CHECK_STR(portalAsked(), ASKED("a", "100", "0") ASKED("b", "100", "0") ASKED("d", "100", "0") ASKED("e", "100", "0"));
  COR_CHECK_STR(testBrokerSaid(), "sampleIn ckan b {\"_id\":2} 0\nsampleIn ckan e {\"_id\":5} 0\n");
  resourceAdd("f", NULL);                             // out, and one in the queue, when the broker stops
  resourceAdd("g", NULL);
  driverEnd();
}

COR_TEST(aResourceTakenAwayBetweenTwoRecords)
{
  CorNode     url    = { .name = "url", .type = CorString, .value.s = "http://portal" };
  CorNode     server = { .type = CorObject, .value.head = &url };
  const char* why    = NULL;

  received = 0;
  COR_CHECK_INT(ckanTransportOpen(&server, receiveAndDelete, status), BRIDGE_OK);
  portalAnswers(200, PAGE("{\"_id\":1},{\"_id\":2}"));
  COR_CHECK_INT(ckanTransportEndpointAdd("a", &config, &why), BRIDGE_OK);
  COR_CHECK_INT(ckanTransportEndpointAdd("b", &config, &why), BRIDGE_OK);
  COR_CHECK(portalAwait(2, 2000));                    // b's request: a is done
  COR_CHECK_INT(received, 1);
  COR_CHECK_STR(testBrokerSaid(), "");
  portalForget();
  ckanTransportClose();
}



COR_TEST(resourceIds)
{
  char        name[202];
  const char* why = NULL;

  memset(name, 'a', 201);
  name[201] = 0;
  COR_CHECK_INT(ckanTransportEndpointAdd(NULL, &config, &why), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(ckanTransportEndpointAdd("",   &config, &why), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(ckanTransportEndpointAdd(name, &config, &why), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(ckanTransportEndpointAdd("a&limit=1", &config, &why), BRIDGE_BAD_INPUT);
  COR_CHECK_STR(why, "not a CKAN resource id - a UUID or a DataStore alias: letters, digits, '.', '_', '-'");
}



static int noThread(pthread_t* tidP, const pthread_attr_t* attrP, void* (*func)(void*), void* arg)
{
  (void) tidP;
  (void) attrP;
  (void) func;
  (void) arg;
  return 11;
}

COR_TEST(noReaderThread)
{
  pthread_createMock = noThread;
  COR_CHECK_INT(driverStart(SERVER(URL ", \"apiKey\": \"k\"")), BRIDGE_ERR);   // and nothing is left of it (valgrind)
}



static int mallocsLeft;

static void* noMoreMemory(size_t size)
{
  return (mallocsLeft-- > 0) ? __real_malloc(size) : NULL;
}

static void* noCalloc(size_t n, size_t size)
{
  (void) n;
  (void) size;
  return NULL;
}

static const char* noCopyOf;

static char* noCopy(const char* s)
{
  return (strcmp(s, noCopyOf) == 0) ? NULL : __real_strdup(s);
}

COR_TEST(noMemoryForTheServer)
{
  strdupMock = noCopy;
  noCopyOf   = "http://portal";
  COR_CHECK_INT(driverStart(SERVER(URL ", \"apiKey\": \"k\"")), BRIDGE_ERR);
  noCopyOf   = "k";
  COR_CHECK_INT(driverStart(SERVER(URL ", \"apiKey\": \"k\"")), BRIDGE_ERR);   // not a portal asked without its key
}

COR_TEST(noMemoryForAResource)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);

  callocMock = noCalloc;
  COR_CHECK_INT(resourceAdd("a", NULL), BRIDGE_ERR);
  callocMock = NULL;
  strdupMock = noCopy;
  noCopyOf   = "b";
  COR_CHECK_INT(resourceAdd("b", NULL), BRIDGE_ERR);
  noCopyOf   = "Seen";
  COR_CHECK_INT(resourceAdd("c", "[{\"key\":\"timeColumn\",\"value\":\"Seen\"}]"), BRIDGE_ERR);
  strdupMock = NULL;

  COR_CHECK_STR(testBrokerSaid(), "channelStatusIn ckan a 1 out of memory\nchannelStatusIn ckan b 1 out of memory\nchannelStatusIn ckan c 1 out of memory\n");
  COR_CHECK_INT(driver.channelDel("b"), BRIDGE_NOT_FOUND);
  COR_CHECK_STR(portalAsked(), "");
  driverEnd();
}

COR_TEST(noMemoryForAPage)
{
  static const char body[] = PAGE("{\"_id\":1},{\"_id\":12345}");

  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);
  mallocMock  = noMoreMemory;
  mallocsLeft = 0;                                    // none for the answer
  answered(200, body, "out of memory");

  mallocsLeft = 2;                                    // the answer and its first record: the read does not go on without the second
  testBrokerForget();
  portalAnswers(200, body);
  resourceAdd("r", NULL);
  COR_CHECK(testBrokerAwait("channelStatusIn ckan r 1 out of memory\n", 2000));
  COR_CHECK_STR(testBrokerSaid(), "sampleIn ckan r {\"_id\":1} 0\nchannelStatusIn ckan r 1 out of memory\n");

  mallocMock = NULL;
  driverEnd();
}



//
// ISO 8601 -> seconds since the epoch: the expected values are `date -u -d <text> +%s`'s
//
COR_TEST(recordTimes)
{
  static const struct { const char* text; int64_t ns; } good[] =
  {
    { "1970-01-01",                          0 },
    { "2026-10-09",                          1791504000000000000LL },
    { "2026-10-09T12:00:00Z",                1791547200000000000LL },
    { "2026-10-09 12:00",                    1791547200000000000LL },
    { "2026-10-09T12:00:00.250+02:00",       1791540000250000000LL },
    { "2026-10-09T12:00:00,5-0130",          1791552600500000000LL },
    { "2026-10-09T12:00:00+02",              1791540000000000000LL },
    { "2026-10-09T12:00:00.1234567891234567891234Z", 1791547200123456789LL },
    { "2028-02-29",                          1835395200000000000LL },
    { "2016-12-31T23:59:60Z",                1483228800000000000LL },
    { "1965-06-01T00:00:00Z",                -144720000000000000LL }
  };
  static const char* bad[] =
  {
    "", "not a date", "2026", "2026-10", "2026-1-09", "2026-00-01", "2026-13-01", "2026-10-00", "2026-10-32", "2026-10-9",
    "2026-02-29", "2026-04-31", "2026/10/09", "2026-10/09", "2026-10-09x", "2026-10-09T", "2026-10-09T24:00", "2026-10-09T12", "2026-10-09T1200",
    "2026-10-09T12:60", "2026-10-09T12:0", "2026-10-09T12:00:61", "2026-10-09T12:00:0", "2026-10-09T12:00:00.", "2026-10-09T12:00:00.Z",
    "2026-10-09T12:00:00Zx", "2026-10-09T12:00:00+", "2026-10-09T12:00:00+2", "2026-10-09T12:00:00+24:00", "2026-10-09T12:00:00+02:60",
    "2026-10-09T12:00:00+02:0", "2026-10-09T12:00:00+02:00x", "9999-12-31", "0001-01-01"
  };

  for (int ix = 0; ix < (int) (sizeof(good) / sizeof(good[0])); ix++)
    COR_CHECK_INT(ckanTimeParse(good[ix].text), good[ix].ns);

  for (int ix = 0; ix < (int) (sizeof(bad) / sizeof(bad[0])); ix++)
  {
    if (COR_CHECK_INT(ckanTimeParse(bad[ix]), -1) == false)
      printf("  '%s'\n", bad[ix]);
  }
}



COR_TEST(aRecordWithoutATime)
{
  COR_CHECK_INT(driverStart(SERVER(URL)), BRIDGE_OK);
  portalAnswers(200, PAGE("{\"T\":\"9999-12-31\"},{\"T\":7},{\"U\":1},{\"T\":\"1965-06-01\"},{\"T\":\"2026-10-09\"}"));
  resourceAdd("a", "[{\"key\":\"timeColumn\",\"value\":\"T\"}]");
  COR_CHECK(testBrokerAwait("2026-10-09", 2000));
  driverEnd();
  COR_CHECK_STR(testBrokerSaid(), "sampleIn ckan a {\"T\":\"9999-12-31\"} 0\nsampleIn ckan a {\"T\":7} 0\nsampleIn ckan a {\"U\":1} 0\n"
                                  "sampleIn ckan a {\"T\":\"1965-06-01\"} 0\nsampleIn ckan a {\"T\":\"2026-10-09\"} 1791504000000000000\n");
}
