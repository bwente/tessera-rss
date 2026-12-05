# Changelog

## 0.1.0
- First version: a **Headlines** tile for up to eight RSS or Atom feeds (through rss2json.com), and a **Headlines from
  Home Assistant** tile for a Feedparser sensor or a Feed Reader event entity.
- Stories show newest first, with how long ago each came out and where it came from. Tap the tile for the next page.
- **Roll a long headline**, a setting on both tiles: each headline on one line, and one too wide for it rolls by,
  with Tessera's own marquee (plugin API 0.30, Tessera 0.4.113): the two newest roll, the rest end in dots. Off,
  headlines wrap.
- **Style: Slideshow**, one story at a time, the next every few seconds. On the tile from Home Assistant a tap shows
  the story's summary, from a script you add once (the README has it). The popup closes by itself after 15 to 45
  seconds, by the summary's length. A long headline takes smaller words rather than being cut.
- Tessera sends at most 48 characters of a headline: one that long ends at its last whole word, with "…", instead of
  in the middle of a word.
- A text sensor whose state is a headline shows it whole, up to 160 bytes. Feedparser times without a zone are read
  as UTC.
