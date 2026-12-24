#pragma once
#include "Database.h"
#include <atomic>
#include <functional>

namespace cw
{
/** Keeps the library in step with the folders on disk, in the background.
    New files appear at once with what their names say; analysis then fills in the rest.
    An interrupted scan simply carries on next time. Callbacks arrive on the scan thread. */
class Scanner final : private juce::Thread
{
public:
    struct Progress { int done = 0, total = 0; bool running = false; juce::String note; };

    explicit Scanner (Database&);
    ~Scanner() override;

    std::function<void (std::vector<Sample>)> onChanged;
    std::function<void (std::vector<juce::int64>)> onRemoved;
    std::function<void (Progress)> onProgress;

    void start (double oneShotSeconds);     // restarts when already running
    void stop();
    bool isRunning() const                  { return isThreadRunning(); }
    void setOneShotSeconds (double s)       { oneShotSeconds = s; }

private:
    void run() override;
    void analyse (std::vector<Sample>);

    Database& db;
    std::atomic<double> oneShotSeconds { 2.0 };
};
}
