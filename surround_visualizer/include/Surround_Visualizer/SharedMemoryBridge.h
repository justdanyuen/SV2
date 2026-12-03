#pragma once

#include <array>
#include <atomic>
#include <cstring>

namespace surround_vis {

inline constexpr int kFftBinCount  = 1024;
inline constexpr int kGroupCount   = 6;   // Soprano, Mezzo, Alto, Tenor, Baritone, Bass

// Bump whenever the shared layout changes, so older files get reset.
// 0x535654 = v2 (fixed 5.1 slots), 0x535655 = v3 (per-slot channel layout).
inline constexpr uint32_t kSharedMagic   = 0x535655;
inline constexpr uint32_t kSharedVersion = 3;

// Everything one instance publishes for its voice group.
struct SlotData {
  int           colorId{-1};
  bool          enabled{false};
  ChannelLayout layout;
  float         rms[kMaxChannels]{};
  float         fft[kFftBinCount]{};
};

struct alignas(64) GroupSlot {
  std::atomic<uint32_t> seqLock{0};
  int32_t  colorGroupId{-1};
  int32_t  enabled{0};
  uint32_t lastWriteMs{0};  // juce::Time::getMillisecondCounter() at last write
  ChannelLayout layout;     // which speaker each rms entry belongs to
  float    channelRms[kMaxChannels]{};
  float    fftMagnitude[kFftBinCount]{};
};

struct SharedMemoryLayout {
  uint32_t magic{kSharedMagic};
  uint32_t version{kSharedVersion};
  uint8_t  _pad[56]{};
  GroupSlot slots[kGroupCount];
};

class SharedMemoryBridge {
public:
  static juce::File getSharedFile() {
    // Use a fixed absolute path that works across macOS versions
    // including macOS 26 where sandbox temp paths may differ.
    const auto tmp = juce::File::getSpecialLocation(
        juce::File::SpecialLocationType::tempDirectory);
    jassert(tmp.exists());
    return tmp.getChildFile("sv2_shared.bin");
  }

  static constexpr juce::int64 kFileSize =
      static_cast<juce::int64>(sizeof(SharedMemoryLayout));

  // Opens (creating if needed) the shared file. Tests pass their own file so
  // they don't touch the one real plugin instances use.
  bool open(const juce::File& file = getSharedFile()) {
    if (!file.existsAsFile()) {
      juce::FileOutputStream out{file};
      if (out.failedToOpen()) return false;
      std::vector<uint8_t> zeros(static_cast<size_t>(kFileSize), 0);
      out.write(zeros.data(), zeros.size());
    }
    mappedFile = std::make_unique<juce::MemoryMappedFile>(
        file, juce::MemoryMappedFile::AccessMode::readWrite, false);
    if (!mappedFile->getData()) return false;
    layout = reinterpret_cast<SharedMemoryLayout*>(mappedFile->getData());
    // A file from an older build has a different layout: reset it.
    if (layout->magic != kSharedMagic || layout->version != kSharedVersion) {
      std::memset(static_cast<void*>(layout), 0, sizeof(SharedMemoryLayout));
      layout->magic   = kSharedMagic;
      layout->version = kSharedVersion;
    }
    return true;
  }

  void close() {
    mappedFile.reset();
    layout = nullptr;
  }

  bool isOpen() const noexcept { return layout != nullptr; }

  void writeSlot(int groupIndex, const SlotData& data) {
    if (!layout) return;
    jassert(groupIndex >= 0 && groupIndex < kGroupCount);
    auto& slot = layout->slots[groupIndex];
    // Ensure seq is even before starting — if a previous write was
    // interrupted mid-way the lock could be stuck odd, which causes
    // all subsequent reads to fail. Force to nearest even value first.
    auto seq = slot.seqLock.load(std::memory_order_relaxed);
    if (seq & 1u) seq++;  // force even if stuck odd
    slot.seqLock.store(seq + 1, std::memory_order_release);  // mark write start (odd)
    slot.colorGroupId = data.colorId;
    slot.enabled      = data.enabled ? 1 : 0;
    slot.lastWriteMs  = juce::Time::getMillisecondCounter();
    slot.layout       = data.layout;
    std::memcpy(slot.channelRms,   data.rms, sizeof(data.rms));
    std::memcpy(slot.fftMagnitude, data.fft, sizeof(data.fft));
    slot.seqLock.store(seq + 2, std::memory_order_release);  // mark write done (even)
  }

  bool readSlot(int groupIndex, SlotData& out) const {
    if (!layout) return false;
    jassert(groupIndex >= 0 && groupIndex < kGroupCount);
    const auto& slot = layout->slots[groupIndex];
    // Spin up to 32 attempts with a pause between — handles seqLock
    // temporarily odd (write in progress) without false negatives.
    for (int attempt = 0; attempt < 32; ++attempt) {
      const auto seq1 = slot.seqLock.load(std::memory_order_acquire);
      if (seq1 & 1u) {
        // Write in progress — yield and retry
        juce::Thread::yield();
        continue;
      }
      out.colorId = slot.colorGroupId;
      out.enabled = slot.enabled != 0;
      const uint32_t writeMs = slot.lastWriteMs;
      out.layout  = slot.layout;
      std::memcpy(out.rms, slot.channelRms,   sizeof(out.rms));
      std::memcpy(out.fft, slot.fftMagnitude, sizeof(out.fft));
      const auto seq2 = slot.seqLock.load(std::memory_order_acquire);
      if (seq1 != seq2) continue;
      // Never trust a count from the file beyond what we can hold.
      out.layout.numChannels = juce::jlimit(0, kMaxChannels, out.layout.numChannels);
      if (writeMs == 0u) return false;
      const uint32_t now = juce::Time::getMillisecondCounter();
      if (now - writeMs > 5000u) return false;
      return true;
    }
    return false;
  }

private:
  std::unique_ptr<juce::MemoryMappedFile> mappedFile;
  SharedMemoryLayout* layout{nullptr};
};

}  // namespace surround_vis
