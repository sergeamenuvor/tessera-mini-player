# Mini player

Two tiles: **Radio**, for stations, in the colours of the logo of what plays; and **Mini player**, for everything a media
player can do.

A small media player on one tile: the cover, the song, the keys, the volume and the progress. It follows the idea of the
Mini Media Player card for Home Assistant's dashboards, written new for Tessera, and is made for Waveshare's 7-inch screens.

## Set up

1. Add the plugin to the screen in Tessera and let the screen update.
2. For radio: add Home Assistant's **Radio Browser** integration (it is free and needs no account), place the **Radio** tile,
   choose its media player and pick up to sixteen stations by typing their names.
3. For radio and everything else on one tile: place the **Mini player** tile on a page and choose its media player.
4. If you like, choose up to four shortcuts (a script or a scene each) and up to four speakers to group with.

The screen must be allowed to perform Home Assistant actions.

The **Mini player** takes the same stations, under **Stations**: they are buttons on it from 2 x 2 up. Where
not all of them fit, **More** turns to the rest.

## What it does

- Only the keys your player supports show, and only what fits the size. 2 x 1 is a slim row; 4 x 2 adds volume, shuffle
  and repeat; 4 x 3 adds the shortcuts.
- Tap the volume bar to set the volume, and the progress bar to jump in the song. A finger cannot drag on a tile.
- The speakers key, or a tap on the song, opens a card with the sources and the speakers to play together with.
- **Highest volume** is the end of the volume bar.

## Good to know

- To start a playlist, make a script in Home Assistant that plays it and choose that as a shortcut.
- A source whose name is longer than 46 characters is left out of the list.
- Text to speech is not in it.
- Sixteen stations is the most Tessera keeps in one list, and 1280 bytes the most it keeps of a tile's settings. A station
  takes about 75 of them, so with long names, shortcuts or speakers the list is full a little earlier. A second tile has
  room for more.

## Logos

Both tiles look for a station's logo in three places and take the first they find:

1. A picture of your own: `www/radio/` in Home Assistant's configuration folder, named after the station in small letters
   with every space or sign as one underscore. "Radio Nova" is `radio_nova.png`, "Chérie FM" is `cherie_fm.png`. Home
   Assistant only serves a `www` folder that was there when it started.
2. The logo the Radio Browser knows, when **Find logos on the internet** is on.
3. The picture the media player shows itself.

Without any of them the tile shows the station's initials and keeps its plain look.

## Privacy

The app asks the Radio Browser (de1.api.radio-browser.info) for the stations you search and pick. Their logos come through
wsrv.nl, a public picture service, which so sees the logo's address and your home's internet address. Switch **Find logos
on the internet** off to leave it out.
