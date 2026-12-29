# RSS reader

> Needs Tessera 0.4.135 (screen firmware 0.83.0) or newer.

The newest headlines of your news feeds on a tile, newest first, with how long ago each story came out and where it
came from. Tap one to read its summary. Two tiles:

- **Headlines** reads up to eight RSS or Atom feeds from the internet, through the free service
  [rss2json.com](https://rss2json.com), and shows their stories together.
- **Headlines from Home Assistant** reads a feed Home Assistant already has: a
  [Feedparser](https://github.com/custom-components/feedparser) sensor or the built-in
  [Feed Reader](https://www.home-assistant.io/integrations/feedreader/). Nothing leaves your home for it.

## Set up

1. Add the plugin to a screen in Tessera. The screen builds once.
2. In Layout, place **Headlines** from the library's Plugins group.
3. In the inspector, add the address of a feed under **Feeds**, such as `https://feeds.npr.org/1001/rss.xml`. Add
   up to eight; their stories show together, newest first.
4. For a feed Home Assistant reads, place **Headlines from Home Assistant** instead and choose its sensor or event
   entity. [Using feeds from Home Assistant](#using-feeds-from-home-assistant) says how to set one up.

## Using it

- **Rows:** each story is a headline with a line under it: how long ago it came out, and the feed it came from. A
  headline takes the lines it needs, up to two on a wide tile and three on a narrow one.
- **Tap a story** to open it: the whole headline and its summary, on a page that scrolls when it is long. The page
  closes with its close key or a tap beside it, or by itself once there was time to read it: 15 to 90 seconds, longer
  for a longer summary, and scrolling starts that time again.
- **Arrows and dots** stand under the list when there are more stories than fit. Left alone for a minute and a half,
  the tile goes back to the newest. A tile too low for two stories above the arrows shows the
  newest alone.
- **In the sidebar:** on a screen of 7 inches or more both tiles can also stand in the sidebar of a page.
- **Roll a long headline:** turn it on in the tile's settings to keep each headline on one line. One too wide for
  it rolls by as Tessera's own long names do, and stands still when it fits; more stories fit on the tile. The two
  newest roll, the others end in dots. Off, a headline wraps. On an e-paper screen it ends in dots.
- **Style:** a list, or a slideshow of one story at a time over the whole tile, the next after **Next story after**
  seconds.
- **How fresh:** the Headlines tile asks for its feeds every 30 minutes. When a feed did not answer, the tile keeps
  the last headlines and says they may be old.

## Good to know

- A headline can be 160 bytes long (about 155 letters); a longer one ends in "…".
- The Headlines tile shows the newest stories of all its feeds together, up to 12. Tessera sends a tile about 2.6 KB,
  so with long headlines and summaries it is about seven.
- On the Headlines tile a summary is what the feed itself says of the story, up to 200 bytes: a sentence or two. For
  longer summaries, use the tile from Home Assistant.
- Very long feeds do not work on the Headlines tile: rss2json sends the whole feed, and Tessera takes at most 64 KB of
  it. BBC News's top stories feed is one (100 stories, about 80 KB); the tile then says "No headlines right now". Most
  news feeds (NYT, NPR, the Guardian, Ars Technica, Hacker News) send 10 stories and work. For a long feed, use a
  Feedparser sensor in Home Assistant with `show_topn` and the **Headlines from Home Assistant** tile instead.
- The tile from Home Assistant shows the first five stories of a Feedparser sensor, sorted newest first. Feedparser
  keeps the feed's own order, which is not always newest first.
- The age needs a time the app can read: rss2json's, or Feedparser's with the date format below. A story without one
  shows only its source.
- Characters the screen's fonts do not have (emoji, some scripts) show as an empty box.
- Tried on the preview bench for the 2.8-inch CYD, the 4-inch Guition, the 4.3-inch Waveshare and the 10.1-inch
  Guition.

## Using feeds from Home Assistant

The **Headlines from Home Assistant** tile shows headlines from a feed that Home Assistant already reads, so the screen needs no outside service. It works with two kinds of entity:

| Source | What the tile gets | Best for |
| :-- | :-- | :-- |
| [Feedparser](https://github.com/custom-components/feedparser) sensor (HACS) | A list of stories under the `entries` attribute: title and published time | Most setups. Recommended. |
| Built-in [Feed Reader](https://www.home-assistant.io/integrations/feedreader/) event entity | The newest story only: its title, its description, and when it arrived | A quick start with nothing to install |

### Set up Feedparser

1. In HACS, add `https://github.com/custom-components/feedparser` as a custom repository (category **Integration**) and install **Feedparser**.
2. Add the feed in **Settings → Devices & services → Add integration → Feedparser**, or in `configuration.yaml`:

```yaml
sensor:
  - platform: feedparser
    name: NYT News                    # entity becomes sensor.nyt_news
    feed_url: https://rss.nytimes.com/services/xml/rss/nyt/HomePage.xml
    date_format: "%Y-%m-%dT%H:%M:%S%:z"
    scan_interval:
      minutes: 30
    show_topn: 8
    remove_summary_image: true
    inclusions:
      - title
      - link
      - published
      - summary
```

3. Restart Home Assistant, then check **Developer tools → States → sensor.nyt_news**. The state is the number of stories, and the stories are in the `entries` attribute.
4. On the tile, pick `sensor.nyt_news`.

### Best practices

- **Use this date format.** `%Y-%m-%dT%H:%M:%S%:z` gives `2026-12-01T22:56:18+00:00`, which the tile reads as a time with its zone, so "2 h ago" is right wherever you are. A format without a zone, such as `%Y-%m-%d %H:%M:%S`, is read as UTC, which is what Feedparser writes unless `local_time` is on. With `local_time: true`, keep the zone in the format, or the ages are off by your distance from UTC.
- **Keep only the fields you show.** `inclusions` with `title`, `link`, `published` and `summary` keeps the sensor small. Leave out `content` and `image`: they make every story much larger and the tile does not use them. Leave out `summary` too if you don't want summaries.
- **Keep the list short.** `show_topn: 8` is plenty for a screen. The tile shows up to five.
- **Don't poll too often.** News sites update every few minutes, but a wall screen doesn't need that. 15 to 60 minutes is kind to the publisher and to your Home Assistant.
- **Strip images from summaries.** Many feeds put an `<img>` tag in the summary. `remove_summary_image: true` drops it.
- **Filter on the Home Assistant side.** `match: "climate|election"` keeps only stories that mention those words, and `exclude_match: "sponsored|newsletter|quiz"` drops the noise. Both ignore case and look at the title and summary.
- **Point the tile at the Feedparser sensor itself.** It keeps the list out of your history database (Feedparser doesn't record `entries`). A template sensor that copies the list into its own attribute saves it again on every change.
- **One sensor per feed.** Give each a short name, because the name becomes the entity id.

### Summaries of a Feedparser sensor

A tap on a story opens it with its summary. For a Feedparser sensor the summary comes from a script you add to Home
Assistant once: a tile's data has no room for every story's summary, so the screen asks for the one you tap. A Feed
Reader event entity and the Headlines tile need no script.

Add it in **Settings → Automations & scenes → Scripts → Add script → Edit in YAML**, and save it with the id
`rss_reader_summary`:

```yaml
alias: RSS reader summary
mode: parallel
fields:
  feed:
    description: The feed's entity, such as sensor.nyt_news
  index:
    description: Which story of its entries, from 0
sequence:
  - variables:
      stories: "{{ state_attr(feed, 'entries') or [] }}"
      story: "{{ stories[index | int(0)] if (index | int(0)) < (stories | count) else {} }}"
      text: >-
        {{ (story.summary if story is mapping and story.summary is defined else '') | string
           | striptags | replace('\n', ' ') | trim | truncate(1000) }}
      result: "{{ {'parts': text | string | batch(130) | map('join') | list} }}"
  - stop: Summary
    response_variable: result
```

It needs `summary` in Feedparser's `inclusions`. It answers up to 1000 letters, in the parts the plugin reads. A script
from an earlier version of this README answers in smaller parts: replace it with this one, or summaries end early.

### A text sensor

A sensor whose state is a headline works too, such as a template sensor of one story you choose. In **Settings →
Devices & services → Helpers → Create helper → Template → Template a sensor**, with this state template:

```jinja
{{ (state_attr('sensor.nyt_news', 'entries') or [{}])[0].title | default('', true) | truncate(250) }}
```

The tile shows its name under the headline; such a sensor has no published time, so there is no age.

### Using the built-in Feed Reader instead

Add **Feed Reader** in **Settings → Devices & services** with the feed URL. It creates an event entity, for example `event.nyt_top_stories` (check yours under **Developer tools → States**). Its attributes are `title`, `description`, `link` and `content` for the newest story only, so the tile shows one headline, and a tap opens it with its description (up to 400 bytes). Its age is when Home Assistant saw the story (the entity's state), not when it was published.

### Read the full story on a Template tile

Headlines are often written to make you tap. To have a summary always in sight, without a tap, use Tessera's [Template tile](https://tessera-maxgramser.on-forge.com/docs/tiles/text): it renders a Home Assistant template and wraps the text, so it can show the summary under the headline.

It needs a screen with 8 MB of flash or more (not the CYD 2.8" or the Hosyond 4").

In the screen editor, add **Template** from the **Screen** group, size it to at least 2×2, and paste:

```jinja
{%- set e = state_attr('sensor.nyt_news', 'entries') -%}
{%- if e -%}
# {{ e[0].title }}
{{ e[0].summary | striptags | trim }}
:accent[{{ as_timestamp(e[0].published) | timestamp_custom('%H:%M') }}]
{%- endif -%}
```

The tile updates as soon as the sensor changes, and hides itself while the sensor has no stories.

To show the top three stories with a short summary each:

```jinja
{%- for s in (state_attr('sensor.nyt_news', 'entries') or [])[:3] %}
**{{ s.title }}**
{{ s.summary | striptags | trim | truncate(140) }}
{%- endfor %}
```

With the Feed Reader event entity, use its `description` instead:

```jinja
# {{ state_attr('event.nyt_top_stories', 'title') }}
{{ state_attr('event.nyt_top_stories', 'description') | striptags | trim }}
```

Things to know:

- The rendered text can be up to 2048 bytes on ESP32-S3 screens and 3584 bytes on ESP32-P4 screens. Text past the tile's room ends with "…".
- The summary needs `summary` in Feedparser's `inclusions` (it's the feed's `<description>`).
- `striptags` removes HTML that some feeds leave in the summary. Pictures, links and emoji can't be shown, and characters the screen's font doesn't have show as an empty box.

## Privacy

The **Headlines** tile: Tessera (the app in Home Assistant, not the screen) asks `api.rss2json.com` for each feed
address you fill in. rss2json sees the address of your Home Assistant and those feed addresses, and fetches the feeds
for you. No key, account or personal data is sent. The free service has a daily limit for each address; a few feeds
every 30 minutes stay well under it.

The **Headlines from Home Assistant** tile sends nothing outside your home: Home Assistant reads the feed itself.
