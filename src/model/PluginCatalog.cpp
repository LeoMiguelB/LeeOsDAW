#include "model/PluginCatalog.h"
#include "engine/ClapPluginHost.h"
#include "engine/JucePluginHost.h"
#include "engine/Logger.h"
#include "engine/TestPluginNode.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <unordered_set>

namespace leeos
{
namespace
{

std::string toLowerStr(std::string_view sv)
{
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::optional<PluginFormat> formatFromPath(const std::filesystem::path& p)
{
    const std::string ext = toLowerStr(p.extension().string());
    if (ext == ".clap") return PluginFormat::Clap;
    if (ext == ".vst3") return PluginFormat::Vst3;
    if (ext == ".lv2")  return PluginFormat::Lv2;
    return std::nullopt;
}

int64_t getFileMtime(const std::filesystem::path& p)
{
    std::error_code ec;
    const auto ft = std::filesystem::last_write_time(p, ec);
    return ec ? 0 : static_cast<int64_t>(ft.time_since_epoch().count());
}

PluginDescriptor parseDescriptorVar(const juce::var& v)
{
    PluginDescriptor d;
    if (auto* obj = v.getDynamicObject())
    {
        d.id = obj->getProperty("id").toString().toStdString();
        d.name = obj->getProperty("name").toString().toStdString();
        d.vendor = obj->getProperty("vendor").toString().toStdString();
        d.path = obj->getProperty("path").toString().toStdString();
        const std::string fmtStr = toLowerStr(obj->getProperty("format").toString().toStdString());
        if (fmtStr == "clap") d.format = PluginFormat::Clap;
        else if (fmtStr == "vst3") d.format = PluginFormat::Vst3;
        else if (fmtStr == "lv2") d.format = PluginFormat::Lv2;
        else d.format = PluginFormat::Test;
        d.isInstrument = static_cast<bool>(obj->getProperty("isInstrument"));
        d.numInputs = static_cast<int>(obj->getProperty("numInputs"));
        d.numOutputs = static_cast<int>(obj->getProperty("numOutputs"));
        d.fileMtime = static_cast<int64_t>(static_cast<juce::int64>(obj->getProperty("fileMtime")));
    }
    return d;
}

juce::var serializeDescriptorVar(const PluginDescriptor& d)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("id", juce::String(d.id));
    obj->setProperty("name", juce::String(d.name));
    obj->setProperty("vendor", juce::String(d.vendor));
    obj->setProperty("path", juce::String(d.path));
    obj->setProperty("format", juce::String(pluginFormatName(d.format)));
    obj->setProperty("isInstrument", d.isInstrument);
    obj->setProperty("numInputs", d.numInputs);
    obj->setProperty("numOutputs", d.numOutputs);
    obj->setProperty("fileMtime", static_cast<juce::int64>(d.fileMtime));
    return juce::var(obj);
}

} // namespace

SubprocessPluginScanner::SubprocessPluginScanner(std::string scannerExecutablePath)
    : scannerExecutablePath_(std::move(scannerExecutablePath))
{
    if (scannerExecutablePath_.empty())
    {
#if defined(LEEOS_SCANNER_EXECUTABLE)
        scannerExecutablePath_ = LEEOS_SCANNER_EXECUTABLE;
#else
        scannerExecutablePath_ = "leeos_plugin_scanner";
#endif
    }
}

ScanProbeResult SubprocessPluginScanner::probe(const std::string& pluginPath,
                                               PluginFormat format,
                                               int timeoutMs)
{
    ScanProbeResult result;
    if (scannerExecutablePath_.empty() || !std::filesystem::exists(scannerExecutablePath_))
    {
        result.error = "Scanner executable not found: " + scannerExecutablePath_;
        return result;
    }

    juce::StringArray args;
    args.add(juce::String(scannerExecutablePath_));
    if (pluginPath == "__self_test_crash__")
    {
        args.add("--self-test-crash");
    }
    else
    {
        args.add("--probe");
        args.add(juce::String(pluginPath));
        args.add("--format");
        args.add(juce::String(toLowerStr(pluginFormatName(format))));
    }

    juce::ChildProcess child;
    if (!child.start(args))
    {
        result.error = "Failed to spawn plugin scanner subprocess.";
        return result;
    }

    const bool finished = child.waitForProcessToFinish(timeoutMs);
    if (!finished)
    {
        child.kill();
        result.crashed = true;
        result.error = "Plugin scanner timed out for: " + pluginPath;
        return result;
    }

    const juce::String output = child.readAllProcessOutput();
    const uint32_t exitCode = child.getExitCode();

    const juce::var parsed = juce::JSON::parse(output);
    auto* obj = parsed.getDynamicObject();
    if (exitCode != 0 && obj == nullptr)
    {
        result.crashed = true;
        result.error = "Plugin scanner crashed (exit code " + std::to_string(exitCode) + ") for: " + pluginPath;
        return result;
    }

    if (obj == nullptr)
    {
        result.crashed = true;
        result.error = "Invalid JSON output from plugin scanner for: " + pluginPath;
        return result;
    }

    if (!static_cast<bool>(obj->getProperty("ok")))
    {
        result.error = obj->getProperty("error").toString().toStdString();
        return result;
    }

    if (const auto* arr = obj->getProperty("plugins").getArray())
    {
        for (const auto& item : *arr)
            result.plugins.push_back(parseDescriptorVar(item));
    }
    result.ok = !result.plugins.empty();
    return result;
}

void MockPluginScanner::setProbeResult(std::string path, ScanProbeResult result)
{
    scripted_[std::move(path)] = std::move(result);
}

ScanProbeResult MockPluginScanner::probe(const std::string& pluginPath,
                                         PluginFormat /*format*/,
                                         int /*timeoutMs*/)
{
    ++probeCalls_;
    if (const auto it = scripted_.find(pluginPath); it != scripted_.end())
        return it->second;

    ScanProbeResult miss;
    miss.error = "Mock scanner has no entry for: " + pluginPath;
    return miss;
}

PluginCatalog::PluginCatalog(std::filesystem::path cachePath,
                             std::filesystem::path blacklistPath,
                             std::unique_ptr<IPluginScannerProcess> scanner)
    : cachePath_(std::move(cachePath))
    , blacklistPath_(std::move(blacklistPath))
    , scanner_(scanner ? std::move(scanner) : std::make_unique<SubprocessPluginScanner>())
{
    loadCacheFromDisk();
}

void PluginCatalog::registerBuiltIn(PluginDescriptor desc, int testLatencySamples)
{
    testLatencies_[desc.id] = testLatencySamples;
    auto it = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginDescriptor& existing) {
        return existing.id == desc.id;
    });
    if (it != plugins_.end())
        *it = std::move(desc);
    else
        plugins_.push_back(std::move(desc));
}

bool PluginCatalog::isBlacklisted(const std::string& path) const
{
    return blacklist_.find(path) != blacklist_.end();
}

void PluginCatalog::clearBlacklist()
{
    blacklist_.clear();
    saveCacheToDisk();
}

bool PluginCatalog::removeFromBlacklist(const std::string& path)
{
    const auto erased = blacklist_.erase(path);
    if (erased > 0)
        saveCacheToDisk();
    return erased > 0;
}

ScanProbeResult PluginCatalog::probeSingle(const std::string& path, PluginFormat format)
{
    if (isBlacklisted(path))
    {
        ScanProbeResult res;
        res.error = "Plugin is blacklisted: " + path;
        return res;
    }

    const int64_t mtime = getFileMtime(path);
    if (mtime != 0)
    {
        std::vector<PluginDescriptor> cached;
        for (const auto& p : plugins_)
        {
            if (p.path == path && p.fileMtime == mtime)
                cached.push_back(p);
        }
        if (!cached.empty())
        {
            ScanProbeResult res;
            res.ok = true;
            res.plugins = std::move(cached);
            return res;
        }
    }

    ScanProbeResult res = scanner_->probe(path, format);
    if (res.crashed)
    {
        Logger::instance().logError("plugin", "Quarantined crashed plugin '" + path + "': " + res.error);
        blacklist_.insert(path);
        saveCacheToDisk();
        return res;
    }

    if (res.ok)
    {
        plugins_.erase(
            std::remove_if(plugins_.begin(), plugins_.end(), [&](const PluginDescriptor& existing) {
                return existing.path == path;
            }),
            plugins_.end());
        for (auto& d : res.plugins)
        {
            if (d.fileMtime == 0)
                d.fileMtime = mtime;
            plugins_.push_back(d);
        }
        saveCacheToDisk();
    }

    return res;
}

int PluginCatalog::scanDirectory(const std::filesystem::path& dir)
{
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec))
        return 0;

    Logger::instance().logInfo("plugin", "Scanning directory: " + dir.string());
    int addedOrKept = 0;

    std::unordered_set<std::string> visitedDirs;
    const auto canonRoot = std::filesystem::canonical(dir, ec);
    if (!ec)
        visitedDirs.insert(canonRoot.string());
    ec.clear();

    const auto opts = std::filesystem::directory_options::skip_permission_denied
                    | std::filesystem::directory_options::follow_directory_symlink;
    std::filesystem::recursive_directory_iterator it(dir, opts, ec);
    const std::filesystem::recursive_directory_iterator end;
    if (ec)
        return 0;

    for (; it != end; it.increment(ec))
    {
        if (ec)
        {
            ec.clear();
            continue;
        }

        const auto& entryPath = it->path();
        const std::string filename = entryPath.filename().string();
        if (!filename.empty() && filename.front() == '.')
        {
            std::error_code dirEc;
            if (it->is_directory(dirEc) && !dirEc)
                it.disable_recursion_pending();
            continue;
        }

        const auto fmtOpt = formatFromPath(entryPath);
        if (fmtOpt.has_value())
        {
            std::error_code dirEc;
            if (it->is_directory(dirEc) && !dirEc)
                it.disable_recursion_pending();

            const std::string pathStr = entryPath.string();
            if (!isBlacklisted(pathStr))
            {
                const auto res = probeSingle(pathStr, *fmtOpt);
                if (res.ok)
                    addedOrKept += static_cast<int>(res.plugins.size());
            }
            continue;
        }

        std::error_code dirEc;
        if (it->is_directory(dirEc) && !dirEc)
        {
            const auto canonEntry = std::filesystem::canonical(entryPath, dirEc);
            if (dirEc || !visitedDirs.insert(canonEntry.string()).second)
                it.disable_recursion_pending();
        }
    }

    Logger::instance().logInfo("plugin", "Finished scanning " + dir.string() + ": " + std::to_string(addedOrKept) + " plugins");
    return addedOrKept;
}

std::optional<PluginDescriptor> PluginCatalog::findByQuery(
    std::string_view query,
    std::optional<bool> requireInstrument) const
{
    const std::string needle = toLowerStr(query);
    if (needle.empty())
        return std::nullopt;

    // Exact id or name match first
    for (const auto& p : plugins_)
    {
        if (requireInstrument.has_value() && p.isInstrument != *requireInstrument)
            continue;
        if (toLowerStr(p.id) == needle || toLowerStr(p.name) == needle)
            return p;
    }

    // Substring match fallback
    for (const auto& p : plugins_)
    {
        if (requireInstrument.has_value() && p.isInstrument != *requireInstrument)
            continue;
        if (toLowerStr(p.name).find(needle) != std::string::npos ||
            toLowerStr(p.id).find(needle) != std::string::npos)
            return p;
    }

    return std::nullopt;
}

PluginLoadResult PluginCatalog::instantiateInProcess(const PluginDescriptor& desc,
                                                     double sampleRate,
                                                     int maxBlockSize) const
{
    if (desc.format == PluginFormat::Test)
    {
        int lat = 0;
        if (const auto it = testLatencies_.find(desc.id); it != testLatencies_.end())
            lat = it->second;

        auto node = std::make_shared<TestPluginNode>(
            desc.isInstrument ? TestPluginMode::Synth : TestPluginMode::Effect,
            desc.name,
            lat);
        node->prepare(sampleRate, maxBlockSize);
        PluginLoadResult res;
        res.plugin = std::move(node);
        return res;
    }

    if (desc.format == PluginFormat::Clap)
    {
        auto res = ClapPluginHost::loadPlugin(desc, sampleRate, maxBlockSize);
        if (!res.ok())
            Logger::instance().logError("plugin", "Failed to load CLAP plugin '" + desc.name + "' (" + desc.path + "): " + res.error);
        return res;
    }

    auto res = JucePluginHost::loadPlugin(desc, sampleRate, maxBlockSize);
    if (!res.ok())
        Logger::instance().logError("plugin", "Failed to load plugin '" + desc.name + "' (" + desc.path + "): " + res.error);
    return res;
}

PluginLoadResult PluginCatalog::instantiate(const PluginDescriptor& desc,
                                            double sampleRate,
                                            int maxBlockSize) const
{
    if (sandboxManager_ != nullptr)
        return sandboxManager_->loadPlugin(desc, sampleRate, maxBlockSize);
    return instantiateInProcess(desc, sampleRate, maxBlockSize);
}

bool PluginCatalog::loadCacheFromDisk()
{
    bool loadedAny = false;

    if (!cachePath_.empty() && std::filesystem::exists(cachePath_))
    {
        std::ifstream ifs(cachePath_);
        const std::string content((std::istreambuf_iterator<char>(ifs)),
                                  std::istreambuf_iterator<char>());
        const juce::var parsed = juce::JSON::parse(juce::String(content));
        if (auto* obj = parsed.getDynamicObject())
        {
            if (const auto* arr = obj->getProperty("plugins").getArray())
            {
                for (const auto& item : *arr)
                    plugins_.push_back(parseDescriptorVar(item));
                loadedAny = true;
            }
        }
    }

    if (!blacklistPath_.empty() && std::filesystem::exists(blacklistPath_))
    {
        std::ifstream ifs(blacklistPath_);
        const std::string content((std::istreambuf_iterator<char>(ifs)),
                                  std::istreambuf_iterator<char>());
        const juce::var parsed = juce::JSON::parse(juce::String(content));
        if (auto* obj = parsed.getDynamicObject())
        {
            if (const auto* arr = obj->getProperty("blacklist").getArray())
            {
                for (const auto& item : *arr)
                    blacklist_.insert(item.toString().toStdString());
                loadedAny = true;
            }
        }
    }

    return loadedAny;
}

bool PluginCatalog::saveCacheToDisk() const
{
    bool ok = true;

    if (!cachePath_.empty())
    {
        if (cachePath_.has_parent_path())
        {
            std::error_code ec;
            std::filesystem::create_directories(cachePath_.parent_path(), ec);
        }
        auto* root = new juce::DynamicObject();
        juce::Array<juce::var> arr;
        for (const auto& p : plugins_)
        {
            if (p.format != PluginFormat::Test)
                arr.add(serializeDescriptorVar(p));
        }
        root->setProperty("plugins", arr);
        std::ofstream ofs(cachePath_, std::ios::trunc);
        ofs << juce::JSON::toString(juce::var(root), false).toStdString();
        ok = ok && ofs.good();
    }

    if (!blacklistPath_.empty())
    {
        if (blacklistPath_.has_parent_path())
        {
            std::error_code ec;
            std::filesystem::create_directories(blacklistPath_.parent_path(), ec);
        }
        auto* root = new juce::DynamicObject();
        juce::Array<juce::var> arr;
        for (const auto& p : blacklist_)
            arr.add(juce::String(p));
        root->setProperty("blacklist", arr);
        std::ofstream ofs(blacklistPath_, std::ios::trunc);
        ofs << juce::JSON::toString(juce::var(root), false).toStdString();
        ok = ok && ofs.good();
    }

    return ok;
}

std::vector<std::filesystem::path> PluginCatalog::defaultLinuxSearchPaths()
{
    std::vector<std::filesystem::path> paths{
        "/usr/lib/clap",
        "/usr/local/lib/clap",
        "/usr/lib/vst3",
        "/usr/local/lib/vst3",
        "/usr/lib/lv2",
        "/usr/local/lib/lv2"
    };

    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0')
    {
        const std::filesystem::path h(home);
        paths.push_back(h / ".clap");
        paths.push_back(h / ".vst3");
        paths.push_back(h / ".lv2");
    }
    return paths;
}

} // namespace leeos
