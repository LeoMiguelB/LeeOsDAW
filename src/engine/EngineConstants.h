#pragma once

#include <cstddef>
#include <cstdint>

#if defined(LEEOS_RADSAN_ENABLED) && defined(__has_cpp_attribute) && __has_cpp_attribute(clang::nonblocking)
#define LEEOS_NONBLOCKING [[clang::nonblocking]]
#else
#define LEEOS_NONBLOCKING
#endif

namespace leeos
{

inline constexpr int kMaxChannels = 32;
inline constexpr int kMaxSteps = 64;
inline constexpr int kDefaultPatternSteps = 16;
inline constexpr int kMaxVoicesPerChannel = 16;
inline constexpr int kNumMixerInserts = 16;
inline constexpr int kMasterNodeId = 0;
inline constexpr int kNumMixerNodes = 17;
inline constexpr int kMaxFxSlotsPerInsert = 8;
inline constexpr int kMaxUndoHistory = 128;
inline constexpr int kMaxPatterns = 64;
inline constexpr int kMaxPlaylistTracks = 16;
inline constexpr int kDefaultMaxBlockSize = 4096;
inline constexpr double kPpqn = 960.0;
inline constexpr double kTicksPerSixteenth = 240.0;
inline constexpr int64_t kTicksPerBar = 3840;
inline constexpr size_t kCommandQueueCapacity = 1024;
inline constexpr size_t kMidiQueueCapacity = 1024;
inline constexpr size_t kTrashQueueCapacity = 256;

} // namespace leeos
