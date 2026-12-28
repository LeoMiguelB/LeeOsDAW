#include "engine/ClapPluginHost.h"
#include "engine/JucePluginHost.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{

std::string toLowerCopy(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

leeos::PluginFormat detectFormat(const std::string& path, const std::string& explicitFmt)
{
    const std::string f = toLowerCopy(explicitFmt);
    if (f == "clap") return leeos::PluginFormat::Clap;
    if (f == "vst3") return leeos::PluginFormat::Vst3;
    if (f == "lv2")  return leeos::PluginFormat::Lv2;

    const std::string ext = toLowerCopy(std::filesystem::path(path).extension().string());
    if (ext == ".clap") return leeos::PluginFormat::Clap;
    if (ext == ".vst3") return leeos::PluginFormat::Vst3;
    if (ext == ".lv2")  return leeos::PluginFormat::Lv2;
    return leeos::PluginFormat::Clap;
}

} // namespace

int main(int argc, char** argv)
{
    std::string probePath;
    std::string formatArg;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--self-test-crash")
        {
            std::abort();
        }
        if (arg == "--version")
        {
            std::cout << "{\"scanner\":\"leeos_plugin_scanner\",\"version\":\"0.2.0\"}\n";
            return 0;
        }
        if (arg == "--probe" && i + 1 < argc)
        {
            probePath = argv[++i];
        }
        else if (arg == "--format" && i + 1 < argc)
        {
            formatArg = argv[++i];
        }
    }

    auto* root = new juce::DynamicObject();
    if (probePath.empty())
    {
        root->setProperty("ok", false);
        root->setProperty("error", "No --probe path provided");
        std::cout << juce::JSON::toString(juce::var(root), true).toStdString() << "\n";
        return 1;
    }

    const leeos::PluginFormat fmt = detectFormat(probePath, formatArg);
    std::string err;
    std::vector<leeos::PluginDescriptor> plugins;

    if (fmt == leeos::PluginFormat::Clap)
        plugins = leeos::ClapPluginHost::probeBinary(probePath, err);
    else
        plugins = leeos::JucePluginHost::probeBinary(probePath, fmt, err);

    if (!err.empty() || plugins.empty())
    {
        root->setProperty("ok", false);
        root->setProperty("error", juce::String(err.empty() ? "No plugins found" : err));
        std::cout << juce::JSON::toString(juce::var(root), true).toStdString() << "\n";
        return 1;
    }

    juce::Array<juce::var> arr;
    for (const auto& p : plugins)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("id", juce::String(p.id));
        obj->setProperty("name", juce::String(p.name));
        obj->setProperty("vendor", juce::String(p.vendor));
        obj->setProperty("path", juce::String(p.path));
        obj->setProperty("format", juce::String(leeos::pluginFormatName(p.format)));
        obj->setProperty("isInstrument", p.isInstrument);
        obj->setProperty("numInputs", p.numInputs);
        obj->setProperty("numOutputs", p.numOutputs);
        obj->setProperty("fileMtime", static_cast<juce::int64>(p.fileMtime));
        arr.add(juce::var(obj));
    }

    root->setProperty("ok", true);
    root->setProperty("plugins", arr);
    std::cout << juce::JSON::toString(juce::var(root), true).toStdString() << "\n";
    return 0;
}
