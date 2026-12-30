// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/calendar.h"
#include "page_text.h"

#include <gtest/gtest.h>

using namespace ord;

namespace {

std::string show(const std::string& inside, const char* zone = "Europe/Stockholm") {
    return text_of(
        read_calendar("BEGIN:VCALENDAR\r\n" + inside + "END:VCALENDAR\r\n", test_words(zone)));
}

std::string event(const std::string& inside) {
    return show("BEGIN:VEVENT\r\nSUMMARY:x\r\n" + inside + "END:VEVENT\r\n");
}

std::string rule(const std::string& rule) {
    const std::string text = event("RRULE:" + rule + "\r\n");
    const std::size_t begin = text.find("Repeats|");
    return begin == std::string::npos ? ""
                                      : text.substr(begin + 8, text.find("|\n", begin) - begin - 8);
}

} // namespace

TEST(Calendars, ShowsAnEvent) {
    const std::string text =
        show("X-WR-CALNAME:Bees\r\nBEGIN:VEVENT\r\nSUMMARY:Check\\, the hive\r\n"
             "DTSTART:20260105T090000Z\r\nDTEND:20260105T101500Z\r\nLOCATION:Gar\r\n den\r\n"
             "ORGANIZER;CN=\"Ann: A\":mailto:ann@a.example\r\n"
             "ATTENDEE;PARTSTAT=ACCEPTED;CN=Bo:mailto:bo@a.example\r\n"
             "DESCRIPTION:One\\ntwo https://a.example/x.\r\n"
             "BEGIN:VALARM\r\nTRIGGER:-PT15M\r\nEND:VALARM\r\nEND:VEVENT\r\n");
    EXPECT_EQ(text, "Bees\nCheck, the hive\nWhen|2026-01-05, 10:00 – 11:15|\nWhere|Garden|\n"
                    "People|Ann: A <ann@a.example> (organizer)\nBo <bo@a.example> (accepted)|\n"
                    "Reminders|15 minutes before|\nOne\ntwo https://a.example/x.\n");
}

TEST(Calendars, WholeDays) {
    EXPECT_TRUE(event("DTSTART;VALUE=DATE:20260105\r\nDTEND;VALUE=DATE:20260106\r\n")
                    .contains("When|2026-01-05|"));
    EXPECT_TRUE(event("DTSTART;VALUE=DATE:20260105\r\nDTEND;VALUE=DATE:20260108\r\n")
                    .contains("When|2026-01-05 – 2026-01-07|"));
    EXPECT_TRUE(event("DTSTART:20260105T220000\r\nDURATION:PT3H\r\n")
                    .contains("When|2026-01-05, 22:00 – 2026-01-06, 01:00|"));
}

TEST(Calendars, TimeZones) {
    EXPECT_TRUE(
        event("DTSTART;TZID=America/New_York:20260705T090000\r\n").contains("2026-07-05, 15:00"));
    EXPECT_TRUE(event("DTSTART;TZID=/mozilla.org/2007/America/New_York:20260705T090000\r\n")
                    .contains("2026-07-05, 15:00"));
    // A zone that only the file knows, after the event
    const std::string zone =
        "BEGIN:VTIMEZONE\r\nTZID:My Time\r\nBEGIN:STANDARD\r\nDTSTART:16011028T030000\r\n"
        "RRULE:FREQ=YEARLY;BYDAY=-1SU;BYMONTH=10\r\nTZOFFSETTO:-0500\r\nEND:STANDARD\r\n"
        "BEGIN:DAYLIGHT\r\nDTSTART:16010325T020000\r\nRRULE:FREQ=YEARLY;BYDAY=-1SU;BYMONTH=3\r\n"
        "TZOFFSETTO:-0400\r\nEND:DAYLIGHT\r\nEND:VTIMEZONE\r\n";
    const auto at = [&](const std::string& time) {
        return show("BEGIN:VEVENT\r\nDTSTART;TZID=My Time:" + time + "\r\nEND:VEVENT\r\n" + zone);
    };
    EXPECT_TRUE(at("20260705T090000").contains("2026-07-05, 15:00"));
    EXPECT_TRUE(at("20260105T090000").contains("2026-01-05, 15:00"));
    EXPECT_TRUE(at("20261025T010000").contains("2026-10-25, 06:00"));
}

TEST(Calendars, SaysHowAnEventRepeats) {
    EXPECT_EQ(rule("FREQ=DAILY"), "Every day");
    EXPECT_EQ(rule("FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,FR"), "Every 2 weeks on Monday and Friday");
    EXPECT_EQ(rule("FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR;COUNT=10"), "Every weekday, 10 times");
    EXPECT_EQ(rule("FREQ=MONTHLY;BYDAY=-1FR"), "Every month on the last Friday");
    EXPECT_EQ(rule("FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1"),
              "Every month on the last weekday");
    EXPECT_EQ(rule("FREQ=MONTHLY;BYMONTHDAY=1,15"), "Every month on day 1 and day 15");
    EXPECT_EQ(rule("FREQ=YEARLY;BYMONTH=6;BYDAY=2SU;UNTIL=20300101T000000Z"),
              "Every year on the second Sunday in June, until 2030-01-01");
    EXPECT_EQ(rule("nonsense"), "");
}

TEST(Calendars, OrderTasksAndLimits) {
    const std::string text = show("BEGIN:VEVENT\nSUMMARY:late\nDTSTART:20270101\nEND:VEVENT\n"
                                  "BEGIN:VTODO\nSUMMARY:early\nDUE:20260101\nSTATUS:COMPLETED\n"
                                  "END:VTODO\n");
    EXPECT_LT(text.find("early"), text.find("late"));
    EXPECT_TRUE(text.contains("Due|2026-01-01|"));
    EXPECT_TRUE(text.contains("Status|Done|"));
    std::string many;
    for (int i = 0; i < 2010; ++i) {
        many += "BEGIN:VEVENT\nSUMMARY:e\nEND:VEVENT\n";
    }
    EXPECT_TRUE(show(many).starts_with("The first 2000 of 2010 events show here.\n"));
    EXPECT_EQ(show(""), "This calendar has no events.\n");
}
