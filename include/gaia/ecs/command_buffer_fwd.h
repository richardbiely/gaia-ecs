#pragma once

namespace gaia {
	namespace ecs {
		class World;

		namespace detail {
			template <typename AccessContext, bool Optimize = true>
			class CommandBuffer;
		}
		struct AccessContextST;
		struct AccessContextMT;
		using CommandBufferST = detail::CommandBuffer<AccessContextST>;
		using CommandBufferMT = detail::CommandBuffer<AccessContextMT>;
		using CommandBufferPlainST = detail::CommandBuffer<AccessContextST, false>;
		using CommandBufferPlainMT = detail::CommandBuffer<AccessContextMT, false>;

		//! Half-open slice of queued commands and temporary entities inside a CommandBufferST.
		//! Used by WorkerExecCtx to replay per-batch structural commands in deterministic order.
		struct CommandBufferSlice {
			//! Inclusive start index in the command buffer's operation queue.
			uint32_t opIdxStart = 0;
			//! Exclusive end index in the command buffer's operation queue.
			uint32_t opIdxEnd = 0;
			//! Inclusive start index in the command buffer's temporary-entity table.
			uint32_t tempIdxStart = 0;
			//! Exclusive end index in the command buffer's temporary-entity table.
			uint32_t tempIdxEnd = 0;
		};

		CommandBufferST* cmd_buffer_st_create(World& world);
		void cmd_buffer_destroy(CommandBufferST& cmdBuffer);
		void cmd_buffer_commit(CommandBufferST& cmdBuffer);
		uint32_t cmd_buffer_op_cnt(const CommandBufferST& cmdBuffer);
		uint32_t cmd_buffer_temp_cnt(const CommandBufferST& cmdBuffer);
		void cmd_buffer_commit_slice(CommandBufferST& cmdBuffer, CommandBufferSlice slice);
		void cmd_buffer_clear(CommandBufferST& cmdBuffer);
		void cmd_buffer_clear(CommandBufferMT& cmdBuffer);

		CommandBufferMT* cmd_buffer_mt_create(World& world);
		void cmd_buffer_destroy(CommandBufferMT& cmdBuffer);
		void cmd_buffer_commit(CommandBufferMT& cmdBuffer);
	} // namespace ecs
} // namespace gaia
