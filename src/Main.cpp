#include "ui/MainComponent.h"

// A copy with another name can run beside the real one, with settings of its own
#ifndef DEADBEAT_NAME
 #define DEADBEAT_NAME "Deadbeat"
#endif

namespace deadbeat
{

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (juce::PropertiesFile& s) : DocumentWindow ("Deadbeat", theme::back, allButtons), settings (s)
    {
        theme::frame (*this);
        auto* main = new MainComponent (settings);
        main->onTitleChange = [this] (const juce::String& title) { setName (title); };
        setContentOwned (main, true);
        setResizable (true, false);
        setResizeLimits (1416, 750 + theme::titleBarHeight + 8, 10000, 10000);

        if (! restoreWindowStateFromString (settings.getValue ("window")))
        {
            const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt();
            setBounds (screen.withSizeKeepingCentre (juce::jmin (getWidth(), screen.getWidth() - 20), juce::jmin (getHeight(), screen.getHeight() - 16)));
        }

        setName ("Untitled - Deadbeat");
        setVisible (true);
        theme::drawSteadily (*this);
        main->grabKeyboardFocus();
    }

    ~MainWindow() override    { settings.setValue ("window", getWindowStateAsString()); }

    // Windows makes a new window behind the scenes when its style changes, and that one starts out on the graphics card again
    void parentHierarchyChanged() override
    {
        DocumentWindow::parentHierarchyChanged();
        theme::drawSteadily (*this);
    }

    MainComponent& getMain()  { return *static_cast<MainComponent*> (getContentComponent()); }

    void closeButtonPressed() override
    {
        getMain().ifSafeToClose ([] { juce::JUCEApplication::quit(); });
    }

private:
    juce::PropertiesFile& settings;
};

class Application final : public juce::JUCEApplication
{
public:
    // The new version starts here, as only one can run at a time and this is where the old one stops counting
    ~Application() override
    {
        if (restarts)
            app.startAsProcess (reopen == juce::File() ? juce::String() : reopen.getFullPathName().quoted());
    }

    const juce::String getApplicationName() override       { return DEADBEAT_NAME; }
    const juce::String getApplicationVersion() override    { return DEADBEAT_VERSION; }
    bool moreThanOneInstanceAllowed() override             { return false; }

    void initialise (const juce::String& commandLine) override
    {
        theme::keepGraphicsLoaded();
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

        juce::PropertiesFile::Options options;
        options.applicationName = DEADBEAT_NAME;
        options.folderName = DEADBEAT_NAME;
        options.filenameSuffix = ".settings";
        settings.setStorageParameters (options);

        window = std::make_unique<MainWindow> (*settings.getUserSettings());
        open (commandLine);

        window->getMain().onRestart = [this] (const juce::File& project)
        {
            restarts = true;
            reopen = project;
            quit();
        };
        updates::cleanUp (app);
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        window->toFront (true);
        open (commandLine);
    }

    void systemRequestedQuit() override    { window->closeButtonPressed(); }

    void shutdown() override
    {
        window = nullptr;
        settings.closeFiles();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

private:
    void open (const juce::String& commandLine)
    {
        const auto path = commandLine.trim().unquoted();

        if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
            window->getMain().openFile (juce::File (path));
    }

    theme::LookAndFeel lookAndFeel;
    juce::ApplicationProperties settings;
    std::unique_ptr<MainWindow> window;
    const juce::File app = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    juce::File reopen;
    bool restarts = false;
};

} // namespace deadbeat

START_JUCE_APPLICATION (deadbeat::Application)
