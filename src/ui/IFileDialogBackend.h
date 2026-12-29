#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace juce
{
class FileChooser;
}

namespace leeos
{

class IFileDialogBackend
{
public:
    using Callback = std::function<void(std::optional<std::string>)>;

    virtual ~IFileDialogBackend() = default;
    virtual void openAudioFile(const std::string& initialDir, Callback onComplete) = 0;
    virtual void openDirectory(const std::string& initialDir, Callback onComplete) = 0;
    virtual void saveProjectFile(const std::string& initialDir, Callback onComplete) = 0;
    virtual void openProjectFile(const std::string& initialDir, Callback onComplete) = 0;
    virtual void saveExportWavFile(const std::string& initialDir, Callback onComplete) = 0;
    virtual bool isActive() const noexcept = 0;
};

class JuceFileDialogBackend final : public IFileDialogBackend
{
public:
    JuceFileDialogBackend() = default;
    ~JuceFileDialogBackend() override;

    void openAudioFile(const std::string& initialDir, Callback onComplete) override;
    void openDirectory(const std::string& initialDir, Callback onComplete) override;
    void saveProjectFile(const std::string& initialDir, Callback onComplete) override;
    void openProjectFile(const std::string& initialDir, Callback onComplete) override;
    void saveExportWavFile(const std::string& initialDir, Callback onComplete) override;
    bool isActive() const noexcept override { return activeChooser_ != nullptr; }

private:
    std::unique_ptr<juce::FileChooser> activeChooser_;
};

} // namespace leeos
