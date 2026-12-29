#include "ui/IFileDialogBackend.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace leeos
{

JuceFileDialogBackend::~JuceFileDialogBackend() = default;

void JuceFileDialogBackend::openAudioFile(const std::string& initialDir, Callback onComplete)
{
    if (activeChooser_ != nullptr)
        return;

    const juce::File startDir = initialDir.empty()
        ? juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        : juce::File(initialDir);

    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Load Audio Sample",
        startDir,
        "*.wav;*.flac;*.aiff;*.aif;*.ogg");

    const int flags = juce::FileBrowserComponent::openMode
                    | juce::FileBrowserComponent::canSelectFiles;

    activeChooser_->launchAsync(flags, [this, cb = std::move(onComplete)](const juce::FileChooser& chooser) {
        const juce::File result = chooser.getResult();
        activeChooser_.reset();
        if (!cb)
            return;
        if (result.existsAsFile())
            cb(result.getFullPathName().toStdString());
        else
            cb(std::nullopt);
    });
}

void JuceFileDialogBackend::openDirectory(const std::string& initialDir, Callback onComplete)
{
    if (activeChooser_ != nullptr)
        return;

    const juce::File startDir = initialDir.empty()
        ? juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        : juce::File(initialDir);

    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Add Sample Library Root Folder",
        startDir);

    const int flags = juce::FileBrowserComponent::openMode
                    | juce::FileBrowserComponent::canSelectDirectories;

    activeChooser_->launchAsync(flags, [this, cb = std::move(onComplete)](const juce::FileChooser& chooser) {
        const juce::File result = chooser.getResult();
        activeChooser_.reset();
        if (!cb)
            return;
        if (result.isDirectory())
            cb(result.getFullPathName().toStdString());
        else
            cb(std::nullopt);
    });
}

void JuceFileDialogBackend::saveProjectFile(const std::string& initialDir, Callback onComplete)
{
    if (activeChooser_ != nullptr)
        return;

    const juce::File startDir = initialDir.empty()
        ? juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        : juce::File(initialDir);

    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Save Project As",
        startDir,
        "*.leeos");

    const int flags = juce::FileBrowserComponent::saveMode
                    | juce::FileBrowserComponent::canSelectFiles
                    | juce::FileBrowserComponent::warnAboutOverwriting;

    activeChooser_->launchAsync(flags, [this, cb = std::move(onComplete)](const juce::FileChooser& chooser) {
        const juce::File result = chooser.getResult();
        activeChooser_.reset();
        if (!cb)
            return;
        if (result != juce::File())
        {
            const juce::File withExt = result.hasFileExtension(".leeos") ? result : result.withFileExtension(".leeos");
            cb(withExt.getFullPathName().toStdString());
        }
        else
        {
            cb(std::nullopt);
        }
    });
}

void JuceFileDialogBackend::openProjectFile(const std::string& initialDir, Callback onComplete)
{
    if (activeChooser_ != nullptr)
        return;

    const juce::File startDir = initialDir.empty()
        ? juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        : juce::File(initialDir);

    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Open Project",
        startDir,
        "*.leeos");

    const int flags = juce::FileBrowserComponent::openMode
                    | juce::FileBrowserComponent::canSelectFiles;

    activeChooser_->launchAsync(flags, [this, cb = std::move(onComplete)](const juce::FileChooser& chooser) {
        const juce::File result = chooser.getResult();
        activeChooser_.reset();
        if (!cb)
            return;
        if (result.existsAsFile())
            cb(result.getFullPathName().toStdString());
        else
            cb(std::nullopt);
    });
}

void JuceFileDialogBackend::saveExportWavFile(const std::string& initialDir, Callback onComplete)
{
    if (activeChooser_ != nullptr)
        return;

    const juce::File startDir = initialDir.empty()
        ? juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        : juce::File(initialDir);

    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Export Audio (WAV)",
        startDir,
        "*.wav");

    const int flags = juce::FileBrowserComponent::saveMode
                    | juce::FileBrowserComponent::canSelectFiles
                    | juce::FileBrowserComponent::warnAboutOverwriting;

    activeChooser_->launchAsync(flags, [this, cb = std::move(onComplete)](const juce::FileChooser& chooser) {
        const juce::File result = chooser.getResult();
        activeChooser_.reset();
        if (!cb)
            return;
        if (result != juce::File())
        {
            const juce::File withExt = result.hasFileExtension(".wav") ? result : result.withFileExtension(".wav");
            cb(withExt.getFullPathName().toStdString());
        }
        else
        {
            cb(std::nullopt);
        }
    });
}

} // namespace leeos
