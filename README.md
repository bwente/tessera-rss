# RSS reader

> Needs Tessera 0.4.113 (screen firmware 0.72.0) or newer.

The newest headlines of your news feeds on a tile, newest first, with how long ago each story came out and where it
came from. Two tiles:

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

- **Rows:** each story is a headline with a line under it: how long ago it came out, and the feed it came from. A wide
  tile gives each headline one line, a narrow one two; a single cell shows one story.
- **Roll a long headline:** turn it on in the tile's settings to keep each headline on one line. One too wide for
  it rolls by as Tessera's own long names do, and stands still when it fits; more stories fit on the tile. The two
  newest roll, the others end in dots. Off, a headline wraps onto a second line. On an e-paper screen it ends in dots.
- **Style:** a list, or a slideshow of one story at a time ([Slideshow, and the summary on a tap](#slideshow-and-the-summary-on-a-tap)).
- **Tap the tile** for the next page of stories (on a slideshow from Home Assistant: the story's summary). After the last page it starts again at the newest.
- **How fresh:** the Headlines tile asks for its feeds every 30 minutes. When a feed did not answer, the tile keeps
  the last headlines and says they may be old.

## Good to know

- Headlines are cut at 48 bytes (about 45 letters): Tessera sends a plugin no longer texts. For the whole story, add a
  Template tile beside it ([Read the full story](#read-the-full-story-on-a-template-tile)).
- The Headlines tile keeps the newest 12 stories of all its feeds together. rss2json's free use usually gives 10
  stories per feed.
- Very long feeds do not work on the Headlines tile: rss2json sends the whole feed, and Tessera takes at most 64 KB of
  it. BBC News's top stories feed is one (100 stories, about 80 KB); the tile then says "No headlines right now". Most
  news feeds (NYT, NPR, the Guardian, Ars Technica, Hacker News) send 10 stories and work. For a long feed, use a
  Feedparser sensor in Home Assistant with `show_topn` and the **Headlines from Home Assistant** tile instead.
- The tile from Home Assistant shows the first six stories of a Feedparser sensor, sorted newest first. Feedparser
  keeps the feed's own order, which is not always newest first.
- The age needs a time the app can read: rss2json's, or Feedparser's with the date format below. A story without one
  shows only its source.
- Characters the screen's fonts do not have (emoji, some scripts) show as an empty box.
- Tried on the preview bench for the 2.8-inch CYD, the 4-inch Guition, the 4.3-inch Waveshare and the 10.1-inch
  Guition. Not yet tried on a real screen.

## Using feeds from Home Assistant

The **Headlines from Home Assistant** tile shows headlines from a feed that Home Assistant already reads, so the screen needs no outside service. It works with two kinds of entity:

| Source | What the tile gets | Best for |
| :-- | :-- | :-- |
| [Feedparser](https://github.com/custom-components/feedparser) sensor (HACS) | A list of stories under the `entries` attribute: title and published time | Most setups. Recommended. |
| Built-in [Feed Reader](https://www.home-assistant.io/integrations/feedreader/) event entity | The newest story only: its title, and when it arrived | A quick start with nothing to install |

Tessera cuts plugin text at 48 bytes, so long headlines end early on the tile. To read the whole story, add a Template tile next to it (see [Read the full story](#read-the-full-story-on-a-template-tile)).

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
- **Keep only the fields you show.** `inclusions` with `title`, `link`, `published` and `summary` keeps the sensor small. Leave out `content` and `image`: they make every story much larger and the tile does not use them. Leave out `summary` too if you don't plan a Template tile.
- **Keep the list short.** `show_topn: 8` is plenty for a screen. The tile shows up to six stories.
- **Don't poll too often.** News sites update every few minutes, but a wall screen doesn't need that. 15 to 60 minutes is kind to the publisher and to your Home Assistant.
- **Strip images from summaries.** Many feeds put an `<img>` tag in the summary. `remove_summary_image: true` drops it.
- **Filter on the Home Assistant side.** `match: "climate|election"` keeps only stories that mention those words, and `exclude_match: "sponsored|newsletter|quiz"` drops the noise. Both ignore case and look at the title and summary.
- **Point the tile at the Feedparser sensor itself.** It keeps the list out of your history database (Feedparser doesn't record `entries`). A template sensor that copies the list into its own attribute saves it again on every change.
- **One sensor per feed.** Give each a short name, because the name becomes the entity id.

### Slideshow, and the summary on a tap

Set **Style** to **Slideshow** for one story at a time over the whole tile, the next after **Next story after**
seconds. On the tile from Home Assistant, a tap shows the story in a popup with its summary. The summary comes from a
script you add to Home Assistant once, because Tessera sends a plugin no text longer than 48 bytes at a time: the
script answers the summary in short pieces and the popup puts them together (up to about 480 letters). On the
Headlines tile, a tap shows the next story: summaries need a feed Home Assistant reads.

The popup closes on a tap, or by itself once there was time to read it: 15 to 45 seconds after the summary
came, longer for a longer one.

Add the script in **Settings → Automations & scenes → Scripts → Add script → Edit in YAML**, and save it with the id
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
        {{ ((story.summary if story is mapping and story.summary is defined else state_attr(feed, 'description'))
            or '') | striptags | replace('\n', ' ') | trim | truncate(480) }}
      result: "{{ {'parts': text | batch(12) | map('join') | list} }}"
  - stop: Summary
    response_variable: result
```

It needs `summary` in Feedparser's `inclusions`. For a Feed Reader event entity it answers its `description`.

### A whole headline from a text sensor

Tessera cuts a plugin's texts at 48 bytes, but an entity's state reaches the tile whole up to 160 bytes. So for the
newest story in full, make a template sensor whose state is its headline and pick it on the **Headlines from Home
Assistant** tile; turn on **Roll a long headline** to see all of it on one line. In **Settings → Devices & services →
Helpers → Create helper → Template → Template a sensor**, with this state template:

```jinja
{{ (state_attr('sensor.nyt_news', 'entries') or [{}])[0].title | default('', true) | truncate(250) }}
```

The tile shows its name under the headline; such a sensor has no published time, so there is no age.

### Using the built-in Feed Reader instead

Add **Feed Reader** in **Settings → Devices & services** with the feed URL. It creates an event entity, for example `event.nyt_top_stories` (check yours under **Developer tools → States**). Its attributes are `title`, `description`, `link` and `content` for the newest story only, so the tile shows one headline. Its age is when Home Assistant saw the story (the entity's state), not when it was published.

### Read the full story on a Template tile

Headlines are often written to make you tap, and a screen can't be tapped through to the article. Tessera's [Template tile](https://tessera-maxgramser.on-forge.com/docs/tiles/text) renders a Home Assistant template and wraps the text, so it can show the summary under the headline.

It needs a screen with 8 MB of flash or more (not the CYD 2.8" or the Hosyond 4"). It's on the dev version now and comes with the next Tessera release.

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
