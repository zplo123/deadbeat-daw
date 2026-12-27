# Deadbeat DAW

A music studio for Windows: playlist, piano roll, drum machine, wavetable synth, vocal recording and a full mixer.

Download: https://zplo123.github.io/#daw

No drum samples are included. Click a drum in Deadbeat and choose your samples folder.

## Build it

You need Windows 10 or 11, Git, and Visual Studio 2022 or newer with the C++ workload.

    .\build.ps1 -Run

The first build downloads JUCE 8.0.15, unless there is already a copy in `%USERPROFILE%\.deadbeat-dev\JUCE`. The script also runs the tests.

## Licence

Copyright (C) 2026 Zplo

This program is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License, version 3, as published by the Free Software Foundation. It comes with no warranty. See `LICENSE`.

Built with [JUCE](https://juce.com) (AGPLv3), which includes the Steinberg ASIO SDK (used here under GPLv3).

ASIO is a registered trademark of Steinberg Media Technologies GmbH.
