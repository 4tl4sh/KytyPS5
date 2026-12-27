#ifndef EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_CACHE_MEMORYWRITERS_H_
#define EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_CACHE_MEMORYWRITERS_H_

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace Libs::Graphics {

// Which image wrote each 64 KiB of guest memory last. A title places the transient targets of a
// frame over each other in one heap and moves them from frame to frame (Saros: a few descriptions
// at hundreds of 64 KiB steps of one 390 MiB span), and its descriptor tables keep the T#s of the
// placements it left. On the console such a T# reads the bytes of whatever was written there
// since. Resolving it here creates an image per placement and keeps all of them in memory.
//
// Overwritten() names those T#s: a range that was once written as an image of its own, and whose
// memory other images were written over in the last frames. Everything else is left alone:
// - memory never written as an image at that place and size (a texture, a slice of a target),
// - images at the same address, which may be other views or extents of one resource,
// - memory something else than an image write reached since (Forget), as far as it is seen; what is
//   not seen ends the answer after RecentFrames, since the entry then has to be renewed.
class MemoryWriters {
public:
	static constexpr uint64_t GranuleBits = 16;
	static constexpr uint64_t GranuleSize = uint64_t {1} << GranuleBits;
	// Other images hold all but this part of the range's whole granules. Placements move by single
	// granules, so an image often keeps one at an end that nobody writes, while a surface that
	// covers only the tail of another leaves it most of its memory.
	static constexpr uint64_t KeptPart     = 8;
	static constexpr uint64_t RecentFrames = 32;
	// Ranges once written; past this many they are collected anew.
	static constexpr size_t WrittenLimit = 65536;

	// An image at the range was written in `frame`.
	void Note(uint64_t address, uint64_t size, uint64_t frame) {
		const auto end = address + size;
		// The targets of a pass are bound draw after draw: nothing to do while no other image
		// was written over them since.
		if (std::ranges::any_of(m_recent, [&](const Recent& recent) {
			    return recent.begin == address && recent.end == end && recent.frame == frame;
		    })) {
			return;
		}
		DropRecent(address, end);
		m_recent[m_next_recent++ % m_recent.size()] = {address, end, frame};
		if (m_written.size() >= WrittenLimit) {
			m_written.clear();
		}
		m_written.insert(Key(address, size));
		ForEachGranule(Begin(address), End(address, size), [&](uint64_t granule) {
			auto& page = m_pages[granule >> PageBits];
			if (page == nullptr) {
				page = std::make_unique<Page>();
			}
			(*page)[granule & (PageGranules - 1)] = {address, frame};
			return true;
		});
	}

	// The range was written by something else than an image, or unmapped.
	void Forget(uint64_t address, uint64_t size) {
		if (size == 0 || m_pages.empty()) {
			return;
		}
		DropRecent(address, address + size);
		const auto begin = address >> GranuleBits;
		const auto end   = (address + size - 1) >> GranuleBits;
		for (auto index = begin >> PageBits; index <= end >> PageBits; index++) {
			const auto page = m_pages.find(index);
			if (page == m_pages.end()) {
				continue;
			}
			const auto first = std::max(begin, index << PageBits);
			const auto last  = std::min(end, (index << PageBits) + PageGranules - 1);
			for (auto granule = first; granule <= last; granule++) {
				(*page->second)[granule & (PageGranules - 1)] = {};
			}
		}
	}

	[[nodiscard]] bool Overwritten(uint64_t address, uint64_t size, uint64_t frame) const {
		const auto begin = Begin(address);
		const auto end   = End(address, size);
		if (begin >= end || !m_written.contains(Key(address, size))) {
			return false;
		}
		const auto  allowed    = (end - begin) / KeptPart;
		uint64_t    kept       = 0;
		uint64_t    page_index = UINT64_MAX;
		const Page* page       = nullptr;
		ForEachGranule(begin, end, [&](uint64_t granule) {
			if (granule >> PageBits != page_index) {
				page_index       = granule >> PageBits;
				const auto found = m_pages.find(page_index);
				page             = found != m_pages.end() ? found->second.get() : nullptr;
			}
			const auto cell = page != nullptr ? (*page)[granule & (PageGranules - 1)] : Cell {};
			const bool other =
			    cell.writer != 0 && cell.writer != address && cell.frame + RecentFrames >= frame;
			kept += other ? 0 : 1;
			return kept <= allowed;
		});
		return kept <= allowed;
	}

private:
	struct Cell {
		uint64_t writer = 0; // The image's address.
		uint64_t frame  = 0;
	};
	struct Recent {
		uint64_t begin = 0;
		uint64_t end   = 0;
		uint64_t frame = 0;
	};
	static constexpr uint64_t PageBits     = 14; // 1 GiB of guest memory.
	static constexpr uint64_t PageGranules = uint64_t {1} << PageBits;
	using Page                             = std::array<Cell, PageGranules>;

	[[nodiscard]] static constexpr uint64_t Key(uint64_t address, uint64_t size) {
		return address * 0x9e3779b97f4a7c15ull ^ size;
	}
	// The whole granules of the range: images that share one at their ends do not count there.
	[[nodiscard]] static constexpr uint64_t Begin(uint64_t address) {
		return (address + GranuleSize - 1) >> GranuleBits;
	}
	[[nodiscard]] static constexpr uint64_t End(uint64_t address, uint64_t size) {
		return (address + size) >> GranuleBits;
	}
	// Until `each` returns false.
	template <typename Each>
	static void ForEachGranule(uint64_t begin, uint64_t end, const Each& each) {
		for (auto granule = begin; granule < end; granule++) {
			if (!each(granule)) {
				return;
			}
		}
	}
	void DropRecent(uint64_t begin, uint64_t end) {
		for (auto& recent: m_recent) {
			if (recent.begin < end && begin < recent.end) {
				recent = {};
			}
		}
	}

	std::unordered_map<uint64_t, std::unique_ptr<Page>> m_pages;
	std::unordered_set<uint64_t>                        m_written;
	std::array<Recent, 16>                              m_recent {};
	size_t                                              m_next_recent = 0;
};

// Table candidates bound as null because their memory was overwritten (GpuTiming).
struct OverwrittenCandidates {
	static std::atomic<uint64_t>& Count() {
		static std::atomic<uint64_t> count {0};
		return count;
	}
};

} // namespace Libs::Graphics

#endif // EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_CACHE_MEMORYWRITERS_H_
