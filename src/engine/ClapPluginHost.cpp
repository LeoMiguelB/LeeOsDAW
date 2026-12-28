#include "engine/ClapPluginHost.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace leeos
{

namespace
{

void* openDynamicLibrary(const std::string& path, std::string& outError)
{
#if defined(_WIN32)
    HMODULE mod = LoadLibraryA(path.c_str());
    if (mod == nullptr)
        outError = "LoadLibrary failed for: " + path;
    return static_cast<void*>(mod);
#else
    dlerror();
    void* handle = dlopen(path.c_str(), RTLD_LOCAL | RTLD_NOW);
    if (handle == nullptr)
    {
        const char* err = dlerror();
        outError = std::string("dlopen failed for ") + path + ": " + (err != nullptr ? err : "unknown error");
    }
    return handle;
#endif
}

void* resolveSymbol(void* handle, const char* symbolName)
{
    if (handle == nullptr)
        return nullptr;
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), symbolName));
#else
    return dlsym(handle, symbolName);
#endif
}

void closeDynamicLibrary(void* handle)
{
    if (handle == nullptr)
        return;
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle));
#else
    dlclose(handle);
#endif
}

int64_t getFileMtimeSeconds(const std::string& path)
{
    std::error_code ec;
    const auto ftime = std::filesystem::last_write_time(path, ec);
    if (ec)
        return 0;
    const auto sctp = std::chrono::time_point_cast<std::chrono::seconds>(
        ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    return static_cast<int64_t>(sctp.time_since_epoch().count());
}

bool descriptorHasInstrumentFeature(const clap_plugin_descriptor_t* desc) noexcept
{
    if (desc == nullptr || desc->features == nullptr)
        return false;

    for (const char* const* f = desc->features; *f != nullptr; ++f)
    {
        if (std::strcmp(*f, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0)
            return true;
    }
    return false;
}

// Host extension callbacks (shared static instances)
void CLAP_ABI hostParamsRescan(const clap_host_t* /*host*/, clap_param_rescan_flags /*flags*/) noexcept {}
void CLAP_ABI hostParamsClear(const clap_host_t* /*host*/, clap_id /*paramId*/, clap_param_clear_flags /*flags*/) noexcept {}
void CLAP_ABI hostParamsRequestFlush(const clap_host_t* /*host*/) noexcept {}

const clap_host_params_t kHostParamsExt = {
    &hostParamsRescan,
    &hostParamsClear,
    &hostParamsRequestFlush
};

void CLAP_ABI hostLatencyChanged(const clap_host_t* host) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        static_cast<ClapPluginNode*>(host->host_data)->onLatencyChanged();
}

const clap_host_latency_t kHostLatencyExt = {
    &hostLatencyChanged
};

void CLAP_ABI hostStateMarkDirty(const clap_host_t* /*host*/) noexcept {}

const clap_host_state_t kHostStateExt = {
    &hostStateMarkDirty
};

void CLAP_ABI hostGuiResizeHintsChanged(const clap_host_t* /*host*/) noexcept {}
bool CLAP_ABI hostGuiRequestResize(const clap_host_t* /*host*/, uint32_t /*width*/, uint32_t /*height*/) noexcept { return false; }
bool CLAP_ABI hostGuiRequestShow(const clap_host_t* /*host*/) noexcept { return false; }
bool CLAP_ABI hostGuiRequestHide(const clap_host_t* /*host*/) noexcept { return false; }
void CLAP_ABI hostGuiClosed(const clap_host_t* /*host*/, bool /*wasDestroyed*/) noexcept {}

const clap_host_gui_t kHostGuiExt = {
    &hostGuiResizeHintsChanged,
    &hostGuiRequestResize,
    &hostGuiRequestShow,
    &hostGuiRequestHide,
    &hostGuiClosed
};

bool CLAP_ABI hostIsMainThread(const clap_host_t* /*host*/) noexcept { return true; }
bool CLAP_ABI hostIsAudioThread(const clap_host_t* /*host*/) noexcept { return false; }

const clap_host_thread_check_t kHostThreadCheckExt = {
    &hostIsMainThread,
    &hostIsAudioThread
};

const void* CLAP_ABI hostGetExtension(const clap_host_t* /*host*/, const char* extensionId) noexcept
{
    if (extensionId == nullptr)
        return nullptr;
    if (std::strcmp(extensionId, CLAP_EXT_PARAMS) == 0)
        return &kHostParamsExt;
    if (std::strcmp(extensionId, CLAP_EXT_LATENCY) == 0)
        return &kHostLatencyExt;
    if (std::strcmp(extensionId, CLAP_EXT_STATE) == 0)
        return &kHostStateExt;
    if (std::strcmp(extensionId, CLAP_EXT_GUI) == 0)
        return &kHostGuiExt;
    if (std::strcmp(extensionId, CLAP_EXT_THREAD_CHECK) == 0)
        return &kHostThreadCheckExt;
    return nullptr;
}

void CLAP_ABI hostRequestRestart(const clap_host_t* /*host*/) noexcept {}
void CLAP_ABI hostRequestProcess(const clap_host_t* /*host*/) noexcept {}
void CLAP_ABI hostRequestCallback(const clap_host_t* /*host*/) noexcept {}

clap_host_t makeClapHost(void* hostData) noexcept
{
    clap_host_t host{};
    host.clap_version = CLAP_VERSION_INIT;
    host.host_data = hostData;
    host.name = "LeeOsDAW";
    host.vendor = "LeeOsDAW";
    host.url = "https://github.com/LeeOsDAW";
    host.version = "0.2.0";
    host.get_extension = &hostGetExtension;
    host.request_restart = &hostRequestRestart;
    host.request_process = &hostRequestProcess;
    host.request_callback = &hostRequestCallback;
    return host;
}

struct VectorOStream
{
    clap_ostream_t stream;
    std::vector<uint8_t>* bytes;
};

int64_t CLAP_ABI vectorWrite(const clap_ostream_t* stream, const void* buffer, uint64_t size) noexcept
{
    if (stream == nullptr || stream->ctx == nullptr || buffer == nullptr)
        return -1;
    auto* bytes = static_cast<std::vector<uint8_t>*>(stream->ctx);
    const auto* src = static_cast<const uint8_t*>(buffer);
    bytes->insert(bytes->end(), src, src + size);
    return static_cast<int64_t>(size);
}

struct VectorIStream
{
    clap_istream_t stream;
    const std::vector<uint8_t>* bytes;
    std::size_t pos;
};

int64_t CLAP_ABI vectorRead(const clap_istream_t* stream, void* buffer, uint64_t size) noexcept
{
    if (stream == nullptr || stream->ctx == nullptr || buffer == nullptr)
        return -1;
    auto* state = static_cast<VectorIStream*>(stream->ctx);
    const std::size_t remaining = state->bytes->size() - state->pos;
    const std::size_t toRead = static_cast<std::size_t>(std::min<uint64_t>(size, remaining));
    if (toRead > 0)
    {
        std::memcpy(buffer, state->bytes->data() + state->pos, toRead);
        state->pos += toRead;
    }
    return static_cast<int64_t>(toRead);
}

} // namespace

// ============================================================================
// ClapPluginNode
// ============================================================================

ClapPluginNode::ClapPluginNode(PluginDescriptor desc,
                               void* libraryHandle,
                               const clap_plugin_entry_t* entry,
                               const clap_plugin_t* plugin)
    : descriptor_(std::move(desc))
    , libraryHandle_(libraryHandle)
    , entry_(entry)
    , plugin_(plugin)
{
    inputEvents_.ctx = this;
    inputEvents_.size = &ClapPluginNode::inputEventsSize;
    inputEvents_.get = &ClapPluginNode::inputEventsGet;

    outputEvents_.ctx = this;
    outputEvents_.try_push = &ClapPluginNode::outputEventsTryPush;

    if (plugin_ != nullptr && plugin_->get_extension != nullptr)
    {
        extParams_ = static_cast<const clap_plugin_params_t*>(plugin_->get_extension(plugin_, CLAP_EXT_PARAMS));
        extLatency_ = static_cast<const clap_plugin_latency_t*>(plugin_->get_extension(plugin_, CLAP_EXT_LATENCY));
        extState_ = static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_, CLAP_EXT_STATE));
        extGui_ = static_cast<const clap_plugin_gui_t*>(plugin_->get_extension(plugin_, CLAP_EXT_GUI));
    }

    refreshParams();
    onLatencyChanged();
}

ClapPluginNode::~ClapPluginNode()
{
    if (plugin_ != nullptr)
    {
        if (isProcessing_ && plugin_->stop_processing != nullptr)
            plugin_->stop_processing(plugin_);
        if (isActivated_ && plugin_->deactivate != nullptr)
            plugin_->deactivate(plugin_);
        if (plugin_->destroy != nullptr)
            plugin_->destroy(plugin_);
        plugin_ = nullptr;
    }

    if (entry_ != nullptr && entry_->deinit != nullptr)
        entry_->deinit();
    entry_ = nullptr;

    closeDynamicLibrary(libraryHandle_);
    libraryHandle_ = nullptr;
}

const PluginDescriptor& ClapPluginNode::descriptor() const noexcept
{
    return descriptor_;
}

void ClapPluginNode::prepare(double sampleRate, int maxBlockSize)
{
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    maxBlockSize_ = std::max(1, maxBlockSize);

    scratchInL_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    scratchInR_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    scratchOutL_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    scratchOutR_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);

    if (plugin_ == nullptr)
        return;

    if (isProcessing_ && plugin_->stop_processing != nullptr)
    {
        plugin_->stop_processing(plugin_);
        isProcessing_ = false;
    }
    if (isActivated_ && plugin_->deactivate != nullptr)
    {
        plugin_->deactivate(plugin_);
        isActivated_ = false;
    }

    if (plugin_->activate != nullptr)
    {
        isActivated_ = plugin_->activate(plugin_,
                                         sampleRate_,
                                         1u,
                                         static_cast<uint32_t>(maxBlockSize_));
    }

    if (isActivated_ && plugin_->start_processing != nullptr)
        isProcessing_ = plugin_->start_processing(plugin_);

    onLatencyChanged();
    steadyTime_ = 0;
}

void ClapPluginNode::reset() noexcept
{
    if (plugin_ != nullptr && plugin_->reset != nullptr)
        plugin_->reset(plugin_);
    steadyTime_ = 0;
}

uint32_t CLAP_ABI ClapPluginNode::inputEventsSize(const clap_input_events_t* list) noexcept
{
    if (list == nullptr || list->ctx == nullptr)
        return 0;
    return static_cast<const ClapPluginNode*>(list->ctx)->eventCount_;
}

const clap_event_header_t* CLAP_ABI ClapPluginNode::inputEventsGet(const clap_input_events_t* list,
                                                                   uint32_t index) noexcept
{
    if (list == nullptr || list->ctx == nullptr)
        return nullptr;
    const auto* self = static_cast<const ClapPluginNode*>(list->ctx);
    if (index >= self->eventCount_)
        return nullptr;
    return &self->eventStorage_[index].header;
}

bool CLAP_ABI ClapPluginNode::outputEventsTryPush(const clap_output_events_t* /*list*/,
                                                  const clap_event_header_t* /*event*/) noexcept
{
    return true;
}

void ClapPluginNode::processBlock(float* left,
                                  float* right,
                                  int numSamples,
                                  const PluginEventSlice& events) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    if (bypassed_.load(std::memory_order_relaxed) || plugin_ == nullptr || !isActivated_)
    {
        if (descriptor_.isInstrument)
        {
            std::fill(left, left + numSamples, 0.0f);
            std::fill(right, right + numSamples, 0.0f);
        }
        return;
    }

    const int n = std::min(numSamples, maxBlockSize_);

    // Build pre-allocated CLAP input event list (zero heap allocations)
    eventCount_ = 0;
    if (events.events != nullptr)
    {
        for (int i = 0; i < events.count && eventCount_ < kMaxEventsPerBlock; ++i)
        {
            const auto& ev = events.events[i];
            const uint32_t time = static_cast<uint32_t>(std::clamp(ev.sampleOffset, 0, n - 1));
            auto& slot = eventStorage_[eventCount_];

            switch (ev.kind)
            {
                case PluginEventKind::NoteOn:
                {
                    slot.note = {};
                    slot.note.header.size = sizeof(clap_event_note_t);
                    slot.note.header.time = time;
                    slot.note.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.note.header.type = CLAP_EVENT_NOTE_ON;
                    slot.note.header.flags = 0;
                    slot.note.note_id = -1;
                    slot.note.port_index = 0;
                    slot.note.channel = 0;
                    slot.note.key = static_cast<int16_t>(std::clamp(ev.midiNote, 0, 127));
                    slot.note.velocity = static_cast<double>(std::clamp(ev.velocity, 0.0f, 1.0f));
                    ++eventCount_;
                    break;
                }
                case PluginEventKind::NoteOff:
                {
                    slot.note = {};
                    slot.note.header.size = sizeof(clap_event_note_t);
                    slot.note.header.time = time;
                    slot.note.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.note.header.type = CLAP_EVENT_NOTE_OFF;
                    slot.note.header.flags = 0;
                    slot.note.note_id = -1;
                    slot.note.port_index = 0;
                    slot.note.channel = 0;
                    slot.note.key = static_cast<int16_t>(std::clamp(ev.midiNote, 0, 127));
                    slot.note.velocity = 0.0;
                    ++eventCount_;
                    break;
                }
                case PluginEventKind::PitchSlide:
                {
                    slot.expression = {};
                    slot.expression.header.size = sizeof(clap_event_note_expression_t);
                    slot.expression.header.time = time;
                    slot.expression.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.expression.header.type = CLAP_EVENT_NOTE_EXPRESSION;
                    slot.expression.header.flags = 0;
                    slot.expression.expression_id = CLAP_NOTE_EXPRESSION_TUNING;
                    slot.expression.note_id = -1;
                    slot.expression.port_index = 0;
                    slot.expression.channel = 0;
                    slot.expression.key = -1;
                    slot.expression.value = static_cast<double>(ev.midiNote - 60);
                    ++eventCount_;
                    break;
                }
                case PluginEventKind::ParamChange:
                {
                    setParamNormalized(ev.paramId, ev.paramValue);
                    slot.param = {};
                    slot.param.header.size = sizeof(clap_event_param_value_t);
                    slot.param.header.time = time;
                    slot.param.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.param.header.type = CLAP_EVENT_PARAM_VALUE;
                    slot.param.header.flags = 0;
                    slot.param.param_id = ev.paramId;
                    slot.param.cookie = nullptr;
                    slot.param.note_id = -1;
                    slot.param.port_index = -1;
                    slot.param.channel = -1;
                    slot.param.key = -1;
                    slot.param.value = normalizedToPlain(ev.paramId, ev.paramValue);
                    ++eventCount_;
                    break;
                }
            }
        }
    }

    if (descriptor_.isInstrument)
    {
        std::fill(scratchInL_.begin(), scratchInL_.begin() + n, 0.0f);
        std::fill(scratchInR_.begin(), scratchInR_.begin() + n, 0.0f);
    }
    else
    {
        std::memcpy(scratchInL_.data(), left, static_cast<std::size_t>(n) * sizeof(float));
        std::memcpy(scratchInR_.data(), right, static_cast<std::size_t>(n) * sizeof(float));
    }

    std::fill(scratchOutL_.begin(), scratchOutL_.begin() + n, 0.0f);
    std::fill(scratchOutR_.begin(), scratchOutR_.begin() + n, 0.0f);

    float* inPtrs[2] = {scratchInL_.data(), scratchInR_.data()};
    float* outPtrs[2] = {scratchOutL_.data(), scratchOutR_.data()};

    clap_audio_buffer_t inBuf{};
    inBuf.data32 = inPtrs;
    inBuf.data64 = nullptr;
    inBuf.channel_count = 2;
    inBuf.latency = 0;
    inBuf.constant_mask = 0;

    clap_audio_buffer_t outBuf{};
    outBuf.data32 = outPtrs;
    outBuf.data64 = nullptr;
    outBuf.channel_count = 2;
    outBuf.latency = 0;
    outBuf.constant_mask = 0;

    clap_process_t process{};
    process.steady_time = steadyTime_;
    process.frames_count = static_cast<uint32_t>(n);
    process.transport = nullptr;
    process.audio_inputs = descriptor_.isInstrument ? nullptr : &inBuf;
    process.audio_inputs_count = descriptor_.isInstrument ? 0u : 1u;
    process.audio_outputs = &outBuf;
    process.audio_outputs_count = 1u;
    process.in_events = &inputEvents_;
    process.out_events = &outputEvents_;

    if (plugin_->process != nullptr)
        plugin_->process(plugin_, &process);

    steadyTime_ += n;

    std::memcpy(left, scratchOutL_.data(), static_cast<std::size_t>(n) * sizeof(float));
    std::memcpy(right, scratchOutR_.data(), static_cast<std::size_t>(n) * sizeof(float));
}

int ClapPluginNode::ownLatencySamples() const noexcept
{
    if (bypassed_.load(std::memory_order_relaxed))
        return 0;
    return latencySamples_.load(std::memory_order_relaxed);
}

bool ClapPluginNode::isBypassed() const noexcept
{
    return bypassed_.load(std::memory_order_relaxed);
}

void ClapPluginNode::setBypassed(bool bypassed) noexcept
{
    bypassed_.store(bypassed, std::memory_order_relaxed);
}

void ClapPluginNode::onLatencyChanged() noexcept
{
    if (plugin_ != nullptr && extLatency_ != nullptr && extLatency_->get != nullptr)
    {
        latencySamples_.store(static_cast<int>(extLatency_->get(plugin_)), std::memory_order_relaxed);
    }
}

void ClapPluginNode::refreshParams()
{
    params_.clear();
    paramValues_.clear();

    if (plugin_ == nullptr || extParams_ == nullptr || extParams_->count == nullptr || extParams_->get_info == nullptr)
        return;

    const uint32_t count = extParams_->count(plugin_);
    params_.reserve(count);
    paramValues_.reserve(count);

    for (uint32_t i = 0; i < count; ++i)
    {
        clap_param_info_t info{};
        if (!extParams_->get_info(plugin_, i, &info))
            continue;

        ParamMeta meta;
        meta.id = info.id;
        meta.name = info.name;
        meta.minValue = info.min_value;
        meta.maxValue = info.max_value;
        meta.defaultValue = info.default_value;
        params_.push_back(meta);

        double val = info.default_value;
        if (extParams_->get_value != nullptr)
            extParams_->get_value(plugin_, info.id, &val);
        paramValues_.push_back(plainToNormalized(info.id, val));
    }
}

double ClapPluginNode::normalizedToPlain(uint32_t paramId, float normalized) const noexcept
{
    const float n = std::clamp(normalized, 0.0f, 1.0f);
    for (const auto& meta : params_)
    {
        if (meta.id == paramId)
            return meta.minValue + static_cast<double>(n) * (meta.maxValue - meta.minValue);
    }
    return static_cast<double>(n);
}

float ClapPluginNode::plainToNormalized(uint32_t paramId, double plain) const noexcept
{
    for (const auto& meta : params_)
    {
        if (meta.id == paramId)
        {
            const double span = meta.maxValue - meta.minValue;
            if (span <= 0.0)
                return 0.0f;
            return std::clamp(static_cast<float>((plain - meta.minValue) / span), 0.0f, 1.0f);
        }
    }
    return std::clamp(static_cast<float>(plain), 0.0f, 1.0f);
}

int ClapPluginNode::paramCount() const noexcept
{
    return static_cast<int>(params_.size());
}

PluginParamInfo ClapPluginNode::paramInfo(int index) const
{
    PluginParamInfo out;
    if (index < 0 || index >= static_cast<int>(params_.size()))
        return out;

    const auto idx = static_cast<std::size_t>(index);
    const auto& meta = params_[idx];
    out.id = meta.id;
    out.name = meta.name;
    out.defaultNormalized = plainToNormalized(meta.id, meta.defaultValue);
    out.currentNormalized = paramValues_[idx];

    if (plugin_ != nullptr && extParams_ != nullptr && extParams_->value_to_text != nullptr)
    {
        char textBuf[128] = {};
        const double plain = normalizedToPlain(meta.id, out.currentNormalized);
        if (extParams_->value_to_text(plugin_, meta.id, plain, textBuf, sizeof(textBuf)))
            out.formattedValue = textBuf;
    }

    if (out.formattedValue.empty())
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(out.currentNormalized));
        out.formattedValue = buf;
    }
    return out;
}

void ClapPluginNode::setParamNormalized(uint32_t paramId, float normalizedValue) noexcept
{
    const float clamped = std::clamp(normalizedValue, 0.0f, 1.0f);
    for (std::size_t i = 0; i < params_.size(); ++i)
    {
        if (params_[i].id == paramId)
        {
            paramValues_[i] = clamped;
            break;
        }
    }
}

float ClapPluginNode::getParamNormalized(uint32_t paramId) const noexcept
{
    for (std::size_t i = 0; i < params_.size(); ++i)
    {
        if (params_[i].id == paramId)
            return paramValues_[i];
    }
    return 0.0f;
}

std::vector<uint8_t> ClapPluginNode::saveStateBytes() const
{
    std::vector<uint8_t> bytes;
    if (plugin_ == nullptr || extState_ == nullptr || extState_->save == nullptr)
        return bytes;

    VectorOStream os{};
    os.bytes = &bytes;
    os.stream.ctx = &bytes;
    os.stream.write = &vectorWrite;

    if (!extState_->save(plugin_, &os.stream))
        bytes.clear();
    return bytes;
}

bool ClapPluginNode::loadStateBytes(const std::vector<uint8_t>& bytes)
{
    if (plugin_ == nullptr || extState_ == nullptr || extState_->load == nullptr || bytes.empty())
        return false;

    VectorIStream is{};
    is.bytes = &bytes;
    is.pos = 0;
    is.stream.ctx = &is;
    is.stream.read = &vectorRead;

    const bool ok = extState_->load(plugin_, &is.stream);
    if (ok)
        refreshParams();
    return ok;
}

bool ClapPluginNode::hasEditor() const noexcept
{
    return plugin_ != nullptr && extGui_ != nullptr;
}

// ============================================================================
// ClapPluginHost
// ============================================================================

std::vector<PluginDescriptor> ClapPluginHost::probeBinary(const std::string& path,
                                                          std::string& outError)
{
    std::vector<PluginDescriptor> results;
    outError.clear();

    if (path.empty() || !std::filesystem::exists(path))
    {
        outError = "CLAP plugin file not found: " + path;
        return results;
    }

    void* handle = openDynamicLibrary(path, outError);
    if (handle == nullptr)
        return results;

    const auto* entry = static_cast<const clap_plugin_entry_t*>(resolveSymbol(handle, "clap_entry"));
    if (entry == nullptr)
    {
        outError = "Missing clap_entry symbol in: " + path;
        closeDynamicLibrary(handle);
        return results;
    }

    if (!clap_version_is_compatible(entry->clap_version))
    {
        outError = "Incompatible CLAP version in: " + path;
        closeDynamicLibrary(handle);
        return results;
    }

    if (entry->init == nullptr || !entry->init(path.c_str()))
    {
        outError = "clap_entry->init() failed for: " + path;
        closeDynamicLibrary(handle);
        return results;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*>(
        entry->get_factory != nullptr ? entry->get_factory(CLAP_PLUGIN_FACTORY_ID) : nullptr);

    if (factory == nullptr || factory->get_plugin_count == nullptr || factory->get_plugin_descriptor == nullptr)
    {
        outError = "CLAP binary has no plugin factory: " + path;
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return results;
    }

    const int64_t mtime = getFileMtimeSeconds(path);
    const uint32_t count = factory->get_plugin_count(factory);

    for (uint32_t i = 0; i < count; ++i)
    {
        const clap_plugin_descriptor_t* d = factory->get_plugin_descriptor(factory, i);
        if (d == nullptr || d->id == nullptr || d->name == nullptr)
            continue;

        PluginDescriptor desc;
        desc.id = d->id;
        desc.name = d->name;
        desc.vendor = (d->vendor != nullptr) ? d->vendor : "";
        desc.path = path;
        desc.format = PluginFormat::Clap;
        desc.isInstrument = descriptorHasInstrumentFeature(d);
        desc.numInputs = desc.isInstrument ? 0 : 2;
        desc.numOutputs = 2;
        desc.fileMtime = mtime;
        results.push_back(std::move(desc));
    }

    if (entry->deinit != nullptr)
        entry->deinit();
    closeDynamicLibrary(handle);

    if (results.empty())
        outError = "CLAP binary contained zero valid plugin descriptors: " + path;

    return results;
}

PluginLoadResult ClapPluginHost::loadPlugin(const PluginDescriptor& desc,
                                            double sampleRate,
                                            int maxBlockSize)
{
    PluginLoadResult result;

    if (desc.path.empty() || !std::filesystem::exists(desc.path))
    {
        result.error = "CLAP plugin file not found: " + desc.path;
        return result;
    }

    void* handle = openDynamicLibrary(desc.path, result.error);
    if (handle == nullptr)
        return result;

    const auto* entry = static_cast<const clap_plugin_entry_t*>(resolveSymbol(handle, "clap_entry"));
    if (entry == nullptr || !clap_version_is_compatible(entry->clap_version))
    {
        result.error = "Invalid or incompatible CLAP entry in: " + desc.path;
        closeDynamicLibrary(handle);
        return result;
    }

    if (entry->init == nullptr || !entry->init(desc.path.c_str()))
    {
        result.error = "clap_entry->init() failed for: " + desc.path;
        closeDynamicLibrary(handle);
        return result;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*>(
        entry->get_factory != nullptr ? entry->get_factory(CLAP_PLUGIN_FACTORY_ID) : nullptr);

    if (factory == nullptr || factory->create_plugin == nullptr)
    {
        result.error = "CLAP plugin factory missing create_plugin in: " + desc.path;
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return result;
    }

    // Create a stable heap-allocated host struct for the plugin instance
    static clap_host_t defaultHost = makeClapHost(nullptr);
    const clap_plugin_t* plugin = factory->create_plugin(factory, &defaultHost, desc.id.c_str());
    if (plugin == nullptr)
    {
        result.error = "CLAP factory failed to create plugin id '" + desc.id + "' from: " + desc.path;
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return result;
    }

    if (plugin->init == nullptr || !plugin->init(plugin))
    {
        result.error = "CLAP plugin->init() failed for: " + desc.id;
        if (plugin->destroy != nullptr)
            plugin->destroy(plugin);
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return result;
    }

    auto node = std::make_shared<ClapPluginNode>(desc, handle, entry, plugin);
    node->prepare(sampleRate, maxBlockSize);
    result.plugin = std::move(node);
    return result;
}

} // namespace leeos
