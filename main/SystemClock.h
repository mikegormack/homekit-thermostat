#pragma once

#include <atomic>
#include <stdint.h>

#include <rv3028.h>

// Where the time comes from. At the start the real-time clock sets the system clock, so that the schedule works
// after a power cut without waiting for NTP, or without any network at all. NTP then sets both.
class SystemClock
{
public:
    enum class Source : uint8_t { NONE, RTC, NTP };  // since the start
    enum class Rtc : uint8_t {
        MISSING,  // there is no such chip, or it does not answer
        LOST,     // it has no time: never set, or the supercap was empty
        OK,
    };

    // Call once, before anything uses the time. rtc = null: there is none. backup = false: it has no backup supply.
    void begin(rv3028_handle_t rtc, bool backup);

    void on_ntp_sync();  // the system clock has just been set by NTP; may be called from any task
    void update();       // call regularly, from one task: passes the time on to the RTC

    Source source() const { return m_source; }
    Rtc    rtc() const { return m_state; }
    bool   backup() const { return m_backup; }

private:
    rv3028_handle_t     m_rtc    = nullptr;
    bool                m_backup = false;
    std::atomic<bool>   m_pending{false};  // the time has still to be passed on
    std::atomic<Source> m_source{Source::NONE};
    std::atomic<Rtc>    m_state{Rtc::MISSING};
    bool                m_failed = false;  // already in the log
};
