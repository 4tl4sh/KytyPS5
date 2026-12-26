#ifndef EMULATOR_INCLUDE_EMULATOR_GRAPHICS_GRAPHICSRUN_H_
#define EMULATOR_INCLUDE_EMULATOR_GRAPHICS_GRAPHICSRUN_H_

#include "common/abi.h"
#include "common/common.h"
#include "common/threads.h"
#include "common/uniqueFunction.h"
#include "graphics/guest_gpu/command_processor/commandProcessor.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <semaphore>
#include <set>
#include <span>
#include <thread>
#include <vector>

namespace Libs::Graphics {

class RenderContext;

class GuestGpu final {
public:
	explicit GuestGpu(RenderContext& renderer);
	~GuestGpu();
	KYTY_CLASS_NO_COPY(GuestGpu);

	void               Shutdown();
	[[nodiscard]] bool IsStopping();
	void               SendCommand(Common::UniqueFunction<void>&& command);
	void               SendCommandSync(Common::UniqueFunction<void>&& command);

	// Submitted command memory is borrowed and must remain valid until GPU execution completes.
	void Submit(std::span<const uint32_t> commands);
	void SubmitCompute(uint32_t queue, std::span<const uint32_t> commands);
	void SubmitFlipPreparation(uint64_t request_id);
	// Insert an ordered graphics drain; only a previous suspend point can block the caller.
	void SuspendPoint();
	// Wait for guest command processing, including all compute queues (not native GPU completion).
	void              WaitForIdle();
	[[nodiscard]] int GetFrameNum() const;
	// The admission sequence of the latest submission on any queue (0: none yet). Any thread.
	[[nodiscard]] uint64_t SubmittedWork();
	// Waits until the command processor has completed every submission admitted up to `marker`
	// (SubmittedWork), or the GPU stops: true. False when `cancel` is set first. Not on the GPU
	// thread.
	[[nodiscard]] bool WaitForWork(uint64_t marker, const std::atomic_bool& cancel);

	[[nodiscard]] static bool IsGpuThread() noexcept;

	// Guest memory changed outside the command streams (an end-of-pipe label was stored): a
	// stream suspended on a memory condition is retried now instead of at the next poll.
	void NotifyMemoryWritten();
	// The bytes a put-off packet of the queue waited for are written (CommandProcessor::PutOff):
	// the queue goes first, and a running stream makes way for it at its next packet.
	void NotifyReadback(uint32_t queue_id);

private:
	static constexpr uint32_t ComputePipeCount     = 7;
	static constexpr uint32_t QueuesPerComputePipe = 8;
	static constexpr uint32_t ComputeQueueCount    = ComputePipeCount * QueuesPerComputePipe;
	static constexpr uint32_t ComputeQueueBase     = 0x20;
	static constexpr uint32_t QueueCount           = 1 + ComputeQueueCount;

	enum class SubmissionType { Commands, FlipPreparation, SuspendPoint };

	struct Submission {
		SubmissionType            type     = SubmissionType::Commands;
		uint32_t                  queue_id = 0;
		std::span<const uint32_t> commands;
		Pm4Execution              execution;
		bool                      blocked         = false;
		uint64_t                  blocked_writes  = 0; // m_memory_writes before it ran.
		uint64_t                  flip_request_id = 0;
		uint64_t                  store_epoch     = 0; // Orders the guest stores before Enqueue.
		uint64_t                  sequence        = 0; // Admission order (m_queue_mutex).
	};

	void              Enqueue(Submission submission);
	void              ProcessCommands();
	bool              Process(Submission& submission);
	static void       ThreadRun(void* data);
	CommandProcessor& GetProcessor(uint32_t queue_id);
	// GPU thread: whether a queue other than the running one has a stream that is not suspended.
	[[nodiscard]] bool HasOtherWork();
	// GPU thread: whether the running stream makes way for a put-off packet that can run now.
	[[nodiscard]] bool MakesWay() const;

	RenderContext&                                 m_renderer;
	Common::Mutex                                  m_queue_mutex;
	std::mutex                                     m_shutdown_mutex;
	Common::CondVar                                m_work_available;
	Common::CondVar                                m_idle;
	std::array<std::deque<Submission>, QueueCount> m_queues;
	std::deque<Common::UniqueFunction<void>>       m_commands;
	std::atomic_uint32_t                           m_pending_commands {0};
	// WaitForWork: the admission sequence numbers of submissions not yet completed, the next one to
	// give, and the markers waited for; m_work_progress is signalled once the smallest is reached.
	std::set<uint64_t>                             m_in_flight;
	uint64_t                                       m_next_submission_sequence = 1;
	std::multiset<uint64_t>                        m_work_waits;
	Common::CondVar                                m_work_progress;
	uint32_t                                       m_next_queue        = 0;
	uint32_t                                       m_submission_count  = 0;
	bool                                           m_processing        = false;
	bool                                           m_accepting         = true;
	bool                                           m_stopping          = false;
	bool                                           m_shutdown_complete = false;
	// NotifyMemoryWritten() calls so far, and whether the GPU thread sleeps with every queue
	// suspended.
	std::atomic_uint64_t m_memory_writes {0};
	std::atomic_bool     m_waiting_blocked {false};
	std::binary_semaphore                          m_suspend_point_ready {1};
	// The queues whose put-off packet can run again (NotifyReadback), a bit each; the queue whose
	// submission runs, and whether that made way (GPU thread only).
	static_assert(QueueCount <= 64u);
	std::atomic_uint64_t m_readback_queues {0};
	uint32_t             m_running_queue = 0;
	bool                 m_made_way      = false;

	std::unique_ptr<CommandProcessor>                                m_gfx_cp;
	std::array<std::unique_ptr<CommandProcessor>, ComputeQueueCount> m_compute_cp;

	std::atomic_int m_done_num = 0;
	// The command buffers queued behind the submission Process runs (SetLookaheadQueue).
	std::vector<std::span<const uint32_t>> m_lookahead_queue;
	std::jthread    m_thread;

	friend class CommandProcessor;
	friend struct GuestGpuTestAccess;
};
} // namespace Libs::Graphics

#endif /* EMULATOR_INCLUDE_EMULATOR_GRAPHICS_GRAPHICSRUN_H_ */
