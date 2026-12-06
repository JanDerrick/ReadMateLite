// What ReadMate Lite remembers and calculates. No Arduino code here, so it can
// be checked on a computer.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace rm {

constexpr int kMaxBooks = 10;
constexpr int kTitleBytes = 60;
constexpr int kAuthorBytes = 40;
constexpr long kMaxPages = 20000;
constexpr uint32_t kMaxSessionSec = 12UL * 3600;
constexpr uint32_t kSaveVersion = 0x524D4C31;  // changes if the layout changes

struct Book {
  char title[kTitleBytes + 1];
  char author[kAuthorBytes + 1];
  uint16_t pages, page;
};

struct Saved {  // everything kept when the power is off
  uint32_t version;
  uint32_t totalSec, todaySec;
  uint32_t todayDay, goalDay;  // local day numbers; goalDay = last day the goal was met
  uint16_t streak, goalMin;
  uint8_t timerMin, count, current;
  Book books[kMaxBooks];
};

enum class State : uint8_t { Idle, Running, Paused };

// Functions returning text give nullptr on success, otherwise what was wrong.
class Tracker {
 public:
  Saved data;
  State state = State::Idle;
  bool timedUp = false;

  Tracker() { reset(); }

  void reset() {
    memset(&data, 0, sizeof(data));
    data.version = kSaveVersion;
    data.goalMin = 20;
    data.timerMin = 25;
  }

  bool valid() const {  // false if loaded bytes are not something we wrote
    if (data.version != kSaveVersion || data.count > kMaxBooks || data.goalMin < 1) return false;
    if (data.current > 0 && data.current >= data.count) return false;
    for (int i = 0; i < data.count; ++i) {
      const Book &b = data.books[i];
      if (b.title[kTitleBytes] || b.author[kAuthorBytes] || b.page > b.pages) return false;
    }
    return true;
  }

  bool exists(long i) const { return i >= 0 && i < data.count; }

  const char *addBook(const char *title, const char *author, long pages, long page) {
    if (data.count >= kMaxBooks) return "The shelf is full (10 books). Delete one first.";
    if (!title[0]) return "Enter a title.";
    if (strlen(title) > kTitleBytes) return "The title is too long.";
    if (strlen(author) > kAuthorBytes) return "The author name is too long.";
    if (pages < 1 || pages > kMaxPages) return "Total pages must be 1 to 20000.";
    if (page < 0 || page > pages) return "The page must be between 0 and the total.";
    Book &b = data.books[data.count++];
    memset(&b, 0, sizeof(b));
    strcpy(b.title, title);
    strcpy(b.author, author);
    b.pages = static_cast<uint16_t>(pages);
    b.page = static_cast<uint16_t>(page);
    return nullptr;
  }

  const char *removeBook(long i) {
    if (!exists(i)) return "No such book.";
    for (long k = i; k + 1 < data.count; ++k) data.books[k] = data.books[k + 1];
    memset(&data.books[--data.count], 0, sizeof(Book));
    if (data.current > i || (data.current > 0 && data.current >= data.count)) --data.current;
    return nullptr;
  }

  const char *selectBook(long i) {
    if (!exists(i)) return "No such book.";
    data.current = static_cast<uint8_t>(i);
    return nullptr;
  }

  const char *setPage(long i, long page) {
    if (!exists(i)) return "No such book.";
    if (page < 0 || page > data.books[i].pages) return "The page must be between 0 and the total.";
    data.books[i].page = static_cast<uint16_t>(page);
    return nullptr;
  }

  const char *setSettings(long goalMin, long timerMin) {
    if (goalMin < 1 || goalMin > 600) return "The daily goal must be 1 to 600 minutes.";
    if (timerMin < 0 || timerMin > 240) return "The timer length must be 0 to 240 minutes.";
    if (state != State::Idle && timerMin != data.timerMin) return "Finish the session before changing its length.";
    data.goalMin = static_cast<uint16_t>(goalMin);
    data.timerMin = static_cast<uint8_t>(timerMin);
    return nullptr;
  }

  void nextBook() {
    if (data.count) data.current = (data.current + 1) % data.count;
  }

  void nextTimer() {  // 15, 25, 45, 60, no limit
    static const uint8_t choices[] = {15, 25, 45, 60, 0};
    int next = 0;
    for (int i = 0; i < 5; ++i) {
      if (choices[i] == data.timerMin) next = (i + 1) % 5;
    }
    data.timerMin = choices[next];
  }

  // ---- reading session; nowMs must never go backwards ----
  uint32_t elapsed(uint64_t nowMs) const {
    if (state == State::Idle) return 0;
    uint64_t ms = doneMs_;
    if (state == State::Running) ms += nowMs - startMs_;
    const uint64_t sec = ms / 1000;
    return sec > kMaxSessionSec ? kMaxSessionSec : static_cast<uint32_t>(sec);
  }

  void toggle(uint64_t nowMs) {  // start, pause, resume
    if (state == State::Running) {
      doneMs_ += nowMs - startMs_;
      state = State::Paused;
      return;
    }
    if (state == State::Idle) {
      doneMs_ = 0;
      alerted_ = false;
    }
    startMs_ = nowMs;
    state = State::Running;
    timedUp = false;
  }

  // True once, when the chosen length is reached. The timer then pauses.
  bool checkTimeUp(uint64_t nowMs) {
    if (state != State::Running || alerted_ || !data.timerMin || elapsed(nowMs) < data.timerMin * 60UL) return false;
    toggle(nowMs);
    alerted_ = true;
    timedUp = true;
    return true;
  }

  void cancel() {
    state = State::Idle;
    timedUp = false;
  }

  // day 0 = date not known yet. True if today's goal was just reached.
  bool finish(uint64_t nowMs, uint32_t day) {
    if (state == State::Idle) return false;
    const uint32_t sec = elapsed(nowMs);
    cancel();
    data.totalSec += sec;
    if (!day) {
      undatedSec_ += sec;
      return false;
    }
    return addToDay(sec, day);
  }

  // Counts reading finished since power-on, before the date was known.
  bool dateArrived(uint32_t day) {
    const uint32_t sec = undatedSec_;
    undatedSec_ = 0;
    return addToDay(sec, day);
  }

  bool addToDay(uint32_t sec, uint32_t day) {
    if (data.todayDay != day) {
      data.todayDay = day;
      data.todaySec = 0;
    }
    data.todaySec += sec;
    if (data.goalDay == day || data.todaySec < data.goalMin * 60UL) return false;
    data.streak = data.goalDay + 1 == day ? data.streak + 1 : 1;
    data.goalDay = day;
    return true;
  }

  uint32_t todaySec(uint32_t day) const { return day && data.todayDay == day ? data.todaySec : 0; }

  // Today does not break a streak until it is over.
  uint16_t streak(uint32_t day) const {
    return day && (data.goalDay == day || data.goalDay + 1 == day) ? data.streak : 0;
  }

 private:
  uint64_t doneMs_ = 0, startMs_ = 0;
  uint32_t undatedSec_ = 0;
  bool alerted_ = false;
};

enum class Press : uint8_t { None, Short, Long };

struct Button {  // debounce; a long press acts after 0.8 s, while still held
  bool down = false, fired = false;
  uint32_t changedMs = 0, pressedMs = 0;

  Press update(bool level, uint32_t nowMs) {
    if (level != down && nowMs - changedMs >= 30) {
      down = level;
      changedMs = nowMs;
      if (down) {
        pressedMs = nowMs;
        fired = false;
      } else if (!fired) {
        return Press::Short;
      }
    }
    if (down && !fired && nowMs - pressedMs >= 800) {
      fired = true;
      return Press::Long;
    }
    return Press::None;
  }
};

// The TFT's built-in font has plain letters only: ñ becomes n, and so on.
inline void plainText(const char *in, char *out, size_t size) {
  static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
  const uint8_t *p = reinterpret_cast<const uint8_t *>(in);
  size_t n = 0;
  while (*p && n + 1 < size) {
    char c = '?';
    if (*p < 0x80) {
      c = *p >= 32 ? static_cast<char>(*p) : ' ';
      ++p;
    } else if (*p == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) {
      c = latin[p[1] - 0x80];
      p += 2;
    } else if (*p == 0xE2 && p[1] == 0x80 && p[2]) {  // curly quotes and dashes
      if (p[2] == 0x98 || p[2] == 0x99) c = '\'';
      if (p[2] == 0x9C || p[2] == 0x9D) c = '"';
      if (p[2] == 0x93 || p[2] == 0x94) c = '-';
      p += 3;
    } else {
      ++p;
      while ((*p & 0xC0) == 0x80) ++p;
    }
    out[n++] = c;
  }
  out[n] = 0;
}

template <class Text>
void jsonText(Text &out, const char *s) {  // appends s as a quoted JSON string
  out += '"';
  for (; *s; ++s) {
    if (*s == '"' || *s == '\\') out += '\\';
    out += static_cast<uint8_t>(*s) < 32 ? ' ' : *s;
  }
  out += '"';
}

}  // namespace rm
