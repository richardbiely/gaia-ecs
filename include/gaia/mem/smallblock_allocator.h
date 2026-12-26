#pragma once
#include "gaia/config/config.h"

#include <cinttypes>
#include <cstddef>
#include <cstdint>

#include "gaia/core/dyn_singleton.h"
#include "gaia/mem/mem_alloc.h"
#include "gaia/mem/slab_pool.h"
#include "gaia/util/logging.h"

namespace gaia {
	namespace mem {
		//! Required alignment of returned small-block allocations.
		static constexpr uint32_t SmallBlockAlignment = (uint32_t)alignof(std::max_align_t);
		//! Difference in usable bytes between adjacent size classes.
		static constexpr uint32_t SmallBlockGranularity = SmallBlockAlignment;
		//! Largest allocation served by the small-block allocator.
		static constexpr uint32_t SmallBlockMaxSize = 512;
		//! Number of supported allocation size classes.
		static constexpr uint32_t SmallBlockSizeTypeCount = SmallBlockMaxSize / SmallBlockGranularity;

		//! Returns the usable block size for the given size class.
		//! \param sizeType Size class index.
		//! \return Usable bytes available to the caller.
		constexpr uint32_t small_block_size(uint32_t sizeType) {
			GAIA_ASSERT(sizeType < SmallBlockSizeTypeCount);
			return (sizeType + 1) * SmallBlockGranularity;
		}

		//! Returns the size class for the requested byte count.
		//! \param sizeBytes Requested usable bytes.
		//! \return Size class index able to satisfy the request.
		constexpr uint8_t small_block_size_type(uint32_t sizeBytes) {
			GAIA_ASSERT(sizeBytes > 0);
			GAIA_ASSERT(sizeBytes <= SmallBlockMaxSize);
			return (uint8_t)((align(sizeBytes, SmallBlockGranularity) / SmallBlockGranularity) - 1);
		}

		//! \cond INTERNAL
		namespace detail {
			struct SmallBlockHeader final {
				uintptr_t m_pageAddr = 0;
#if GAIA_DEBUG
				uint32_t m_requestedBytes = 0;
				uint32_t m_reserved = 0;
#else
				uint64_t m_reserved = 0;
#endif
			};
		} // namespace detail
		//! \endcond

		//! Byte offset from an internal block header to caller-visible storage.
		static constexpr uint32_t SmallBlockUsableOffset =
				align((uint32_t)sizeof(detail::SmallBlockHeader), SmallBlockAlignment);

		//! Allocation statistics for one small-block size class.
		struct GAIA_API SmallBlockAllocatorPageStats final {
			//! Total allocated memory for this size class.
			uint64_t mem_total;
			//! Memory reserved by live blocks for this size class.
			uint64_t mem_used;
			//! Number of allocated pages.
			uint32_t num_pages;
			//! Number of reusable pages (partial + empty).
			uint32_t num_pages_free;
#if GAIA_DEBUG
			//! Bytes explicitly requested by callers.
			uint64_t mem_requested;
			//! Number of completely empty pages.
			uint32_t num_pages_empty;
#endif
		};

		//! Allocation statistics for every small-block size class.
		struct GAIA_API SmallBlockAllocatorStats final {
			//! Per-size-class statistics indexed by the value from small_block_size_type().
			SmallBlockAllocatorPageStats stats[SmallBlockSizeTypeCount];
		};

		//! \cond INTERNAL
		namespace detail {
			static_assert(sizeof(SmallBlockHeader) <= SmallBlockUsableOffset);

			constexpr uint32_t small_block_stride(uint32_t sizeType) {
				return SmallBlockUsableOffset + small_block_size(sizeType);
			}

			struct SmallBlockPolicy final {
				using BlockHeader = SmallBlockHeader;

				static constexpr uint32_t SizeClassCount = SmallBlockSizeTypeCount;
				static constexpr uint32_t Alignment = SmallBlockAlignment;
				static constexpr uint32_t UsableOffset = SmallBlockUsableOffset;
				static constexpr uint16_t BlocksPerPage = 64;
				static constexpr const char* DataAllocName = "SmallBlockData";
				static constexpr const char* PageAllocName = "SmallBlockPage";

				static constexpr uint32_t block_stride(uint32_t sizeType) {
					return small_block_stride(sizeType);
				}

				static constexpr uint8_t size_type(uint32_t bytesWanted) {
					return small_block_size_type(bytesWanted);
				}

				static constexpr uint32_t warm_pages_to_keep([[maybe_unused]] uint32_t sizeType) {
					return 0;
				}
			};

			using SmallBlockPage = SlabPage<SmallBlockPolicy>;

			class SmallBlockAllocatorImpl;
		} // namespace detail
		//! \endcond

		//! Shared allocator for variable-sized allocations up to SmallBlockMaxSize bytes.
		using SmallBlockAllocator = core::dyn_singleton<detail::SmallBlockAllocatorImpl>;

		//! \cond INTERNAL
		namespace detail {
			//! General-purpose allocator for small, variable-sized allocations up to 512 bytes.
			class SmallBlockAllocatorImpl final {
				friend ::gaia::mem::SmallBlockAllocator;

				SlabPool<SmallBlockPolicy> m_pool;

				SmallBlockAllocatorImpl() = default;

			public:
				static constexpr uint32_t MAX_SIZE = SmallBlockMaxSize;

				SmallBlockAllocatorImpl(SmallBlockAllocatorImpl&&) = delete;
				SmallBlockAllocatorImpl(const SmallBlockAllocatorImpl&) = delete;
				SmallBlockAllocatorImpl& operator=(SmallBlockAllocatorImpl&&) = delete;
				SmallBlockAllocatorImpl& operator=(const SmallBlockAllocatorImpl&) = delete;

				//! Allocates storage for up to 512 bytes.
				//! \param bytesWanted Requested usable bytes.
				//! \return Pointer to aligned usable storage.
				GAIA_NODISCARD void* alloc(uint32_t bytesWanted) {
					GAIA_ASSERT(bytesWanted > 0);
					GAIA_ASSERT(bytesWanted <= MAX_SIZE);
					if (bytesWanted == 0 || bytesWanted > MAX_SIZE)
						return nullptr;

					void* pBlock = m_pool.alloc(bytesWanted);
					GAIA_PROF_ALLOC(pBlock, bytesWanted);
					return pBlock;
				}

				//! Releases storage allocated for the given pointer.
				//! \param pBlock Pointer previously returned by alloc().
				void free(void* pBlock) {
					GAIA_ASSERT(pBlock != nullptr);
					if (pBlock == nullptr)
						return;

					GAIA_PROF_FREE(pBlock);
					m_pool.free(pBlock);
				}

				//! Flushes unused pages.
				//! \param releaseAll When true, all empty pages are released.
				void flush(bool releaseAll = false) {
					m_pool.flush(releaseAll);
				}

				//! Returns allocator statistics per size class.
				//! \return Current statistics for every size class.
				GAIA_NODISCARD SmallBlockAllocatorStats stats() const {
					SmallBlockAllocatorStats stats{};
					for (uint32_t sizeType = 0; sizeType < SmallBlockSizeTypeCount; ++sizeType)
						stats.stats[sizeType] = m_pool.page_stats<SmallBlockAllocatorPageStats>(sizeType);
					return stats;
				}

				//! Performs diagnostics of allocator memory usage.
				void diag() const {
					const auto allStats = stats();
					for (uint32_t sizeType = 0; sizeType < SmallBlockSizeTypeCount; ++sizeType) {
						const auto& stats = allStats.stats[sizeType];
						if (stats.num_pages == 0)
							continue;

						GAIA_LOG_N("SmallBlockAllocator %u B stats", small_block_size(sizeType));
						GAIA_LOG_N("  Allocated: %" PRIu64 " B", stats.mem_total);
						GAIA_LOG_N("  Reserved by live blocks: %" PRIu64 " B", stats.mem_used);
						GAIA_LOG_N("  Pages: %u", stats.num_pages);
						GAIA_LOG_N("  Reusable pages: %u", stats.num_pages_free);
#if !GAIA_DEBUG
						GAIA_LOG_N(
								"  Utilization: %.1f%%",
								stats.mem_total ? 100.0 * ((double)stats.mem_used / (double)stats.mem_total) : 0.0);
#else
						GAIA_LOG_N("  Requested: %" PRIu64 " B", stats.mem_requested);
						GAIA_LOG_N("  Free capacity: %" PRIu64 " B", stats.mem_total - stats.mem_used);
						GAIA_LOG_N("  Internal slack: %" PRIu64 " B", stats.mem_used - stats.mem_requested);
						GAIA_LOG_N(
								"  Utilization: %.1f%%",
								stats.mem_total ? 100.0 * ((double)stats.mem_requested / (double)stats.mem_total) : 0.0);
						GAIA_LOG_N("  Empty pages: %u", stats.num_pages_empty);
#endif
					}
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
	} // namespace mem
} // namespace gaia

//! Defines class-local new/delete operators backed by SmallBlockAllocator.
#define GAIA_USE_SMALLBLOCK(name)                                                                                      \
	void _smallblockallocator_verify_size() {                                                                            \
		static_assert(                                                                                                     \
				sizeof(*this) <= ::gaia::mem::SmallBlockMaxSize, "Object is too large to be used with SmallBlockAllocator");   \
	}                                                                                                                    \
	static void* operator new(size_t size) {                                                                             \
		return ::gaia::mem::SmallBlockAllocator::get().alloc((uint32_t)size);                                              \
	}                                                                                                                    \
	static void* operator new[](size_t size) {                                                                           \
		return ::gaia::mem::mem_alloc(#name, (uint32_t)size);                                                              \
	}                                                                                                                    \
	static void operator delete(void* p) noexcept {                                                                      \
		if (p != nullptr)                                                                                                  \
			::gaia::mem::SmallBlockAllocator::get().free(p);                                                                 \
	}                                                                                                                    \
	static void operator delete[](void* p) {                                                                             \
		if (p != nullptr)                                                                                                  \
			::gaia::mem::mem_free(#name, p);                                                                                 \
	}
