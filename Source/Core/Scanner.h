#pragma once
#include "Database.h"
#include <atomic>
#include <functional>

namespace cw
{
/** Keeps the library in step with the folders on disk, in the background.
    Files appear as they are found, with what their names say; analysis then fills in the rest.
    An interrupted scan simply carries on next time. Callbacks arrive on the scan thread. */
class Scanner final : private juce::Thread
{
public:
    struct Progress { int done = 0, total = 0; bool running = false; juce::String note; };

    explicit Scanner (const juce::File& database);
    ~Scanner() override;

    std::function<void (std::vector<Sample>)> onChanged;            // new or re-read; user edits elsewhere win
    std::function<void (std::vector<Sample>)> onMoved;              // now holds the edits of the file it was moved from
    std::function<void (std::vector<juce::int64>)> onRemoved;
    std::function<void (Progress)> onProgress;

    void start (double oneShotSeconds);     // restarts when already running
    void requestStop()                      { signalThreadShouldExit(); notify(); }
    void stop();
    bool isRunning() const                  { return isThreadRunning(); }
    void setOneShotSeconds (double s)       { oneShotSeconds = s; }

    /** Leaves the disk alone while something the user is waiting for is read. Calls nest. */
    void hold()                             { ++holds; }
    void release()                          { --holds; }

private:
    struct Worker;
    void run() override;
    void analyse (Database&, const std::vector<juce::int64>&);
    void report (Progress p)                { if (onProgress) onProgress (std::move (p)); }

    const juce::File databaseFile;
    std::atomic<double> oneShotSeconds { 2.0 };
    std::atomic<int> holds { 0 };
};
}
