#pragma once

#include "Updater.h"
#include <juce_cryptography/juce_cryptography.h>

namespace deadbeat
{

// Finding, checking and installing new versions, without the internet.
struct UpdaterTests final : juce::UnitTest
{
    UpdaterTests() : UnitTest ("Updates") {}

    static juce::String describe (const juce::String& tag, const juce::String& name, const juce::String& address, const juce::String& digest, int size = 1000)
    {
        return "{\"tag_name\":\"" + tag + "\",\"html_url\":\"https://github.com/zplo123/deadbeat-daw/releases/tag/" + tag + "\",\"assets\":[{\"name\":\"" + name
               + "\",\"browser_download_url\":\"" + address + "\",\"digest\":\"" + digest + "\",\"size\":" + juce::String (size) + "}]}";
    }

    // A folder with an old Deadbeat in it, and a zip of a new one
    struct Place
    {
        explicit Place (bool hasApp = true)
        {
            drums.getChildFile ("Kicks/mine.wav").create();
            drums.getChildFile ("Kicks/mine.wav").replaceWithText ("changed by hand");
            app.replaceWithText ("old app");
            juce::ZipFile::Builder builder;
            const auto add = [&] (const juce::String& name, const juce::String& text)
            {
                builder.addEntry (new juce::MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, "Deadbeat DAW/" + name, juce::Time::getCurrentTime());
            };
            if (hasApp)
                add ("Deadbeat.exe", "new app");
            add ("Deadbeat Drums/Kicks/mine.wav", "as it came");
            add ("Deadbeat Drums/Snares/new one.wav", "new drum");
            {
                juce::FileOutputStream out (zip);
                builder.writeToStream (out, nullptr);
            }
            release.version = "9.0.0";
            release.zip = juce::URL (zip);
            release.size = zip.getSize();
            release.sha256 = juce::SHA256 (zip).toHexString();
        }
        ~Place()    { root.deleteRecursively(); }

        juce::File root = juce::File::createTempFile ("update"), app = root.getChildFile ("my app/Deadbeat.exe"), drums = app.getSiblingFile ("Deadbeat Drums"),
                   left = app.getSiblingFile ("Deadbeat update"), zip = root.getChildFile ("new.zip");
        updates::Release release;
    };

    void runTest() override
    {
        const auto go = [] (double) { return true; };

        beginTest ("Only a higher version is newer");
        expect (updates::isNewer ("0.3.4", "0.3.3") && updates::isNewer ("v0.10.0", "0.9.9") && updates::isNewer ("1.0", "0.9.9") && updates::isNewer ("0.3.3.1", "0.3.3"));
        expect (! updates::isNewer ("0.3.3", "0.3.3") && ! updates::isNewer ("0.3.2", "0.3.3") && ! updates::isNewer ("0.4", "0.4.0"));
        expect (! updates::isNewer ("", "0.3.3") && ! updates::isNewer ("0.4.0-beta", "0.3.3") && ! updates::isNewer ("9..1", "0.3.3") && ! updates::isNewer ("new", "0.3.3"));

        beginTest ("GitHub's answer is read, and turned down if the download couldn't be trusted");
        {
            const juce::String name ("Deadbeat-DAW-Windows.zip"), address ("https://github.com/zplo123/deadbeat-daw/releases/download/v0.4.0/" + name), digest ("sha256:" + juce::String::repeatedString ("aB", 32));
            updates::Release r;
            expect (updates::read (describe ("v0.4.0", name, address, digest), r).wasOk());
            expect (r.version == "0.4.0" && r.size == 1000 && r.sha256 == juce::String::repeatedString ("ab", 32) && r.page.endsWith ("/tag/v0.4.0") && r.zip.toString (false) == address);
            updates::Release none;
            expect (updates::read (describe ("v0.4.0", "Source.zip", address, digest), none).failed());
            expect (updates::read (describe ("v0.4.0", name, "https://example.com/" + name, digest), none).failed());
            expect (updates::read (describe ("v0.4.0", name, address, {}), none).failed());
            expect (updates::read (describe ("v0.4.0", name, address, digest, 0), none).failed());
            expect (updates::read (describe ("latest", name, address, digest), none).failed());
            expect (updates::read ("<html>", none).failed() && updates::read ({}, none).failed() && none.version.isEmpty());
        }

        beginTest ("An update replaces the app, adds what's missing, and leaves your own files alone");
        {
            Place p;
            auto last = 0.0;
            auto forwards = true;
            const auto fetched = updates::fetch (p.release, p.app, [&] (double at) { forwards = forwards && at >= last && at <= 1.0; last = at; return true; });
            expect (fetched.wasOk() && forwards, fetched.getErrorMessage());
            expectEquals (p.app.loadFileAsString(), juce::String ("old app"), "nothing changes until it's installed");
            expect (updates::install (p.app).wasOk());
            expectEquals (p.app.loadFileAsString(), juce::String ("new app"));
            expectEquals (p.drums.getChildFile ("Kicks/mine.wav").loadFileAsString(), juce::String ("changed by hand"));
            expectEquals (p.drums.getChildFile ("Snares/new one.wav").loadFileAsString(), juce::String ("new drum"));
            updates::cleanUp (p.app);
            expect (! p.left.exists() && p.app.existsAsFile());
        }

        beginTest ("An app that was renamed keeps its name");
        {
            Place p;
            const auto renamed = p.app.getSiblingFile ("My DAW.exe");
            p.app.moveFileTo (renamed);
            expect (updates::fetch (p.release, renamed, go).wasOk() && updates::install (renamed).wasOk());
            expect (renamed.loadFileAsString() == "new app" && ! p.app.exists());
        }

        beginTest ("A damaged, short, cancelled or empty download changes nothing and leaves nothing behind");
        for (int way = 0; way < 5; ++way)
        {
            Place p (way != 3);
            if (way == 0)    p.release.sha256 = juce::String::repeatedString ("0", 64);
            if (way == 1)    p.release.size += 10;
            if (way == 4)    p.release.zip = juce::URL (p.root.getChildFile ("gone.zip"));
            const auto result = updates::fetch (p.release, p.app, [way] (double) { return way != 2; });
            expect (result.failed(), "way " + juce::String (way));
            expect (updates::install (p.app).failed());
            expect (p.app.loadFileAsString() == "old app" && ! p.left.exists(), "way " + juce::String (way));
        }
    }
};

} // namespace deadbeat
