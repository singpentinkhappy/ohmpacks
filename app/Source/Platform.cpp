#include "Platform.h"

namespace platform {

#if JUCE_IOS || JUCE_ANDROID
namespace {

juce::String displayName(const juce::URL& url)
{
   #if JUCE_ANDROID
    // content:// links name the document by id ("audio:31"), not by file name.
    const auto documentName = juce::AndroidDocument::fromDocument(url).getInfo().getName();
    if (documentName.isNotEmpty()) return documentName;
   #endif
    const auto fileName = juce::URL::removeEscapeChars(url.getFileName());
    return fileName.isNotEmpty() ? fileName : juce::String("Imported file");
}

juce::File localCopy(const juce::URL& url)
{
    if (url.isEmpty()) return {};
    if (url.isLocalFile()) {
        const auto f = url.getLocalFile();
        if (f.existsAsFile() && f.hasReadAccess()) return f;
    }
    auto in = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress));
    if (in == nullptr) return {};
    auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OHMPACKS-imports");
    folder.createDirectory();
    const auto target = folder.getChildFile(juce::File::createLegalFileName(displayName(url)));
    target.deleteFile();
    juce::FileOutputStream out(target);
    if (!out.openedOk() || out.writeFromInputStream(*in, -1) < 0) return {};
    out.flush();
    return target;
}

} // namespace
#endif

juce::File pickedFile(const juce::FileChooser& chooser)
{
   #if JUCE_IOS || JUCE_ANDROID
    return localCopy(chooser.getURLResult());
   #else
    return chooser.getResult();
   #endif
}

juce::Array<juce::File> pickedFiles(const juce::FileChooser& chooser)
{
   #if JUCE_IOS || JUCE_ANDROID
    juce::Array<juce::File> files;
    for (const auto& url : chooser.getURLResults())
        if (auto f = localCopy(url); f.existsAsFile()) files.add(f);
    return files;
   #else
    return chooser.getResults();
   #endif
}

juce::File documentsFolder()
{
   #if JUCE_ANDROID
    // The app's own storage: no storage permission needed; files leave through share().
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("files").getChildFile("Documents");
   #elif JUCE_IOS
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
   #else
    auto dir = juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("OHMPACKS");
   #endif
    dir.createDirectory();
    return dir;
}

juce::File freshDocument(const juce::String& nameWithExtension)
{
    return documentsFolder().getNonexistentChildFile(juce::File::createLegalFileName(nameWithExtension)
                                                         .upToLastOccurrenceOf(".", false, false),
                                                     "." + nameWithExtension.fromLastOccurrenceOf(".", false, false), false);
}

void share(const juce::Array<juce::File>& files, juce::Component* from)
{
   #if JUCE_CONTENT_SHARING
    juce::Array<juce::URL> urls;
    for (const auto& f : files) urls.add(juce::URL(f));
    if (urls.isEmpty()) return;
    // The share sheet closes when this handle is released, so keep the latest one alive.
    static juce::ScopedMessageBox current;
    current = juce::ContentSharer::shareFilesScoped(urls, [](bool, const juce::String&) {}, from);
   #else
    juce::ignoreUnused(files, from);
   #endif
}

juce::File zipFolder(const juce::File& folder)
{
    juce::ZipFile::Builder zip;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles))
        zip.addFile(entry.getFile(), 9,
                    (folder.getFileName() + "/" + entry.getFile().getRelativePathFrom(folder)).replaceCharacter('\\', '/'));
    const auto target = folder.getSiblingFile(folder.getFileName() + ".zip");
    target.deleteFile();
    juce::FileOutputStream out(target);
    if (!out.openedOk() || !zip.writeToStream(out, nullptr)) return {};
    return target;
}

} // namespace platform
