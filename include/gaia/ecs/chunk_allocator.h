#pragma once
#include "gaia/config/config.h"

#include <cinttypes>
#include <cstdint>

#include "gaia/core/dyn_singleton.h"
#include "gaia/mem/mem_alloc.h"
#include "gaia/mem/slab_pool.h"
#include "gaia/util/logging.h"

namespace gaia {
	namespace ecs {
		//! \cond INTERNAL
		namespace detail {
			struct MemoryBlockHeader final {
				uintptr_t m_pageAddr = 0;
				uint32_t m_reserved = 0;
#if GAIA_DEBUG
				uint32_t m_requestedBytes = 0;
#endif
			};

			class ChunkAllocatorImpl;
		} // namespace detail
		//! \endcond

		//! Alignment of chunk allocator memory blocks in bytes.
		static constexpr uint32_t MemoryBlockAlignment = 64;
		//! Size of the smallest allocator block class in bytes.
		static constexpr uint32_t MinMemoryBlockSize = 1024 * 8;
		//! Number of chunk allocator block size classes: 8, 16, 32 and 64 KiB-class blocks.
		static constexpr uint32_t MemoryBlockSizeClasses = 4;
		//! Size of the largest allocated block of memory in bytes. Kept below 64 KiB because chunk sizes are 16-bit.
		static constexpr uint32_t MaxMemoryBlockSize = UINT16_MAX & ~(MemoryBlockAlignment - 1);
		//! Bytes reserved at the start of each block for the allocator's block header.
		//! Returned memory starts right after it.
		static constexpr uint32_t MemoryBlockUsableOffset = (uint32_t)sizeof(detail::MemoryBlockHeader);

		//! Returns the block size represented by an allocator size-class index.
		//! \param sizeType Size-class index in the range supported by the allocator.
		//! \return Block size in bytes.
		constexpr uint16_t mem_block_size(uint32_t sizeType) {
			constexpr uint16_t sizes[] = {
					MinMemoryBlockSize, MinMemoryBlockSize * 2, MinMemoryBlockSize * 4, MaxMemoryBlockSize};
			return sizes[sizeType];
		}

		//! Selects the smallest allocator size class that can hold a request.
		//! \param sizeBytes Positive requested block size in bytes.
		//! \return Allocator size-class index.
		constexpr uint8_t mem_block_size_type(uint32_t sizeBytes) {
			GAIA_ASSERT(sizeBytes > 0);
			if (sizeBytes <= MinMemoryBlockSize)
				return 0;
			if (sizeBytes <= MinMemoryBlockSize * 2)
				return 1;
			if (sizeBytes <= MinMemoryBlockSize * 4)
				return 2;
			return 3;
		}

#if GAIA_ECS_CHUNK_ALLOCATOR
		struct GAIA_API ChunkAllocatorPageStats final {
			//! Total allocated memory
			uint64_t mem_total;
			//! Memory actively reserved by live blocks
			uint64_t mem_used;
			//! Number of allocated pages
			uint32_t num_pages;
			//! Number of reusable pages (partial + empty)
			uint32_t num_pages_free;
	#if GAIA_DEBUG
			//! Bytes explicitly requested by callers
			uint64_t mem_requested;
			//! Number of completely empty pages
			uint32_t num_pages_empty;
	#endif
		};

		struct GAIA_API ChunkAllocatorStats final {
			ChunkAllocatorPageStats stats[MemoryBlockSizeClasses];
		};

		using ChunkAllocator = core::dyn_singleton<detail::ChunkAllocatorImpl>;

		//! \cond INTERNAL
		namespace detail {
			struct ChunkPolicy final {
				using BlockHeader = MemoryBlockHeader;

				static constexpr uint32_t SizeClassCount = MemoryBlockSizeClasses;
				static constexpr uint32_t Alignment = MemoryBlockAlignment;
				static constexpr uint32_t UsableOffset = MemoryBlockUsableOffset;
				static constexpr uint16_t BlocksPerPage = 48;
				static constexpr const char* DataAllocName = "Chunk";
				static constexpr const char* PageAllocName = "MemoryPage";

				static constexpr uint32_t block_stride(uint32_t sizeType) {
					return mem_block_size(sizeType);
				}

				static constexpr uint8_t size_type(uint32_t bytesWanted) {
					return mem_block_size_type(bytesWanted);
				}

				static constexpr uint32_t warm_pages_to_keep(uint32_t sizeType) {
					constexpr uint8_t WarmPagesPerSizeClass[] = {1, 1, 0, 0};
					return WarmPagesPerSizeClass[sizeType];
				}
			};

			using MemoryPage = mem::detail::SlabPage<ChunkPolicy>;
	#if GAIA_ASSERT_ENABLED
			static_assert(sizeof(MemoryPage) <= 72);
	#else
			static_assert(sizeof(MemoryPage) <= 64);
	#endif

			//! Allocator for ECS Chunks. Memory is organized in pages of chunks.
			class ChunkAllocatorImpl final {
				friend ::gaia::ecs::ChunkAllocator;

				mem::detail::SlabPool<ChunkPolicy> m_pool;

				ChunkAllocatorImpl() = default;

			public:
				ChunkAllocatorImpl(ChunkAllocatorImpl&&) = delete;
				ChunkAllocatorImpl(const ChunkAllocatorImpl&) = delete;
				ChunkAllocatorImpl& operator=(ChunkAllocatorImpl&&) = delete;
				ChunkAllocatorImpl& operator=(const ChunkAllocatorImpl&) = delete;

				//! Allocates memory.
				//! \param bytesWanted Requested usable bytes.
				//! \return Pointer to usable storage, or nullptr when the request is out of range.
				GAIA_NODISCARD void* alloc(uint32_t bytesWanted) {
					GAIA_ASSERT(bytesWanted > 0);
					GAIA_ASSERT(bytesWanted <= MaxMemoryBlockSize);
					if (bytesWanted == 0 || bytesWanted > MaxMemoryBlockSize)
						return nullptr;

					return m_pool.alloc(bytesWanted);
				}

				//! Releases memory allocated for pointer.
				//! \param pBlock Pointer previously returned by alloc().
				void free(void* pBlock) {
					GAIA_ASSERT(pBlock != nullptr);
					if (pBlock == nullptr)
						return;

					m_pool.free(pBlock);
				}

				//! Returns allocator statistics.
				//! \return Current statistics for every size class.
				GAIA_NODISCARD ChunkAllocatorStats stats() const {
					ChunkAllocatorStats stats{};
					for (uint32_t sizeType = 0; sizeType < MemoryBlockSizeClasses; ++sizeType)
						stats.stats[sizeType] = m_pool.page_stats<ChunkAllocatorPageStats>(sizeType);
					return stats;
				}

				//! Flushes unused memory.
				//! Keeps a small, size-class-specific empty-page cache warm by default.
				//! \param releaseAll When true, all empty pages are released.
				void flush(bool releaseAll = false) {
					m_pool.flush(releaseAll);
				}

				//! Performs diagnostics of the memory used.
				void diag() const {
					auto diagPage = [](const ChunkAllocatorPageStats& stats, uint32_t sizeType) {
						GAIA_LOG_N("ChunkAllocator %uK stats", mem_block_size(sizeType) / 1024);
						GAIA_LOG_N("  Allocated: %" PRIu64 " B", stats.mem_total);
						GAIA_LOG_N("  Reserved by live blocks: %" PRIu64 " B", stats.mem_used);
						GAIA_LOG_N("  Pages: %u", stats.num_pages);
						GAIA_LOG_N("  Reusable pages: %u", stats.num_pages_free);
	#if !GAIA_DEBUG
						GAIA_LOG_N(
								"  Utilization: %.1f%%",
								stats.mem_total ? 100.0 * ((double)stats.mem_used / (double)stats.mem_total) : 0);
	#else
						GAIA_LOG_N("  Requested: %" PRIu64 " B", stats.mem_requested);
						GAIA_LOG_N("  Free capacity: %" PRIu64 " B", stats.mem_total - stats.mem_used);
						GAIA_LOG_N("  Internal slack: %" PRIu64 " B", stats.mem_used - stats.mem_requested);
						GAIA_LOG_N(
								"  Utilization: %.1f%%",
								stats.mem_total ? 100.0 * ((double)stats.mem_requested / (double)stats.mem_total) : 0);
						GAIA_LOG_N("  Empty pages: %u", stats.num_pages_empty);
	#endif
					};

					auto memStats = stats();
					for (uint32_t sizeType = 0; sizeType < MemoryBlockSizeClasses; ++sizeType)
						diagPage(memStats.stats[sizeType], sizeType);
				}

				//! Verifies allocator invariants.
				void verify() const {
					m_pool.verify();
				}

			private:
				//! Switch to immediate page release while preserving outstanding allocations.
				void done() {
					m_pool.done();
				}
			};
		} // namespace detail
		//! \endcond

#endif

	} // namespace ecs
} // namespace gaia
