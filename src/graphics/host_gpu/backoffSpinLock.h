#ifndef EMULATOR_SRC_GRAPHICS_HOST_GPU_BACKOFFSPINLOCK_H_
#define EMULATOR_SRC_GRAPHICS_HOST_GPU_BACKOFFSPINLOCK_H_

#include "common/envSwitch.h"

#include <atomic>
#include <cstdint>

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace Libs::Graphics {

// 1: a thread that finds a page tracking lock taken spins a little and then sleeps on the lock
// word until the holder lets go, except the GPU thread, which spins on; 2: the GPU thread
// sleeps too; 0: every thread spins until then, as before.
inline Common::EnvSwitch g_lock_sleep("lock_sleep", 1);

class BackoffSpinLock final {
public:
	static void SetGpuThread(bool on_gpu) noexcept { OnGpuThreadFlag() = on_gpu; }
	[[nodiscard]] static bool OnGpuThread() noexcept { return OnGpuThreadFlag(); }

	void lock() noexcept {
		uint32_t spins = 0;
		while (m_flag.test_and_set(std::memory_order_acquire)) {
			// Wait on reads, so the holder's cache line is not written until the lock is free.
			while (m_flag.test(std::memory_order_relaxed)) {
				if (++spins < Spins) {
					Pause();
					continue;
				}
				if (const auto mode = g_lock_sleep.Get();
				    mode == 0 || (mode == 1 && OnGpuThread())) {
					Pause();
					continue;
				}
				m_sleepers.fetch_add(1, std::memory_order_seq_cst);
				m_flag.wait(true, std::memory_order_seq_cst);
				m_sleepers.fetch_sub(1, std::memory_order_relaxed);
				spins = 0;
			}
		}
	}

	[[nodiscard]] bool try_lock() noexcept {
		return !m_flag.test_and_set(std::memory_order_acquire);
	}

	void unlock() noexcept {
		m_flag.clear(std::memory_order_seq_cst);
		if (m_sleepers.load(std::memory_order_seq_cst) != 0) {
			m_flag.notify_one();
		}
	}

private:
	static constexpr uint32_t Spins = 256;

	static bool& OnGpuThreadFlag() noexcept {
		static thread_local bool flag = false;
		return flag;
	}

	static void Pause() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
		_mm_pause();
#elif defined(_M_ARM64)
		__yield();
#elif defined(__aarch64__)
		asm volatile("yield");
#endif
	}

	std::atomic_flag     m_flag = ATOMIC_FLAG_INIT;
	std::atomic_uint32_t m_sleepers {0};
};

} // namespace Libs::Graphics

#endif // EMULATOR_SRC_GRAPHICS_HOST_GPU_BACKOFFSPINLOCK_H_
