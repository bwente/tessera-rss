#include "rss_reader.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace esphome::rss_reader {

using tessera::Font;
namespace ui = tessera::ui;

// Days since 1970-01-01 for a date (Howard Hinnant's days_from_civil).
static long days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long>(doe) - 719468;
}

// Seconds since 1970 of an ISO 8601 time as Home Assistant writes an event entity's state:
// 2026-12-01T22:56:18.123456+00:00, also with Z, +0000, or a space for the T. A time without a zone is read as UTC.
// 0 for anything else ("unknown", "unavailable").
static uint32_t parse_iso(const char *text) {
  if (!text) return 0;
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, used = 0;
  if (sscanf(text, "%4d-%2d-%2d%*1[T ]%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &s, &used) < 6 || used == 0) return 0;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return 0;
  const char *p = text + used;
  if (*p == '.')
    for (++p; *p >= '0' && *p <= '9'; ++p) {
    }
  long offset = 0;
  if (*p == '+' || *p == '-') {
    const int sign = *p == '-' ? -1 : 1;
    int oh = 0, om = 0;
    if (sscanf(p + 1, "%2d:%2d", &oh, &om) == 2 || sscanf(p + 1, "%2d%2d", &oh, &om) >= 1)
      offset = sign * (oh * 3600L + om * 60L);
  }
  const long days = days_from_civil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d));
  const long long epoch = days * 86400LL + h * 3600LL + mi * 60LL + s - offset;
  return epoch > 0 ? static_cast<uint32_t>(epoch) : 0;
}

// A feed's address as a short name: https://feeds.bbci.co.uk/news/rss.xml is bbci.co.uk.
static std::string short_host(const char *url) {
  std::string host = url ? url : "";
  const size_t scheme = host.find("://");
  if (scheme != std::string::npos) host.erase(0, scheme + 3);
  const size_t slash = host.find_first_of("/?#");
  if (slash != std::string::npos) host.erase(slash);
  for (const char *prefix : {"www.", "feeds.", "feed.", "rss.", "news."})
    if (host.rfind(prefix, 0) == 0 && host.find('.', strlen(prefix)) != std::string::npos) {
      host.erase(0, strlen(prefix));
      break;
    }
  return host;
}

static void copy_text(char *to, size_t size, const char *from) {
  snprintf(to, size, "%s", from ? from : "");
}

static constexpr unsigned long kLastLetter = 1114111;  // the last one Unicode has

// Writes a character as UTF-8.
static void put_letter(std::string &to, uint32_t c) {
  if (c < 0x80) to += static_cast<char>(c);
  else if (c < 0x800) {
    to += static_cast<char>(0xC0 | (c >> 6));
    to += static_cast<char>(0x80 | (c & 0x3F));
  } else if (c < 0x10000) {
    to += static_cast<char>(0xE0 | (c >> 12));
    to += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    to += static_cast<char>(0x80 | (c & 0x3F));
  } else if (c <= kLastLetter) {
    to += static_cast<char>(0xF0 | (c >> 18));
    to += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
    to += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    to += static_cast<char>(0x80 | (c & 0x3F));
  }
}

// The letter of an entity such as &amp; or &#8217; at `p` (which is its &), and where it ends; 0 when it is none.
static uint32_t entity_at(const char *p, const char **after) {
  const char *end = strchr(p, ';');
  if (!end || end - p > 9 || end - p < 3) return 0;
  *after = end + 1;
  if (p[1] == '#') {
    const bool hex = p[2] == 'x' || p[2] == 'X';
    char *stop = nullptr;
    const unsigned long code = strtoul(p + (hex ? 3 : 2), &stop, hex ? 16 : 10);
    return stop == end && code <= kLastLetter ? static_cast<uint32_t>(code) : 0;
  }
  static const struct {
    const char *name;
    uint32_t letter;
  } kNames[] = {{"amp", '&'},       {"lt", '<'},         {"gt", '>'},         {"quot", '"'},       {"apos", '\''},
                {"nbsp", ' '},      {"rsquo", 0x2019},   {"lsquo", 0x2018},   {"rdquo", 0x201D},   {"ldquo", 0x201C},
                {"ndash", 0x2013},  {"mdash", 0x2014},   {"hellip", 0x2026}};
  const std::string name(p + 1, end);
  for (const auto &known : kNames)
    if (name == known.name) return known.letter;
  return 0;
}

// A feed's text as plain words on one line: its entities as letters, its white space as single spaces and, for a
// summary, its HTML gone (also a tag the app's cut left half).
static std::string plain(const char *from, bool html) {
  std::string out;
  bool space = false;
  for (const char *p = from ? from : ""; *p;) {
    const char next = p[1];
    if (html && *p == '<' && (next == '/' || next == '!' || next == '\0' || isalpha(static_cast<unsigned char>(next)))) {
      const char *end = strchr(p, '>');
      space = true;
      if (!end) break;
      p = end + 1;
      continue;
    }
    uint32_t letter = 0;
    const char *after = p + 1;
    if (*p == '&') letter = entity_at(p, &after);
    if (letter == 0xA0) letter = ' ';
    if (letter == ' ' || (!letter && isspace(static_cast<unsigned char>(*p)))) {
      space = true;
      p = after;
      continue;
    }
    if (space && !out.empty()) out += ' ';
    space = false;
    if (letter) {
      put_letter(out, letter);
      p = after;
    } else out += *p++;
  }
  return out;
}

// The most bytes the app sends of a headline and of a summary: the manifest's `most`.
static constexpr size_t kTitleBytes = 160, kFeedSummaryBytes = 200, kSummaryBytes = 400;

// A text the app cut ends at its last whole word, without the comma or colon before it, and then an ellipsis (a glyph
// of every Tessera font). A text with no space in its second half loses only its last letter.
static void mark_cut(std::string &text) {
  const size_t space = text.rfind(' ');
  if (space != std::string::npos && space > text.size() / 2) text.resize(space);
  else {
    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
    if (!text.empty()) text.pop_back();
  }
  while (!text.empty() && strchr(" ,;:-", text.back())) text.pop_back();
  text += "\u2026";
}

// A text of the app as words to show. `most`: the bytes at which the app cuts it; one that long (up to three less,
// when a letter of several bytes did not fit) was cut, likely in the middle of a word.
static std::string words_of(const char *from, size_t most, bool html = false) {
  std::string text = plain(from, html);
  if (!text.empty() && from && strlen(from) + 3 >= most) mark_cut(text);
  return text;
}

// One story: its headline, what the feed says of it, where it came from, and when it was published.
struct Story {
  tessera::Text title;
  tessera::Text summary;  // "" when the tile's data has none
  char source[52];
  uint32_t at;
  int lines;  // Lines its headline takes at the tile's width; 0 until measured.
  int index;  // Its place in the feed sensor's `entries`, for its summary; -1 when it has none
};

// What both tiles draw: rows of a headline and a line under it with its age and its source, newest first. Each headline
// takes the lines it needs, its age right under it, and a page holds as many stories as fit whole. When there are more,
// the screen's own arrows and dots stand under them. A tap on a story opens it, with its summary. A tile too low for
// two stories above the arrows shows the newest ones alone.
class StoriesTile : public tessera::Tile {
 public:
  explicit StoriesTile(RssReader *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    width_ = c.width;
    height_ = c.height;
    // In the column of a page the stories stand as in a newspaper: more air, and a hairline between them.
    const bool column = c.place == tessera::Place::COLUMN;
    gap_ = ui::px(column ? 22 : ui::large() ? 8 : 5);
    meta_h_ = ui::line_height(Font::BODY);
    // Slideshow: one story at a time over the whole tile, the next every few seconds.
    slideshow_ = !strcmp(c.options["style"] | "list", "slideshow");
    every_ = std::max(3, std::min(120, static_cast<int>(c.options["every"] | 10)));
    // A slideshow's one story in the large words of a card when three lines of them fit, else in a card's name.
    if (slideshow_ && (height_ - meta_h_) / ui::line_height(Font::HEADLINE) >= 3) font_ = Font::HEADLINE;
    title_h_ = ui::line_height(font_);
    slide_font_ = font_;
    // Roll: every headline on one line, and one too long for it rolls by, as Tessera's own media titles do.
    roll_ = !slideshow_ && (c.options["roll"] | false);
    // A wide tile gives a headline up to two lines, a narrow one up to three.
    max_lines_ = roll_ ? 1 : width_ >= ui::px(360) ? 2 : 3;
    // One story alone when two of the tallest rows do not fit; then its headline gets every line the tile has.
    if (slideshow_ || (!roll_ && (height_ + gap_) / (max_lines_ * title_h_ + meta_h_ + gap_) < 2))
      max_lines_ = std::max(1, std::min(6, (height_ - meta_h_) / title_h_));
    // As many rows as fit when every headline takes one line; a slideshow has one.
    rows_ = slideshow_ ? 1 : std::max(1, std::min(kMaxRows, (height_ + gap_) / (title_h_ + meta_h_ + gap_)));
    for (int i = 0; i < rows_; ++i) {
      Row &r = row_[i];
      // Roll: one line each, and the screen's own marquee on the two newest (a line that rolls is drawn again in every
      // frame, so not every row of a list); the rest end in dots. On e-paper they all end in dots.
      r.title = roll_ ? ui::label(c.parent, font_, theme::INK) : ui::text(c.parent, font_, theme::INK);
      if (roll_) {
        lv_obj_set_width(r.title, width_);
        if (i < 2) ui::marquee(r.title);
      }
      r.meta = ui::label(c.parent, Font::BODY, theme::MUTED);
      lv_obj_set_width(r.meta, width_);
      if (column && i) {
        r.line = ui::block(c.parent, theme::TICK);
        lv_obj_set_size(r.line, width_, 1);
      }
      place(r, 0, 1);
    }
    if (!slideshow_) {
      pager_ = ui::pager(c.parent);
      lv_obj_set_size(pager_, width_, foot());
      lv_obj_set_pos(pager_, 0, height_ - foot());
    }
    // A message instead of stories (choose a feed, loading), over as many lines as the tile has.
    message_ = ui::text(c.parent, Font::BODY_LARGE, theme::MUTED);
    const int message_lines = std::max(1, std::min(4, height_ / ui::line_height(Font::BODY_LARGE)));
    lv_obj_set_size(message_, width_, message_lines * ui::line_height(Font::BODY_LARGE));
    lv_obj_set_pos(message_, 0, 0);
  }

  void on_tick(uint32_t now) override {
    // Left alone on a later page: whoever walks past next reads the newest again.
    if (left_ && !--left_) page_ = 0;
    // The slideshow's next story, every `every_` seconds of the screen's clock.
    if (slideshow_ && !message() && stories_.size() > 1 && now) {
      if (!shown_at_) shown_at_ = now;
      if (now >= shown_at_ + static_cast<uint32_t>(every_)) next_slide(now);
    }
    draw(now);
  }

  void on_theme() override {
    for (int i = 0; i < rows_; ++i) {
      ui::set_color(row_[i].title, theme::INK);
      ui::set_color(row_[i].meta, theme::MUTED);
      if (row_[i].line) lv_obj_set_style_bg_color(row_[i].line, theme::color(theme::TICK), 0);
    }
    ui::set_color(message_, theme::MUTED);
  }

  // On the arrows fast taps all count, so somebody goes through the stories quickly.
  bool tap_repeats() override { return pager_ && ui::pager_step(pager_) != 0; }

  // The arrows go a page back or on; anywhere else the story under the finger opens.
  void on_tap() override {
    if (const int step = pager_ ? ui::pager_step(pager_) : 0) {
      page_ += step;
      left_ = page_ > 0 ? kRest : 0;
      draw(tessera::epoch());
      return;
    }
    if (!shown_) return;
    int hit = 0;
    const int y = tessera::tap_point().y;
    if (!slideshow_ && shown_ > 1 && y >= 0) {
      hit = -1;
      for (int i = 0; i < shown_; ++i)
        if (y >= row_[i].y - gap_ / 2 && y < row_[i].y + row_[i].lines * title_h_ + meta_h_ + gap_ / 2) hit = i;
    }
    if (hit >= 0 && first_ + hit < static_cast<int>(stories_.size())) read(stories_[first_ + hit]);
  }

 protected:
  // The key of a message to show instead of the stories, or nullptr when there are stories.
  virtual const char *message() const = 0;

  // Newest first; stories without a time after the rest, in the order they came.
  void sort_stories() {
    std::stable_sort(stories_.begin(), stories_.end(), [](const Story &a, const Story &b) { return a.at > b.at; });
  }

  // Open a story: the popup with its headline and its summary.
  virtual void read(const Story &story) { plugin_->read_story(story.title.c_str(), meta_of(story), story.summary.c_str()); }

  void next_slide(uint32_t now) {
    if (stories_.empty()) return;
    first_ = (first_ + 1) % static_cast<int>(stories_.size());
    shown_at_ = now;
    fade_ = true;
  }

  void add_story(const char *title, const char *source, uint32_t at, int index = -1, const std::string &summary = "") {
    Story s{};
    s.title = words_of(title, kTitleBytes).c_str();
    if (s.title.empty()) return;
    s.summary = summary.c_str();
    s.index = index;
    copy_text(s.source, sizeof s.source, source);
    s.at = at;
    stories_.push_back(std::move(s));
  }

  // The line under a headline: how long ago, and where it came from.
  std::string meta_of(const Story &s, uint32_t now = tessera::epoch()) const {
    std::string meta = age(s.at, now);
    if (s.source[0]) meta += meta.empty() ? std::string(s.source) : std::string(" \u00B7 ") + s.source;
    return meta;
  }

  // How long ago, in the screen's words; "" without a time or a clock.
  std::string age(uint32_t at, uint32_t now) const {
    if (!at || !now) return "";
    // A time more than five minutes ahead is a time read in the wrong zone (a date without its offset): say nothing
    // rather than "Just now".
    if (at > now + 300) return "";
    if (at + 60 >= now) return plugin_->text("just_now");
    const uint32_t minutes = (now - at) / 60;
    if (minutes < 60) return tessera::format(plugin_->text("minutes_ago"), static_cast<long>(minutes));
    if (minutes < 24 * 60) return tessera::format(plugin_->text("hours_ago"), static_cast<long>(minutes / 60));
    return tessera::format(plugin_->text("days_ago"), static_cast<long>(minutes / (24 * 60)));
  }

  static constexpr int kMaxRows = 8, kRest = 90;  // kRest: seconds a later page stays
  struct Row {
    lv_obj_t *title{}, *meta{}, *line{};
    int y = -1, lines = 0;
  };

  // A row's headline of `lines` lines at `y` and its age line under it; moves only what changed.
  void place(Row &r, int y, int lines) {
    if (r.y == y && r.lines == lines) return;
    r.y = y;
    r.lines = lines;
    lv_obj_set_size(r.title, width_, lines * title_h_);
    lv_obj_set_pos(r.title, 0, y);
    lv_obj_set_pos(r.meta, 0, y + lines * title_h_);
    if (r.line) lv_obj_set_pos(r.line, 0, y - gap_ / 2);
  }

  static int foot() { return ui::mm(8); }

  // How high a story stands in `room`: its headline over the lines it takes there, and the line under it.
  int lines_in(int at, int room) {
    const int lines = roll_ ? 1 : std::min(max_lines_, measure(stories_[at]));
    return std::max(1, std::min(lines, (room - meta_h_) / title_h_));
  }

  // How many stories from `at` on fit whole in `room`; the first always counts.
  int fit(int at, int room) {
    const int count = static_cast<int>(stories_.size());
    int n = 0;
    for (int y = 0; at + n < count && n < rows_; ++n) {
      y += lines_in(at + n, room) * title_h_ + meta_h_;
      if (n && y > room) break;
      y += gap_;
    }
    return n;
  }

  // Which stories show: all on one page where they fit, else pages of whole stories with the arrows under them. Returns
  // the room the stories have.
  int turn(int count) {
    int room = height_, pages = count ? 1 : 0;
    if (!count) {
      first_ = shown_ = 0;
    } else if (slideshow_) {
      if (first_ >= count) first_ = 0;
      shown_ = 1;
      return room;
    } else {
      first_ = 0;
      shown_ = fit(0, room);
      const int above = height_ - foot() - ui::px(4);
      // Only where two stories stand above them: a lower tile gives its room to the newest stories instead.
      if (shown_ < count && above > 0 && fit(0, above) > 1) {
        room = above;
        pages = 0;
        for (int at = 0, n; at < count && (n = fit(at, room)) > 0; at += n, ++pages)
          if (pages <= page_) {  // the page asked for, or the last there is
            first_ = at;
            shown_ = n;
          }
      }
    }
    page_ = std::max(0, std::min(page_, pages - 1));
    if (pager_ && (page_ != dot_ || pages != dots_)) {
      dot_ = page_;
      dots_ = pages;
      ui::set_pages(pager_, page_, pages);
    }
    return room;
  }

  void draw(uint32_t now) {
    const char *why = message();
    ui::set_text(message_, why ? plugin_->text(why) : std::string());
    const int room = turn(why ? 0 : static_cast<int>(stories_.size()));
    int y = 0;
    for (int i = 0; i < rows_; ++i) {
      Row &r = row_[i];
      const bool on = i < shown_;
      if (r.line) {
        if (on) lv_obj_remove_flag(r.line, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(r.line, LV_OBJ_FLAG_HIDDEN);
      }
      if (!on) {
        ui::set_text(r.title, "");
        ui::set_text(r.meta, "");
        continue;
      }
      Story &s = stories_[first_ + i];
      // A slideshow's headline takes the largest words in which it fits whole, and ends in dots only in the smallest.
      const int lines = slideshow_ ? fit_slide(r, s) : lines_in(first_ + i, room);
      // A slideshow's story stands in the middle of the tile.
      if (slideshow_) y = std::max(0, (height_ - lines * title_h_ - meta_h_) / 2);
      place(r, y, lines);
      // A new story on a slide comes in softly: LVGL's own fade of the two labels, as a page's parts fade in.
      if (slideshow_ && fade_) {
        lv_obj_fade_in(r.title, 400, 0);
        lv_obj_fade_in(r.meta, 400, 0);
      }
      ui::set_text(r.title, s.title.c_str());
      ui::set_text(r.meta, i == 0 && stale_ ? std::string(plugin_->text("old")) : meta_of(s, now));
      y += lines * title_h_ + meta_h_ + gap_;
    }
    fade_ = false;
  }

  // How many lines a story's headline takes at the tile's width, measured once.
  int measure(Story &s) const {
    if (!s.lines) s.lines = lines_of(s.title.c_str(), font_);
    return s.lines;
  }

  // How many lines a text takes at the tile's width in a font.
  int lines_of(const char *text, Font font) const {
    const lv_font_t *face = ui::font(font);
    if (!face) return 1;
    lv_point_t size;
    lv_text_get_size(&size, text, face, 0, 0, width_, LV_TEXT_FLAG_NONE);
    return std::max(1, static_cast<int>(size.y / std::max(1, static_cast<int>(lv_font_get_line_height(face)))));
  }

  // A slide's headline in the largest of the tile's fonts in which it fits whole over the room the tile has, so a long
  // one is not cut; the smallest when none does, and then it ends in dots. Sets the row's font and line height.
  int fit_slide(Row &r, const Story &s) {
    const Font fonts[] = {Font::HEADLINE, Font::TITLE, Font::BODY_LARGE};
    Font chosen = Font::BODY_LARGE;
    int lines = 1;
    for (Font f : fonts) {
      if (f == Font::HEADLINE && font_ != Font::HEADLINE) continue;  // the large words only where three lines fit
      const int room = std::max(1, (height_ - meta_h_) / ui::line_height(f));
      lines = std::min(room, lines_of(s.title.c_str(), f));
      chosen = f;
      if (lines_of(s.title.c_str(), f) <= room) break;
    }
    if (chosen != slide_font_) {
      slide_font_ = chosen;
      ui::set_font(r.title, chosen);
      title_h_ = ui::line_height(chosen);
      r.y = -1;  // laid out again for the new line height
    }
    return lines;
  }

  RssReader *plugin_;
  int width_ = 0, height_ = 0, gap_ = 0, title_h_ = 0, meta_h_ = 0, rows_ = 1, max_lines_ = 2;
  int first_ = 0, shown_ = 0, page_ = 0, left_ = 0, dot_ = -1, dots_ = -1;
  bool stale_ = false, roll_ = false, slideshow_ = false, fade_ = false;
  Font font_ = Font::TITLE, slide_font_ = Font::TITLE;
  int every_ = 10;
  uint32_t shown_at_ = 0;
  Row row_[kMaxRows];
  lv_obj_t *message_{}, *pager_{};
  tessera::List<Story> stories_;
};

// Feeds from the internet, through the fetch "headlines": the newest stories of every feed together, each with the
// start of what the feed says of it. Up to twelve; the app sends as many as fit its message.
class HeadlinesTile : public StoriesTile {
 public:
  using StoriesTile::StoriesTile;

  void create(const tessera::TileContext &c) override {
    StoriesTile::create(c);
    has_feeds_ = c.options["feeds"].as<JsonArrayConst>().size() > 0;
  }

  void on_state(JsonObjectConst data) override {
    stories_.clear();
    for (JsonObjectConst item : data["items"].as<JsonArrayConst>())
      add_story(item["title"] | "", short_host(item["src"] | "").c_str(), item["at"] | 0u, -1,
                words_of(item["text"] | "", kFeedSummaryBytes, true));
    sort_stories();
    stale_ = data["stale"] | false;
    copy_text(wait_, sizeof wait_, data["wait"] | "");
  }

 protected:
  const char *message() const override {
    if (!has_feeds_ || !strcmp(wait_, "not_filled")) return "add_feed";
    if (!stories_.empty()) return nullptr;
    if (!strcmp(wait_, "failed") || !strcmp(wait_, "refused")) return "failed";
    if (!strcmp(wait_, "too_large")) return "too_large";
    if (wait_[0]) return "loading";
    return "none";
  }

 private:
  bool has_feeds_ = false;
  char wait_[16]{};
};

// A feed Home Assistant reads. A Feedparser sensor sends its first five stories as t0..t4 and p0..p4 (the manifest's
// fields); Feedparser keeps the feed's own order, which is not always newest first, so the tile sorts them. A Feed
// Reader event entity has only its newest story: the title in `headline`, what it says in `about`, the moment
// in its state.
class EntityTile : public StoriesTile {
 public:
  using StoriesTile::StoriesTile;

  void create(const tessera::TileContext &c) override {
    StoriesTile::create(c);
    copy_text(entity_, sizeof entity_, c.entity);
  }

  void on_state(JsonObjectConst data) override {
    stories_.clear();
    copy_text(wait_, sizeof wait_, data["wait"] | "");
    has_entity_ = !data["state"].isNull();
    const char *name = data["name"] | "";
    JsonObjectConst attributes = data["attributes"];
    static const char *const kTitles[] = {"t0", "t1", "t2", "t3", "t4"};
    static const char *const kTimes[] = {"p0", "p1", "p2", "p3", "p4"};
    for (int i = 0; i < 5; ++i) add_story(attributes[kTitles[i]] | "", name, attributes[kTimes[i]] | 0u, i);
    if (stories_.empty())
      add_story(attributes["headline"] | "", name, parse_iso(data["state"] | ""), -1,
                words_of(attributes["about"] | "", kSummaryBytes, true));
    // A text sensor whose state is the headline (a template sensor of the newest story): its state comes whole up to
    // 160 bytes. Not a Feedparser sensor's count, not a time.
    const char *state = data["state"] | "";
    if (stories_.empty() && headline_state(state)) add_story(state, name, 0);
    sort_stories();
  }

 protected:
  const char *message() const override {
    if (!strcmp(wait_, "too_large")) return "too_large";
    if (!has_entity_ || wait_[0]) return "choose_sensor";
    return stories_.empty() ? "none" : nullptr;
  }

  // A story of a Feedparser sensor: its summary is asked of the script of the README.
  void read(const Story &story) override {
    if (story.index < 0 || !entity_[0]) return StoriesTile::read(story);
    plugin_->ask_story(entity_, story.index, story.title.c_str(), meta_of(story));
  }

 private:
  static bool headline_state(const char *state) {
    if (!state[0] || !strcmp(state, "unknown") || !strcmp(state, "unavailable") || parse_iso(state)) return false;
    char *end = nullptr;
    strtod(state, &end);
    return end == state || *end != '\0';  // a number is no headline
  }

  bool has_entity_ = false;
  char wait_[16]{};
  char entity_[96]{};
};

// The popup a tap on a story opens: a page to read, with the whole headline, its age and source, a hairline and the
// summary, in a room a finger scrolls when they are longer than the glass. The card is as high as what it holds.
class StoryPopup : public tessera::Popup {
 public:
  // `loading`: the summary is asked for and comes later (answered).
  StoryPopup(RssReader *plugin, const std::string &title, const std::string &meta, const std::string &summary, bool loading)
      : plugin_(plugin), title_text_(title), meta_text_(meta), summary_text_(summary), loading_(loading) {}
  ~StoryPopup() override { plugin_->popup_gone(this); }

  void open(const tessera::PopupContext &c) override {
    height_ = c.height;
    // The room keeps clear of the close key: it lies over the key and would take its taps. The words leave its last
    // pixels to the bar that shows how far it is scrolled.
    const int room_w = std::max(1, c.width - c.corner);
    text_w_ = std::max(1, room_w - ui::px(8));
    room_ = ui::scroller(c.parent);
    lv_obj_set_pos(room_, 0, 0);
    lv_obj_set_size(room_, room_w, height_);
    int y = 0;
    title_ = words(title_text_, Font::HEADLINE, theme::INK, y);
    // The large words where they keep the headline to three lines, else a card's name.
    if (lv_obj_get_height(title_) > 3 * ui::line_height(Font::HEADLINE)) {
      lv_obj_delete(title_);
      title_ = words(title_text_, Font::TITLE, theme::INK, y);
    }
    y += lv_obj_get_height(title_) + ui::px(6);
    if (!meta_text_.empty()) {
      meta_ = words(meta_text_, Font::BODY, theme::MUTED, y);
      y += lv_obj_get_height(meta_) + ui::px(10);
    }
    line_ = ui::block(room_, theme::TICK);
    lv_obj_set_pos(line_, 0, y);
    lv_obj_set_size(line_, text_w_, 1);
    summary_y_ = y + 1 + ui::px(12);
    if (loading_) show_summary(plugin_->text("summary_loading"), theme::MUTED);
    else finish(true);
  }

  // What the script answered: the summary in parts (the manifest's `answers`), or nothing.
  void answered(JsonObjectConst message) {
    summary_text_.clear();
    static const char *const kParts[] = {"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7"};
    for (const char *part : kParts) summary_text_ += message["result"][part] | "";
    summary_text_ = plain(summary_text_.c_str(), true);
    finish(message["ok"] | false);
  }

  // It closes by itself when nobody does, so it never stays over the screen the panel went back to: the reading time
  // after the summary came, or 20 s while it waits for one. A finger that scrolls starts that time again.
  void on_interval(uint32_t now_ms) override {
    const int scrolled = room_ ? lv_obj_get_scroll_y(room_) : 0;
    if (!since_ms_ || scrolled != scrolled_) since_ms_ = now_ms ? now_ms : 1;
    else if (now_ms - since_ms_ >= stay_ms_) return tessera::close_popup(plugin_);
    scrolled_ = scrolled;
  }

  void on_theme() override {
    ui::set_color(title_, theme::INK);
    if (meta_) ui::set_color(meta_, theme::MUTED);
    lv_obj_set_style_bg_color(line_, theme::color(theme::TICK), 0);
    if (summary_) ui::set_color(summary_, summary_role_);
  }

 private:
  // Words over as many lines as they take, at `y` in the room.
  lv_obj_t *words(const std::string &text, Font font, theme::Role role, int y) {
    auto *o = ui::text(room_, font, role);
    lv_label_set_long_mode(o, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(o, 0, y);
    lv_obj_set_size(o, text_w_, LV_SIZE_CONTENT);
    ui::set_text(o, text);
    lv_obj_update_layout(o);
    return o;
  }

  void finish(bool ok) {
    if (!ok) show_summary(plugin_->text("summary_missing"), theme::MUTED);
    else if (summary_text_.empty()) show_summary(plugin_->text("summary_none"), theme::MUTED);
    else show_summary(summary_text_, theme::INK_SOFT);
    // Time to read it from now: 15 s, and a second more for every 15 letters, up to 90 s.
    stay_ms_ = std::min<uint32_t>(15000 + (title_text_.size() + summary_text_.size()) * 1000 / 15, 90000);
    since_ms_ = 0;
  }

  void show_summary(const std::string &text, theme::Role role) {
    if (!room_) return;
    summary_role_ = role;
    if (summary_) lv_obj_delete(summary_);
    summary_ = words(text, Font::BODY_LARGE, role, summary_y_);
    lv_obj_set_height(room_, std::min(height_, summary_y_ + static_cast<int>(lv_obj_get_height(summary_))));
  }

  RssReader *plugin_;
  std::string title_text_, meta_text_, summary_text_;
  bool loading_;
  int height_ = 0, text_w_ = 0, summary_y_ = 0, scrolled_ = 0;
  theme::Role summary_role_ = theme::MUTED;
  uint32_t since_ms_ = 0, stay_ms_ = 20000;
  lv_obj_t *room_{}, *title_{}, *meta_{}, *line_{}, *summary_{};
};

void RssReader::read_story(const std::string &title, const std::string &meta, const std::string &summary) {
  show_story(title, meta, summary, false);
  asked_ = 0;
}

void RssReader::ask_story(const char *entity, int index, const std::string &title, const std::string &meta) {
  JsonDocument request;
  request["ask"] = "call_service:script.rss_reader_summary";
  request["data"]["feed"] = entity;
  request["data"]["index"] = index;
  show_story(title, meta, "", true);
  asked_ = tessera::send(this, request.as<JsonObjectConst>());
  if (!asked_ && popup_) {
    JsonDocument failed;
    failed["ok"] = false;
    popup_->answered(failed.as<JsonObjectConst>());
  }
}

void RssReader::show_story(const std::string &title, const std::string &meta, const std::string &summary, bool loading) {
  // The popup on the glass goes first and says so (popup_gone), so popup_ is set once it is gone.
  StoryPopup *made = nullptr;
  tessera::show_popup(this, [&]() { return made = new StoryPopup(this, title, meta, summary, loading); },
                      tessera::PopupWidth::PAGE);
  popup_ = made;
}

void RssReader::on_message(JsonObjectConst message) {
  if (!popup_ || !asked_ || (message["re"] | 0u) != asked_) return;
  asked_ = 0;
  popup_->answered(message);
  tessera::refresh();
}

void RssReader::popup_gone(StoryPopup *popup) {
  if (popup_ == popup) popup_ = nullptr;
}

void RssReader::setup() {
  add_tile("headlines", [this]() { return new HeadlinesTile(this); });
  add_tile("entity", [this]() { return new EntityTile(this); });
}

}  // namespace esphome::rss_reader
