#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// Differences between desktop and phones/tablets (iPhone, iPad, Android) kept in
// one place, so the views can stay the same everywhere.
namespace platform {

#if JUCE_IOS || JUCE_ANDROID
inline constexpr bool isMobile = true;
#else
inline constexpr bool isMobile = false;
#endif

// The file the person picked in an open chooser. On phones and tablets the
// system hands over a document link (Files, iCloud, Google Drive...) rather than
// a path, so the document is copied into the app's own storage first.
juce::File pickedFile(const juce::FileChooser& chooser);
juce::Array<juce::File> pickedFiles(const juce::FileChooser& chooser);

// File-type filter for an open chooser. Phones and tablets get no filter, because
// their pickers grey out types they do not know (such as .ohm or .scl).
inline juce::String patterns(const juce::String& desktopPatterns) { return isMobile ? juce::String() : desktopPatterns; }

// Where projects and exports are written on phones and tablets: the app's
// Documents folder, which iOS shows in the Files app under "On My iPhone/iPad".
juce::File documentsFolder();

// A file name in documentsFolder() that does not overwrite an existing one.
juce::File freshDocument(const juce::String& nameWithExtension);

// Opens the system share sheet (Save to Files, Google Drive, AirDrop, email...)
// for finished files. Does nothing on desktop.
void share(const juce::Array<juce::File>& files, juce::Component* from);

// Copies a whole folder (stems, GarageBand) into one .zip so it can be shared.
juce::File zipFolder(const juce::File& folder);

} // namespace platform
