#pragma once

#include "key_session.h"
#include "key_view.h"

// One print budget per generated key. The printer gets one line at a time,
// never a second stored copy of the pad. No print data goes through USB.
class PadPrinter {
public:
    enum class Result { Sending, Sent, Failed };
    static constexpr unsigned MAX_COPIES = 2;

    void reset();
    void cancel();
    unsigned remaining() const { return MAX_COPIES - used; }
    DisplayMode format() const { return lockedFormat; }

    bool start(const KeySession& session, DisplayMode mode, unsigned copies, unsigned baud);
    bool startTest(unsigned baud);
    Result tick(const KeySession& session);

private:
    enum class Part { Idle, Init, Header, Rows, Feed };
    Part part = Part::Idle;
    unsigned used = 0;
    unsigned pending = 0;
    unsigned speed = 0;
    DisplayMode lockedFormat = DisplayMode::OTP;
    bool test = false;
    size_t row = 0;
    uint32_t lastWrite = 0;

    bool open(unsigned baud);
    size_t nextLine(const KeySession& session, KeyView::Row& line);
};
