# Changelog

## 0.1.0
- First version: a **Headlines** tile for up to eight RSS or Atom feeds (through rss2json.com), and a **Headlines from
  Home Assistant** tile for a Feedparser sensor or a Feed Reader event entity.
- Stories show newest first, with how long ago each came out and where it came from. When there are more
  than fit, the screen's own arrows and dots stand under them; left alone, the tile goes back to the newest.
- Headlines show whole, up to 160 bytes (plugin API 0.36, Tessera 0.4.135).
- **Tap a story** for a page with its headline and summary, which scrolls when it is long and closes by itself after 15
  to 90 seconds. The summary comes from the feed; for a Feedparser sensor from a script you add once (the README has it).
- Both tiles can stand in the **sidebar** of a page, on a screen of 7 inches or more.
- **Roll a long headline**, a setting on both tiles: each headline on one line, and one too wide for it rolls by,
  with Tessera's own marquee: the two newest roll, the rest end in dots. Off,
  headlines wrap.
- **Style: Slideshow**, one story at a time, the next every few seconds. A long headline takes smaller words rather than
  being cut.
- A text sensor whose state is a headline works too. Feedparser times without a zone are read
  as UTC.
