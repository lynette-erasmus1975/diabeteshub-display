// Host-side unit tests for M5NSCareLinkParse.h (no device needed).
// Build and run from the repository root:
//   g++ -std=c++17 -I. -I<path to ArduinoJson>/src test/carelink_parse_test.cpp -o /tmp/cltest && /tmp/cltest
// The sample replies below are shaped after the CareLink fields documented by
// carelink-python-client (doc/carelink-data.ods) and read by xDrip's CareLink follower.

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include "M5NSCareLinkParse.h"

using namespace carelink;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static time_t utc(int y, int mo, int d, int h, int mi, int s = 0) {
  return (time_t)(daysFromCivil(y, mo, d) * 86400LL + h * 3600 + mi * 60 + s);
}

static void testIso() {
  bool z;
  CHECK(parseIso("2026-10-11T14:10:00Z", &z) == utc(2026, 10, 11, 14, 10) && z);
  CHECK(parseIso("2026-10-11T14:10:00.000Z", &z) == utc(2026, 10, 11, 14, 10) && z);
  CHECK(parseIso("2026-10-11T15:10:00+01:00", &z) == utc(2026, 10, 11, 14, 10) && z);
  CHECK(parseIso("2026-10-11T15:10:00.123+0100", &z) == utc(2026, 10, 11, 14, 10) && z);
  CHECK(parseIso("2026-10-11T14:10:00.000-00:00", &z) == utc(2026, 10, 11, 14, 10) && z);
  CHECK(parseIso("2026-10-11T09:10:00-05:00", &z) == utc(2026, 10, 11, 14, 10) && z);
  CHECK(parseIso("2026-10-11T14:10:00", &z) == utc(2026, 10, 11, 14, 10) && !z);
  CHECK(parseIso("2026-10-11 14:10", &z) == utc(2026, 10, 11, 14, 10) && !z);
  CHECK(parseIso("2024-02-29T23:59:59Z", &z) == utc(2024, 2, 29, 23, 59, 59));
  CHECK(parseIso("garbage", &z) == 0);
  CHECK(parseIso("", &z) == 0);
  CHECK(parseIso(nullptr, &z) == 0);
  CHECK(parseIso("2026-13-01T00:00:00Z", &z) == 0);
}

static void testTrend() {
  CHECK(std::string(trendToDirection("UP", true)) == "FortyFiveUp");
  CHECK(std::string(trendToDirection("UP_DOUBLE", true)) == "SingleUp");
  CHECK(std::string(trendToDirection("UP_TRIPLE", true)) == "DoubleUp");
  CHECK(std::string(trendToDirection("DOWN", true)) == "FortyFiveDown");
  CHECK(std::string(trendToDirection("DOWN_DOUBLE", true)) == "SingleDown");
  CHECK(std::string(trendToDirection("DOWN_TRIPLE", true)) == "DoubleDown");
  CHECK(std::string(trendToDirection("NONE", true)) == "Flat");
  CHECK(std::string(trendToDirection("NONE", false)) == "NONE");
  CHECK(std::string(trendToDirection("SOMETHING_NEW", true)) == "NONE");
}

static void testCode() {
  char c[128];
  CHECK(extractCode("com.medtronic.carepartner:/sso?code=AbC123-xyz&state=s1", c, sizeof c) && std::string(c) == "AbC123-xyz");
  CHECK(extractCode("https://example.com/cb?state=1&code=QQ%2BZ", c, sizeof c) && std::string(c) == "QQ+Z");
  CHECK(extractCode("  code=plain\n", c, sizeof c) && std::string(c) == "plain");
  CHECK(extractCode("JustTheCode42", c, sizeof c) && std::string(c) == "JustTheCode42");
  CHECK(!extractCode("https://example.com/cb?state=1", c, sizeof c));
  CHECK(!extractCode("https://x/cb?code_challenge=abc", c, sizeof c));
  CHECK(!extractCode("", c, sizeof c));
}

static int parse(const char *json, Reading *r) {
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, json);
  if (e) { printf("bad test json: %s\n", e.c_str()); failures++; return -1; }
  return parsePatientData(doc["patientData"].as<JsonObjectConst>(), r);
}

static void testNormal() {
  // Times carry a zone; server time agrees, so no correction.
  const char *j = R"({"metadata":{},"patientData":{
    "lastConduitDateTime":"2026-10-11T14:11:00.000Z",
    "lastConduitUpdateServerDateTime":1791727860000,
    "sensorState":"NO_ERROR_MESSAGE","lastSGTrend":"DOWN",
    "lastSG":{"sg":112,"timestamp":"2026-10-11T14:10:00.000Z","kind":"SG"},
    "activeInsulin":{"amount":1.35,"kind":"Insulin"},
    "sgs":[
      {"sg":130,"timestamp":"2026-10-11T13:45:00.000Z"},
      {"sg":0,"timestamp":"2026-10-11T13:50:00.000Z","sensorState":"NO_DATA_FROM_PUMP"},
      {"sg":124,"timestamp":"2026-10-11T13:55:00.000Z"},
      {"sg":120,"timestamp":"2026-10-11T14:00:00.000Z"},
      {"sg":116,"timestamp":"2026-10-11T14:05:00.000Z"},
      {"sg":112,"timestamp":"2026-10-11T14:10:00.000Z"}]}})";
  Reading r;
  CHECK(parse(j, &r) == 0);
  CHECK(r.sgMgDl == 112);
  CHECK(r.time == utc(2026, 10, 11, 14, 10));
  CHECK(std::string(r.direction) == "FortyFiveDown");
  CHECK(r.prevMgDl == 116 && r.prevTime == utc(2026, 10, 11, 14, 5));
  CHECK(r.history[0] == 112 && r.history[1] == 116 && r.history[2] == 120 && r.history[3] == 124);
  CHECK(r.history[4] == 0); // 13:50 had no value: stays a gap
  CHECK(r.history[5] == 130);
  CHECK(r.iobValid && std::fabs(r.iob - 1.35f) < 0.001f);
  CHECK(r.timeShiftHours == 0);
}

static void testZoneCorrection() {
  // Pump-local Irish summer time (UTC+1) labelled as UTC: server clock says 13:11 UTC
  // while the conduit time claims 14:11, so everything moves back one hour.
  const char *j = R"({"patientData":{
    "lastConduitDateTime":"2026-10-11T14:11:00.000Z",
    "lastConduitUpdateServerDateTime":1791724260000,
    "lastSGTrend":"NONE",
    "lastSG":{"sg":99,"datetime":"2026-10-11T14:10:00"},
    "sgs":[{"sg":101,"datetime":"2026-10-11T14:05:00"},{"sg":99,"datetime":"2026-10-11T14:10:00"}]}})";
  Reading r;
  CHECK(parse(j, &r) == 0);
  CHECK(r.timeShiftHours == -1);
  CHECK(r.time == utc(2026, 10, 11, 13, 10));
  CHECK(r.prevMgDl == 101);
  CHECK(std::string(r.direction) == "Flat");
  CHECK(!r.iobValid);
}

static void testNoReading() {
  const char *j = R"({"patientData":{"sensorState":"WARM_UP","lastSG":{"sg":0,"timestamp":"2026-10-11T14:10:00Z"},"sgs":[]}})";
  Reading r;
  CHECK(parse(j, &r) == 1004);
  CHECK(std::string(r.sensorState) == "WARM_UP");
  CHECK(parse(R"({"patientData":null})", &r) == 1004);
  CHECK(parse(R"({})", &r) == 1004);
}

static void testFallbackToSgs() {
  // lastSG missing: newest valid sgs entry is used.
  const char *j = R"({"patientData":{"lastSGTrend":"UP_DOUBLE","sgs":[
      {"sg":140,"timestamp":"2026-10-11T14:00:00Z"},
      {"sg":150,"timestamp":"2026-10-11T14:05:00Z"},
      {"sg":0,"timestamp":"2026-10-11T14:10:00Z"}]}})";
  Reading r;
  CHECK(parse(j, &r) == 0);
  CHECK(r.sgMgDl == 150 && r.time == utc(2026, 10, 11, 14, 5));
  CHECK(r.prevMgDl == 140);
  CHECK(std::string(r.direction) == "SingleUp");
}

static void testNegativeIob() {
  const char *j = R"({"patientData":{"lastSG":{"sg":100,"timestamp":"2026-10-11T14:10:00Z"},"activeInsulin":{"amount":-1}}})";
  Reading r;
  CHECK(parse(j, &r) == 0);
  CHECK(!r.iobValid);
  CHECK(r.prevMgDl == 0);
}

// Wee Glo: time left on the sensor and the warm-up state
static int minsLeftFrom(const char *json) {
  JsonDocument d;
  deserializeJson(d, json);
  Reading r;
  parsePatientData(d["patientData"].as<JsonObjectConst>(), &r);
  return r.sensorMinsLeft;
}

static void testSensorTimeLeft() {
  const char *base = "{\"patientData\":{\"lastSG\":{\"sg\":120,\"timestamp\":\"2026-12-18T20:00:00Z\"},";
  std::string j;
  // 7 hours, 6 hours, 5 hours 30 left (minutes past the hour)
  j = std::string(base) + "\"sensorDurationHours\":7,\"sensorDurationMinutes\":0}}";
  CHECK(minsLeftFrom(j.c_str()) == 420);
  j = std::string(base) + "\"sensorDurationHours\":6,\"sensorDurationMinutes\":0}}";
  CHECK(minsLeftFrom(j.c_str()) == 360);
  j = std::string(base) + "\"sensorDurationHours\":5,\"sensorDurationMinutes\":30}}";
  CHECK(minsLeftFrom(j.c_str()) == 330);
  // the same, if CareLink sends the whole time left in minutes
  j = std::string(base) + "\"sensorDurationHours\":5,\"sensorDurationMinutes\":330}}";
  CHECK(minsLeftFrom(j.c_str()) == 330);
  // only hours
  j = std::string(base) + "\"sensorDurationHours\":143}}";
  CHECK(minsLeftFrom(j.c_str()) == 143 * 60);
  // not sent, or impossible values
  j = std::string(base) + "\"sensorState\":\"NO_ERROR_MESSAGE\"}}";
  CHECK(minsLeftFrom(j.c_str()) == -1);
  j = std::string(base) + "\"sensorDurationHours\":-1,\"sensorDurationMinutes\":-1}}";
  CHECK(minsLeftFrom(j.c_str()) == -1);
  j = std::string(base) + "\"sensorDurationHours\":9999}}";
  CHECK(minsLeftFrom(j.c_str()) == -1);
}

static void testWarmUp() {
  // warming up: no current reading, but the state and time left still come through
  const char *json = "{\"patientData\":{\"sensorState\":\"WARM_UP\",\"sensorDurationHours\":168,\"sensorDurationMinutes\":0,"
                     "\"lastSG\":{\"sg\":0,\"timestamp\":\"2026-12-18T20:00:00Z\"},\"sgs\":[]}}";
  JsonDocument d;
  deserializeJson(d, json);
  Reading r;
  int err = parsePatientData(d["patientData"].as<JsonObjectConst>(), &r);
  CHECK(err == 1004);
  CHECK(isWarmingUp(r.sensorState));
  CHECK(r.sensorMinsLeft == 168 * 60);
  CHECK(!isWarmingUp("NO_ERROR_MESSAGE"));
  CHECK(!isWarmingUp(""));
  CHECK(!isWarmingUp(nullptr));
}

static int dayOf(const SensorTrack &t) {   // the same sum as the screen line
  int day = (t.days * 1440 - t.minsLeft) / 1440 + 1;
  if (day < 1) day = 1;
  if (day > t.days) day = t.days;
  return day;
}

static void testSensorTrack() {
  SensorTrack t;
  long now = 0;
  // day 2 of a 7-day sensor (about 30 hours in)
  trackSensor(&t, 10080 - 30 * 60, false, false, now);
  CHECK(t.days == 7 && dayOf(t) == 2);
  // 19 Dec 2026: CareLink stuck, sends a time left of more than 7 days. Ignored.
  now += 300;
  trackSensor(&t, 10500, false, false, now);
  CHECK(t.days == 7 && dayOf(t) == 2 && t.minsLeft == 10080 - 30 * 60);
  now += 3600;
  trackSensor(&t, 10500, false, false, now);
  CHECK(t.days == 7 && dayOf(t) == 2);
  // back to normal: taken again
  now += 300;
  trackSensor(&t, 10080 - 32 * 60, false, false, now);
  CHECK(t.minsLeft == 10080 - 32 * 60 && t.jumpSince == -1);
  // CareLink doesn't say: keep the last value
  trackSensor(&t, -1, false, false, now);
  CHECK(t.minsLeft == 10080 - 32 * 60);
  // small wobble up (under an hour) is fine
  trackSensor(&t, 10080 - 31 * 60, false, false, now);
  CHECK(t.minsLeft == 10080 - 31 * 60);
  // sensor ends, new 7-day sensor warms up, then runs: taken straight away
  trackSensor(&t, 0, false, true, now);
  CHECK(t.minsLeft == 0);
  trackSensor(&t, 10080, true, false, now);
  trackSensor(&t, 10000, false, false, now);
  CHECK(t.days == 7 && t.minsLeft == 10000 && dayOf(t) == 1);
  // a new 15-day sensor after warm-up
  SensorTrack u;
  trackSensor(&u, 3000, false, false, 0);
  trackSensor(&u, 21600, true, false, 100);
  trackSensor(&u, 21500, false, false, 400);
  CHECK(u.days == 15 && dayOf(u) == 1);
  // ... stays 15 days on day 9, when less than 7 days are left
  trackSensor(&u, 9000, false, false, 800);
  CHECK(u.days == 15 && dayOf(u) == 9);
  // sensor changed while Wee Glo missed the warm-up: taken after 3 hours of the new value
  SensorTrack v;
  trackSensor(&v, 500, false, false, 0);
  trackSensor(&v, 9800, false, false, 1000);
  CHECK(v.minsLeft == 500);
  trackSensor(&v, 9790, false, false, 1000 + 3 * 3600 - 1);
  CHECK(v.minsLeft == 500);
  trackSensor(&v, 9620, false, false, 1000 + 3 * 3600);
  CHECK(v.minsLeft == 9620 && v.days == 7);
  // first value after a restart is taken
  SensorTrack w;
  trackSensor(&w, 8000, false, false, 0);
  CHECK(w.minsLeft == 8000 && dayOf(w) == 2);
}

static void testSensorEnded() {
  // no time left and no current reading: ended
  const char *json = "{\"patientData\":{\"sensorState\":\"NO_ERROR_MESSAGE\",\"sensorDurationHours\":0,\"sensorDurationMinutes\":0,"
                     "\"lastSG\":{\"sg\":0,\"timestamp\":\"2026-12-25T06:00:00Z\"},\"sgs\":[]}}";
  JsonDocument d;
  deserializeJson(d, json);
  Reading r;
  int err = parsePatientData(d["patientData"].as<JsonObjectConst>(), &r);
  CHECK(err == 1004);
  CHECK(r.sensorMinsLeft == 0);
  CHECK(isSensorEnded(r.sensorState, r.sensorMinsLeft, err == 0));
  // "change sensor" state, time left not sent
  CHECK(isSensorEnded("CHANGE_SENSOR", -1, false));
  // still getting readings: not ended
  CHECK(!isSensorEnded("CHANGE_SENSOR", 0, true));
  // warming up: not ended
  CHECK(!isSensorEnded("WARM_UP", 0, false));
  // no reading but time left, or nothing known: not ended (today's screen stays)
  CHECK(!isSensorEnded("NO_ERROR_MESSAGE", 300, false));
  CHECK(!isSensorEnded("", -1, false));
  CHECK(!isSensorEnded(nullptr, -1, false));
}

int main() {
  testIso();
  testTrend();
  testCode();
  testNormal();
  testZoneCorrection();
  testNoReading();
  testFallbackToSgs();
  testNegativeIob();
  testSensorTimeLeft();
  testWarmUp();
  testSensorEnded();
  testSensorTrack();
  if (failures) { printf("%d check(s) failed\n", failures); return 1; }
  printf("All CareLink parsing tests passed\n");
  return 0;
}
