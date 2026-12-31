# Deadbeat DAW

A free, open source music studio for Windows, written in C++.

![Deadbeat's playlist](docs/playlist.webp)

**[Download](https://github.com/zplo123/deadbeat-daw/releases/latest)** · **[Website](https://zplo123.github.io)**

It's a work in progress, and it's built with AI. Found a bug or have an idea? [Open an issue](https://github.com/zplo123/deadbeat-daw/issues).

## What's in it

- **Playlist** with clips you can loop, stretch, split and consolidate
- **Drum machine** with triplets, rolls, swing and patterns by genre
- **Wavetable synth** with a mod matrix, comb filters, graintables and its own effects
- **Piano roll** that can write chords, basslines and melodies in your key
- **Recording** with ASIO, a measured latency reading, noise removal and auto-tune
- **Mixer** with sends, sidechain, a dynamic EQ, a loudness meter and more than 30 effects
- **Ask Deadbeat**, a tiny assistant that works offline
- **Stream mirror** for sending your sound to OBS or Discord

It comes with 85 kicks, snares, claps, hats and percs made by Zplo, in the `Deadbeat Drums` folder. To use your own, click a drum and choose the folder your samples are in.

To get a new version, open **Settings** and click **Check for updates**.

## Build it

You need Windows 10 or 11, Git, and Visual Studio 2022 or newer with the C++ workload.

    .\build.ps1 -Run

The first build downloads JUCE 8.0.15, unless there's already a copy in `%USERPROFILE%\.deadbeat-dev\JUCE`. The script also runs the tests.

| Folder | What's there |
|---|---|
| `src/engine` | sound: synth, drums, effects, mixer, recording, projects |
| `src/ui` | every window and control |
| `src/assistant` | Ask Deadbeat |
| `tests` | tests for the sound and the windows |
| `Deadbeat Drums` | the drum samples that come with it |

## License

Copyright (C) 2026 Zplo

Deadbeat is free software under the [GNU Affero General Public License, version 3](LICENSE). You can use, change and share it, as long as you share your source code under the same license. It comes with no warranty.

- [JUCE](https://juce.com), used under AGPLv3, includes the Steinberg ASIO SDK, used under GPLv3.
- The drums in `Deadbeat Drums` were made by Zplo. You can use them in your own music.
- The fonts have their own licenses, in [assets/fonts/LICENSES.txt](assets/fonts/LICENSES.txt).

ASIO is a registered trademark of Steinberg Media Technologies GmbH. Deadbeat isn't connected to or endorsed by the makers of any other music software.
