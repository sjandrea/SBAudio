#pragma once
// Gives a test run its own, empty Delta session folder (DELTA_SESSIONS_DIR, read by
// Session::rootDirectory()), so tests never see or touch the user's own analyses in
// ~/Library/Application Support/SLOWHAND/Delta/Sessions. The folder is removed afterwards
// (kept and printed when DELTA_KEEP is set).
#include <juce_core/juce_core.h>
#include <cstdlib>

struct IsolatedSessions
{
    juce::File dir;

    IsolatedSessions()
    {
        dir = juce::File::createTempFile ("delta-sessions");
        dir.createDirectory();
        setenv ("DELTA_SESSIONS_DIR", dir.getFullPathName().toRawUTF8(), 1);
    }

    ~IsolatedSessions()
    {
        if (juce::SystemStats::getEnvironmentVariable ("DELTA_KEEP", {}).isNotEmpty())
            printf ("Testøkter beholdt i %s\n", dir.getFullPathName().toRawUTF8());
        else if (dir.getParentDirectory() == juce::File::getSpecialLocation (juce::File::tempDirectory))
            dir.deleteRecursively();
        unsetenv ("DELTA_SESSIONS_DIR");
    }
};
