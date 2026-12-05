#include "rss_reader.h"
#include <algorithm>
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

// One story: its headline (at most 48 bytes, as the app cuts it), where it came from, and when it was published.
struct Story {
  char title[164];  // 48 bytes from a feed or an attribute, up to 160 from a text sensor's state
  char source[52];
  uint32_t at;
  int lines;  // Lines its headline takes at the tile's width; 0 until measured.
  int index;  // Its place in the feed sensor's `entries`, for its summary
};

// What both tiles draw: rows of a headline and a line under it with its age and its source, newest first. Each headline
// takes the lines it needs (one on a wide tile, up to two on a narrow one), its age right under it, and a page holds as
// many stories as fit. A tile too small for two stories shows one with as many lines as fit. A tap shows the next page.
class StoriesTile : public tessera::Tile {
 public:
  explicit StoriesTile(RssReader *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    width_ = c.width;
    height_ = c.height;
    gap_ = ui::px(ui::large() ? 8 : 5);
    // A slideshow's one story in the large words of a card when three lines of them fit, else in a card's name.
    font_ = Font::TITLE;
    meta_h_ = ui::line_height(Font::BODY);
    // Slideshow: one story at a time over the whole tile, the next every few seconds.
    slideshow_ = !strcmp(c.options["style"] | "list", "slideshow");
    every_ = std::max(3, std::min(120, static_cast<int>(c.options["every"] | 10)));
    if (slideshow_ && (height_ - meta_h_) / ui::line_height(Font::HEADLINE) >= 3) font_ = Font::HEADLINE;
    title_h_ = ui::line_height(font_);
    slide_font_ = font_;
    // Roll: every headline on one line, and one too long for it rolls by, as Tessera's own media titles do.
    roll_ = !slideshow_ && (c.options["roll"] | false);
    // A wide tile gives each headline one line, a narrow one up to two.
    max_lines_ = roll_ || width_ >= ui::px(360) ? 1 : 2;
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
      place(r, 0, 1);
    }
    // A message instead of stories (choose a feed, loading), over as many lines as the tile has.
    message_ = ui::text(c.parent, Font::BODY_LARGE, theme::MUTED);
    const int message_lines = std::max(1, std::min(4, height_ / ui::line_height(Font::BODY_LARGE)));
    lv_obj_set_size(message_, width_, message_lines * ui::line_height(Font::BODY_LARGE));
    lv_obj_set_pos(message_, 0, 0);
  }

  void on_tick(uint32_t now) override {
    const char *why = message();
    ui::set_text(message_, why ? plugin_->text(why) : std::string());
    const size_t count = why ? 0 : stories_.size();
    if (start_ >= count) start_ = 0;
    // The slideshow's next story, every `every_` seconds of the screen's clock.
    if (slideshow_ && count > 1 && now) {
      if (!shown_at_) shown_at_ = now;
      if (now >= shown_at_ + static_cast<uint32_t>(every_)) next_slide(now);
    }
    int y = 0;
    shown_ = 0;
    for (int i = 0; i < rows_; ++i) {
      Row &r = row_[i];
      const size_t at = start_ + i;
      int lines = 0;
      if (at < count) {
        // A slideshow's headline takes the largest words in which it fits whole, and ends in dots only in the smallest.
        if (slideshow_) lines = fit_slide(r, stories_[at]);
        else lines = roll_ ? 1 : std::min(max_lines_, measure(stories_[at]));
        // The first story always shows, over the lines the tile has; a later one only when it fits whole.
        if (i == 0) lines = std::max(1, std::min(lines, (height_ - meta_h_) / title_h_));
        else if (y + lines * title_h_ + meta_h_ > height_) lines = 0;
      }
      if (!lines) {
        // Nothing more on this page: this row and the ones after it stay empty.
        for (int j = i; j < rows_; ++j) {
          ui::set_text(row_[j].title, "");
          ui::set_text(row_[j].meta, "");
        }
        break;
      }
      const Story &s = stories_[at];
      // A slideshow's story stands in the middle of the tile.
      if (slideshow_) y = std::max(0, (height_ - lines * title_h_ - meta_h_) / 2);
      place(r, y, lines);
      // A new story on a slide comes in softly: LVGL's own fade of the two labels, as a page's parts fade in.
      if (slideshow_ && fade_) {
        lv_obj_fade_in(r.title, 400, 0);
        lv_obj_fade_in(r.meta, 400, 0);
      }
      ui::set_text(r.title, s.title);
      std::string meta = meta_of(s, now);
      if (i == 0 && stale_) meta = plugin_->text("old");
      ui::set_text(r.meta, meta);
      y += lines * title_h_ + meta_h_ + gap_;
      ++shown_;
    }
    fade_ = false;
  }

  void on_theme() override {
    for (int i = 0; i < rows_; ++i) {
      ui::set_color(row_[i].title, theme::INK);
      ui::set_color(row_[i].meta, theme::MUTED);
    }
    ui::set_color(message_, theme::MUTED);
  }

  // The next page of stories; back to the first after the last. A slideshow's tile may read the story instead.
  void on_tap() override {
    if (slideshow_ && start_ < stories_.size() && read(stories_[start_])) return;
    if (slideshow_) {
      next_slide(tessera::epoch());
      tessera::refresh();
      return;
    }
    if (shown_ && stories_.size() > shown_) {
      start_ += shown_;
      if (start_ >= stories_.size()) start_ = 0;
    }
  }

 protected:
  // The key of a message to show instead of the stories, or nullptr when there are stories.
  virtual const char *message() const = 0;

  // Newest first; stories without a time after the rest, in the order they came.
  void sort_stories() {
    std::stable_sort(stories_.begin(), stories_.end(), [](const Story &a, const Story &b) { return a.at > b.at; });
  }

  // Open what a tap on the slideshow means for this story; false to go on to the next one.
  virtual bool read(const Story &story) { return false; }

  void next_slide(uint32_t now) {
    if (stories_.empty()) return;
    start_ = (start_ + 1) % stories_.size();
    shown_at_ = now;
    fade_ = true;
  }

  // `cap`: the most bytes the app sends of this text (48 for a field or an attribute, 160 for a sensor's state). A
  // headline that long was cut by the app, likely in the middle of a word: it ends at its last whole word, with dots.
  void add_story(const char *title, const char *source, uint32_t at, int index = 0, size_t cap = 48) {
    if (!title || !title[0]) return;
    Story s{};
    s.index = index;
    copy_text(s.title, sizeof s.title, title);
    mark_cut(s.title, sizeof s.title, cap);
    copy_text(s.source, sizeof s.source, source);
    s.at = at;
    stories_.push_back(s);
  }

  // A text the app cut at `cap` bytes (one byte less when a letter of several bytes did not fit) ends at its last
  // whole word, without the comma or colon before it, and then an ellipsis (a glyph of every Tessera font). A text with
  // no space in its second half loses only its last letter, which may be half of one.
  static void mark_cut(char *text, size_t size, size_t cap) {
    size_t n = strlen(text);
    if (n + 1 < cap) return;
    bool word = false;
    for (size_t i = n; i > n / 2; --i)
      if (text[i - 1] == ' ') {
        n = i - 1;
        word = true;
        break;
      }
    if (!word) {
      // No word to end at: drop the last letter, which may be half of one, so no broken letter shows.
      while (n > 0 && (static_cast<unsigned char>(text[n - 1]) & 0xC0) == 0x80) --n;
      if (n > 0) --n;
    }
    while (n > 0 && strchr(" ,;:-", text[n - 1])) --n;
    if (n + 4 > size) n = size - 4;
    memcpy(text + n, "\u2026", 4);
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

  static constexpr int kMaxRows = 8;
  struct Row {
    lv_obj_t *title{}, *meta{};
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
  }

  // How many lines a story's headline takes at the tile's width, measured once.
  int measure(Story &s) const {
    if (!s.lines) s.lines = lines_of(s.title, font_);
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
      lines = std::min(room, lines_of(s.title, f));
      chosen = f;
      if (lines_of(s.title, f) <= room) break;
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
  size_t start_ = 0, shown_ = 0;
  bool stale_ = false, roll_ = false, slideshow_ = false, fade_ = false;
  Font font_ = Font::TITLE, slide_font_ = Font::TITLE;
  int every_ = 10;
  uint32_t shown_at_ = 0;
  Row row_[kMaxRows];
  lv_obj_t *message_{};
  tessera::List<Story> stories_;
};

// Feeds from the internet, through the fetch "headlines": up to twelve stories of every feed together.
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
      add_story(item["title"] | "", short_host(item["src"] | "").c_str(), item["at"] | 0u);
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

// A feed Home Assistant reads. A Feedparser sensor sends its first six stories as t0..t5 and p0..p5 (the manifest's
// fields); Feedparser keeps the feed's own order, which is not always newest first, so the tile sorts them. A Feed
// Reader event entity has only its newest story: the title in `title`, the moment in its state.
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
    static const char *const kTitles[] = {"t0", "t1", "t2", "t3", "t4", "t5"};
    static const char *const kTimes[] = {"p0", "p1", "p2", "p3", "p4", "p5"};
    for (int i = 0; i < 6; ++i) add_story(attributes[kTitles[i]] | "", name, attributes[kTimes[i]] | 0u, i);
    if (stories_.empty()) add_story(attributes["title"] | "", name, parse_iso(data["state"] | ""));
    // A text sensor whose state is the headline (a template sensor of the newest story): its state comes whole up to
    // 160 bytes, where a field or an attribute stops at 48. Not a Feedparser sensor's count, not a time.
    const char *state = data["state"] | "";
    if (stories_.empty() && headline_state(state)) add_story(state, name, 0, 0, 160);
    sort_stories();
  }

 protected:
  const char *message() const override {
    if (!strcmp(wait_, "too_large")) return "too_large";
    if (!has_entity_ || wait_[0]) return "choose_sensor";
    return stories_.empty() ? "none" : nullptr;
  }

  // A tap on the slideshow: the story's summary, from the script of the README, in a popup.
  bool read(const Story &story) override {
    if (!entity_[0]) return false;
    plugin_->read_story(entity_, story.index, story.title, meta_of(story));
    return true;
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

// The popup a tap on a slideshow opens: the headline, its age and source, and the summary Home Assistant's script
// answers, in as many lines as the glass gives it. Laid out from the top; the card follows.
class StoryPopup : public tessera::Popup {
 public:
  StoryPopup(RssReader *plugin, const char *title, const std::string &meta) : plugin_(plugin) {
    copy_text(title_text_, sizeof title_text_, title);
    copy_text(meta_text_, sizeof meta_text_, meta.c_str());
  }
  ~StoryPopup() override { plugin_->popup_gone(this); }

  void open(const tessera::PopupContext &c) override {
    width_ = c.width;
    height_ = c.height;
    title_ = ui::text(c.parent, Font::TITLE, theme::INK);
    meta_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    summary_ = ui::text(c.parent, Font::BODY, theme::INK_SOFT);
    // The headline keeps clear of the close key on its first line, so it keeps clear on every line.
    const int title_w = std::max(1, width_ - c.corner);
    const int title_h = text_height(title_text_, Font::TITLE, title_w, 4);
    lv_obj_set_size(title_, title_w, title_h);
    lv_obj_set_pos(title_, 0, 0);
    ui::set_text(title_, title_text_);
    meta_y_ = title_h;
    lv_obj_set_size(meta_, width_, ui::line_height(Font::BODY));
    lv_obj_set_pos(meta_, 0, meta_y_);
    ui::set_text(meta_, meta_text_);
    if (!meta_text_[0]) lv_obj_add_flag(meta_, LV_OBJ_FLAG_HIDDEN);
    summary_y_ = meta_y_ + (meta_text_[0] ? ui::line_height(Font::BODY) : 0) + ui::px(8);
    show_summary(plugin_->text("summary_loading"), theme::MUTED);
  }

  // What the script answered: the summary in pieces of a few letters (each text of an answer stops at 48 bytes), or
  // nothing.
  void answered(JsonObjectConst message) {
    JsonVariantConst result = message["result"];
    JsonArrayConst parts = result["parts"];
    if (parts.isNull()) parts = result["response"]["parts"];
    std::string text;
    for (JsonVariantConst part : parts) {
      if (text.size() > 600) break;
      text += part | "";
    }
    if (!(message["ok"] | false)) show_summary(plugin_->text("summary_missing"), theme::MUTED);
    else if (text.empty()) show_summary(plugin_->text("summary_none"), theme::MUTED);
    else show_summary(text, theme::INK_SOFT);
    // Time to read it from now: 15 s, and a second more for every 15 letters, up to 45 s.
    stay_ms_ = std::clamp<uint32_t>(15000 + text.size() * 1000 / 15, 15000, 45000);
    since_ms_ = 0;
  }

  // It closes by itself when nobody does, so it never stays over the screen the panel went back to: the reading time
  // after the summary came, or 20 s while it waits for one.
  void on_interval(uint32_t now_ms) override {
    if (!since_ms_) since_ms_ = now_ms ? now_ms : 1;
    else if (now_ms - since_ms_ >= stay_ms_) tessera::close_popup(plugin_);
  }

  void on_theme() override {
    ui::set_color(title_, theme::INK);
    ui::set_color(meta_, theme::MUTED);
    ui::set_color(summary_, summary_role_);
  }

  void on_tap() override { tessera::close_popup(plugin_); }

 private:
  static int text_height(const char *text, Font font, int width, int most_lines) {
    const int line = ui::line_height(font);
    int lines = 1;
    if (const lv_font_t *face = ui::font(font)) {
      lv_point_t size;
      lv_text_get_size(&size, text, face, 0, 0, width, LV_TEXT_FLAG_NONE);
      lines = std::max(1, static_cast<int>(size.y / std::max(1, static_cast<int>(lv_font_get_line_height(face)))));
    }
    return std::min(lines, most_lines) * line;
  }

  void show_summary(const std::string &text, theme::Role role) {
    summary_role_ = role;
    ui::set_color(summary_, role);
    const int line = ui::line_height(Font::BODY);
    const int room = std::max(line, (height_ - summary_y_) / line * line);
    const int h = std::min(room, text_height(text.c_str(), Font::BODY, width_, 40));
    lv_obj_set_size(summary_, width_, h);
    lv_obj_set_pos(summary_, 0, summary_y_);
    ui::set_text(summary_, text);
  }

  RssReader *plugin_;
  char title_text_[164];
  char meta_text_[112];
  int width_ = 0, height_ = 0, meta_y_ = 0, summary_y_ = 0;
  theme::Role summary_role_ = theme::MUTED;
  uint32_t since_ms_ = 0, stay_ms_ = 20000;
  lv_obj_t *title_{}, *meta_{}, *summary_{};
};

void RssReader::read_story(const char *entity, int index, const char *title, const std::string &meta) {
  JsonDocument request;
  request["ask"] = "call_service:script.rss_reader_summary";
  request["data"]["feed"] = entity;
  request["data"]["index"] = index;
  StoryPopup *made = nullptr;
  tessera::show_popup(this, [&]() { return made = new StoryPopup(this, title, meta); }, tessera::PopupWidth::WIDE);
  popup_ = made;
  asked_ = tessera::send(this, request.as<JsonObjectConst>());
  if (!asked_ && popup_) {
    JsonDocument failed;
    failed["ok"] = false;
    popup_->answered(failed.as<JsonObjectConst>());
  }
}

void RssReader::on_message(JsonObjectConst message) {
  if (!popup_ || !asked_ || (message["re"] | 0u) != asked_) return;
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
