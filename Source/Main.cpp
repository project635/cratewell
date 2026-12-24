#include "UI/MainComponent.h"

namespace cw
{
class Window final : public juce::DocumentWindow
{
public:
    Window (Database& db, juce::PropertiesFile& settings)
        : juce::DocumentWindow ("Cratewell", theme().back, allButtons), store (settings)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false); setResizeLimits (900, 560, 10000, 10000);
        main = new MainComponent (db, settings);
        main->setSize (1280, 780);
        setContentOwned (main, true);
        if (! restoreWindowStateFromString (settings.getValue ("window"))) centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    ~Window() override { store.setValue ("window", getWindowStateAsString()); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    MainComponent* main;
private:
    juce::PropertiesFile& store;
};

/** Options for testing and support:
      --data=<folder>   keep the library and settings somewhere else
      --theme=dark|light   ignore the Windows setting
      --add=<folder>    add a folder at start-up */
class App final : public juce::JUCEApplication, private juce::DarkModeSettingListener
{
public:
    const juce::String getApplicationName() override       { return "Cratewell"; }
    const juce::String getApplicationVersion() override    { return CW_VERSION; }
    bool moreThanOneInstanceAllowed() override             { return getCommandLineParameters().contains ("--data"); }

    void initialise (const juce::String&) override
    {
        const juce::ArgumentList args ("Cratewell", getCommandLineParameterArray());
        auto data = dragFolder().getParentDirectory();
        if (args.containsOption ("--data")) data = juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--data").unquoted());
        forcedTheme = args.getValueForOption ("--theme");

        juce::PropertiesFile::Options o; o.millisecondsBeforeSaving = 1000;
        settings = std::make_unique<juce::PropertiesFile> (data.getChildFile ("Cratewell.settings"), o);
        database = std::make_unique<Database> (data.getChildFile ("Library.db"));
        look = std::make_unique<LookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (look.get());
        if (const auto r = database->open(); r.failed())
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Cratewell could not open its library")
                .withMessage (r.getErrorMessage() + "\n\nThe file is:\n" + data.getChildFile ("Library.db").getFullPathName()).withButton ("Close"), [this] (int) { quit(); });
            return;
        }
        applyTheme();
        window = std::make_unique<Window> (*database, *settings);
        window->main->themeChanged();
        tips = std::make_unique<juce::TooltipWindow> (nullptr, 600);
        juce::Desktop::getInstance().addDarkModeSettingListener (this);
        if (args.containsOption ("--add")) window->main->addFolder (juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--add").unquoted()));
    }
    void shutdown() override
    {
        juce::Desktop::getInstance().removeDarkModeSettingListener (this);
        tips.reset(); window.reset(); database.reset();
        if (settings != nullptr) settings->saveIfNeeded();
        settings.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
    void anotherInstanceStarted (const juce::String&) override { if (window != nullptr) { window->setMinimised (false); window->toFront (true); } }

private:
    void applyTheme()
    {
        setDarkTheme (forcedTheme.isNotEmpty() ? forcedTheme == "dark" : juce::Desktop::getInstance().isDarkModeActive());
        look->refresh();
    }
    void darkModeSettingChanged() override
    {
        applyTheme();
        if (window != nullptr) { window->setBackgroundColour (theme().back); window->main->themeChanged(); }
    }
    juce::String forcedTheme;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<Database> database;
    std::unique_ptr<LookAndFeel> look;
    std::unique_ptr<Window> window;
    std::unique_ptr<juce::TooltipWindow> tips;
};
}

START_JUCE_APPLICATION (cw::App)
