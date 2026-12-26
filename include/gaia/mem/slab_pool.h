#pragma once
#include "gaia/config/config.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "gaia/cnt/fwd_llist.h"
#include "gaia/cnt/sarray.h"
#include "gaia/core/bit_utils.h"
#include "gaia/core/utility.h"
#include "gaia/mem/mem_alloc.h"

namespace gaia {
	namespace mem {
		//! \cond INTERNAL
		namespace detail {
			enum class SlabPageState : uint8_t { Detached, Empty, Partial, Full };

			struct SlabStateTransition final {
				SlabPageState from;
				SlabPageState to;
			};

			//! Fixed-capacity page of uniform-stride blocks backing a policy-configured SlabPool.
			//! \tparam TPolicy Policy describing block header, alignment, size classes, and allocation labels.
			template <typename TPolicy>
			struct SlabPage final: cnt::fwd_llist_base<SlabPage<TPolicy>> {
				using BlockHeader = typename TPolicy::BlockHeader;

				static constexpr uint16_t NBlocks = TPolicy::BlocksPerPage;
				static_assert(NBlocks > 0 && NBlocks <= 64);
				static constexpr uint16_t NBlocks_Bits = (uint16_t)core::count_bits(NBlocks);
				static constexpr uint16_t SizeTypeBits =
						(uint16_t)(TPolicy::SizeClassCount > 1 ? core::count_bits(TPolicy::SizeClassCount - 1) : 1);
				static constexpr uint32_t InvalidBlockId = NBlocks + 1;
#if GAIA_DEBUG
				static constexpr uint8_t FreedBlockPattern = 0xDD;
#endif
				static constexpr uint32_t BlockArrayBytes = ((uint32_t)NBlocks_Bits * (uint32_t)NBlocks + 7) / 8;

				using BlockArray = cnt::sarray<uint8_t, BlockArrayBytes>;
				using BitView = core::bit_view<NBlocks_Bits>;

				void* m_data;
				BlockArray m_blocks;

				uint32_t m_sizeType : SizeTypeBits;
				uint32_t m_blockCnt : NBlocks_Bits;
				uint32_t m_usedBlocks : NBlocks_Bits;
				uint32_t m_nextFreeBlock : NBlocks_Bits;
				uint32_t m_freeBlocks : NBlocks_Bits;

#if GAIA_ASSERT_ENABLED
				uint64_t m_usedMask = 0;
#endif

				//! Constructs a page for the given backing memory and size class.
				//! \param ptr Raw page memory aligned to TPolicy::Alignment.
				//! \param sizeType Size class index.
				SlabPage(void* ptr, uint8_t sizeType):
						m_data(ptr), m_sizeType(sizeType), m_blockCnt(0), m_usedBlocks(0), m_nextFreeBlock(0), m_freeBlocks(0) {}

				//! Returns the byte stride of one block in this page.
				GAIA_NODISCARD uint32_t block_stride() const {
					return TPolicy::block_stride(m_sizeType);
				}

				void write_block_idx(uint32_t blockIdx, uint8_t value) {
					const uint32_t bitPosition = blockIdx * NBlocks_Bits;

					GAIA_ASSERT(bitPosition < NBlocks * NBlocks_Bits);
					GAIA_ASSERT(value <= InvalidBlockId);

					BitView{{(uint8_t*)m_blocks.data(), BlockArrayBytes}}.set(bitPosition, value);
				}

				GAIA_NODISCARD uint8_t read_block_idx(uint32_t blockIdx) const {
					const uint32_t bitPosition = blockIdx * NBlocks_Bits;

					GAIA_ASSERT(bitPosition < NBlocks * NBlocks_Bits);

					return BitView{{(uint8_t*)m_blocks.data(), BlockArrayBytes}}.get(bitPosition);
				}

#if GAIA_DEBUG
				//! Allocates one block from this page.
				//! \param bytesWanted Requested usable bytes.
				//! \return Pointer to the usable storage.
				GAIA_NODISCARD void* alloc_block(uint32_t bytesWanted)
#else
				//! Allocates one block from this page.
				//! \return Pointer to the usable storage.
				GAIA_NODISCARD void* alloc_block()
#endif
				{
					auto store_block_address = [&](uint32_t index) {
						auto* pMemoryBlock = (uint8_t*)m_data + ((uintptr_t)index * block_stride());
						GAIA_ASSERT((uintptr_t)pMemoryBlock % TPolicy::Alignment == 0);
						auto& header = block_header(pMemoryBlock);
						header.m_pageAddr = (uintptr_t)this;
						header.m_reserved = 0;
#if GAIA_DEBUG
						header.m_requestedBytes = bytesWanted;
#endif
						auto* pData = pMemoryBlock + TPolicy::UsableOffset;
						if constexpr (TPolicy::UsableOffset % TPolicy::Alignment == 0)
							GAIA_ASSERT((uintptr_t)pData % TPolicy::Alignment == 0);
						return (void*)pData;
					};

					GAIA_ASSERT(!full() && "Trying to allocate too many blocks!");

					uint32_t index = 0;
					if (m_freeBlocks == 0U) {
						index = m_blockCnt;
						++m_usedBlocks;
						++m_blockCnt;
						write_block_idx(index, (uint8_t)index);
					} else {
						GAIA_ASSERT(m_nextFreeBlock < m_blockCnt && "Block allocator recycle list broken!");

						++m_usedBlocks;
						--m_freeBlocks;

						index = m_nextFreeBlock;
						m_nextFreeBlock = read_block_idx(m_nextFreeBlock);
					}

#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT((m_usedMask & (uint64_t(1) << index)) == 0 && "Block already marked as live");
					m_usedMask |= uint64_t(1) << index;
#endif

					return store_block_address(index);
				}

				//! Frees one block back to this page.
				//! \param pBlock Pointer previously returned by alloc_block().
				void free_block(void* pBlock) {
					GAIA_ASSERT(pBlock != nullptr);
					GAIA_ASSERT(m_usedBlocks > 0);
					GAIA_ASSERT(m_freeBlocks <= NBlocks);

					auto* pMemoryBlock = (uint8_t*)pBlock - TPolicy::UsableOffset;
					const auto blckAddr = (uintptr_t)pMemoryBlock;
					GAIA_ASSERT(blckAddr % TPolicy::Alignment == 0);
					const auto dataAddr = (uintptr_t)m_data;
					GAIA_ASSERT(blckAddr >= dataAddr);
					const auto blockStride = (uintptr_t)block_stride();
#if GAIA_ASSERT_ENABLED
					const auto pageSize = blockStride * NBlocks;
					GAIA_ASSERT(blckAddr < dataAddr + pageSize);
#endif
					GAIA_ASSERT((blckAddr - dataAddr) % blockStride == 0);
					const auto blockIdx = (uint32_t)((blckAddr - dataAddr) / blockStride);
					GAIA_ASSERT(blockIdx < m_blockCnt);

#if GAIA_DEBUG
					auto& header = block_header(pMemoryBlock);
					GAIA_ASSERT(header.m_requestedBytes > 0);
#endif
#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT((m_usedMask & (uint64_t(1) << blockIdx)) != 0 && "Double free or corrupted block state");
					m_usedMask &= ~(uint64_t(1) << blockIdx);
#endif

#if GAIA_DEBUG
					header.m_requestedBytes = 0;
					std::memset(pBlock, FreedBlockPattern, blockStride - TPolicy::UsableOffset);
#endif

					if (m_freeBlocks == 0U)
						write_block_idx(blockIdx, (uint8_t)InvalidBlockId);
					else
						write_block_idx(blockIdx, (uint8_t)m_nextFreeBlock);
					m_nextFreeBlock = blockIdx;

					++m_freeBlocks;
					--m_usedBlocks;
				}

				//! Returns the number of live blocks.
				GAIA_NODISCARD uint32_t used_blocks_cnt() const {
					return m_usedBlocks;
				}

				//! Returns true when the page is full.
				GAIA_NODISCARD bool full() const {
					return used_blocks_cnt() >= NBlocks;
				}

				//! Returns true when the page is empty.
				GAIA_NODISCARD bool empty() const {
					return used_blocks_cnt() == 0;
				}

				//! Verifies internal page invariants.
				void verify() const {
#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT(m_sizeType < TPolicy::SizeClassCount);
					GAIA_ASSERT(m_blockCnt <= NBlocks);
					GAIA_ASSERT(m_usedBlocks <= m_blockCnt);
					GAIA_ASSERT(m_freeBlocks <= m_blockCnt);
					GAIA_ASSERT(m_usedBlocks + m_freeBlocks == m_blockCnt);
					GAIA_ASSERT(((uintptr_t)m_data % TPolicy::Alignment) == 0);

					[[maybe_unused]] uint64_t freeMask = 0;

					if (m_freeBlocks != 0) {
						uint32_t next = m_nextFreeBlock;
						GAIA_FOR(m_freeBlocks) {
							GAIA_ASSERT(next < m_blockCnt);
	#if GAIA_DEBUG
							const auto bit = uint64_t(1) << next;
							GAIA_ASSERT((freeMask & bit) == 0 && "Free list contains a cycle");
							freeMask |= bit;
	#endif
							next = read_block_idx(next);
						}

						GAIA_ASSERT(next == InvalidBlockId);
					}

					const auto blockStride = (uintptr_t)block_stride();
					GAIA_FOR(m_blockCnt) {
						const auto* pMemoryBlock = (const uint8_t*)m_data + (i * blockStride);
						const auto& header = block_header(pMemoryBlock);
						GAIA_ASSERT(header.m_pageAddr == (uintptr_t)this);
						GAIA_ASSERT(((uintptr_t)pMemoryBlock % TPolicy::Alignment) == 0);

	#if GAIA_DEBUG
						const bool isFree = (freeMask & (uint64_t(1) << i)) != 0;
						GAIA_ASSERT((header.m_requestedBytes == 0) == isFree);
	#endif
					}

	#if GAIA_DEBUG
					GAIA_ASSERT((m_usedMask & freeMask) == 0);
					const auto liveMask = m_blockCnt == 64 ? ~uint64_t(0) : ((uint64_t(1) << m_blockCnt) - 1);
					GAIA_ASSERT((m_usedMask | freeMask) == liveMask);
	#endif
#endif
				}

#if GAIA_DEBUG
				//! Returns the number of caller-requested bytes held by live blocks.
				GAIA_NODISCARD uint64_t requested_bytes() const {
					if (m_usedBlocks == 0)
						return 0;

					uint64_t freeMask = 0;
					uint32_t next = m_nextFreeBlock;
					GAIA_FOR(m_freeBlocks) {
						GAIA_ASSERT(next < m_blockCnt);
						const auto bit = uint64_t(1) << next;
						GAIA_ASSERT((freeMask & bit) == 0 && "Free list contains a cycle");
						freeMask |= bit;
						next = read_block_idx(next);
					}

					uint64_t requested = 0;
					const auto blockStride = (uintptr_t)block_stride();
					GAIA_FOR(m_blockCnt) {
						if ((freeMask & (uint64_t(1) << i)) != 0)
							continue;

						const auto* pMemoryBlock = (const uint8_t*)m_data + (i * blockStride);
						requested += block_header(pMemoryBlock).m_requestedBytes;
					}

					return requested;
				}
#endif

			private:
				static BlockHeader& block_header(void* pMemoryBlock) {
					return *(BlockHeader*)pMemoryBlock;
				}

				static const BlockHeader& block_header(const void* pMemoryBlock) {
					return *(const BlockHeader*)pMemoryBlock;
				}
			};

			template <typename TPolicy>
			struct SlabPageContainer final {
				cnt::fwd_llist<SlabPage<TPolicy>> pagesEmpty;
				cnt::fwd_llist<SlabPage<TPolicy>> pagesPartial;
				cnt::fwd_llist<SlabPage<TPolicy>> pagesFull;
			};

			//! Size-classed slab allocator core embedded by SmallBlockAllocatorImpl and ChunkAllocatorImpl.
			//! Kept trivially destructible so owning dyn_singletons can manage teardown in done().
			//! \tparam TPolicy Allocator policy type.
			template <typename TPolicy>
			class SlabPool final {
			public:
				using Page = SlabPage<TPolicy>;
				using PageContainer = SlabPageContainer<TPolicy>;
				using BlockHeader = typename TPolicy::BlockHeader;

			private:
				PageContainer m_pages[TPolicy::SizeClassCount];
				bool m_isDone = false;

			public:
				SlabPool() = default;
				~SlabPool() = default;

				SlabPool(SlabPool&&) = delete;
				SlabPool(const SlabPool&) = delete;
				SlabPool& operator=(SlabPool&&) = delete;
				SlabPool& operator=(const SlabPool&) = delete;

				//! Allocates a block from the size class matching \a bytesWanted.
				//! Forced inline so MSVC keeps inlining through the owning allocator wrapper.
				//! \param bytesWanted Requested usable bytes.
				//! \return Pointer to aligned usable storage.
				GAIA_NODISCARD GAIA_FORCEINLINE void* alloc(uint32_t bytesWanted) {
					const ArenaLock arenaLock;
					const auto sizeType = TPolicy::size_type(bytesWanted);
					auto& container = m_pages[sizeType];

					SlabPageState prevState = SlabPageState::Partial;
					auto* pPage = container.pagesPartial.first;
					if (pPage == nullptr) {
						prevState = SlabPageState::Empty;
						pPage = container.pagesEmpty.first;
						if (pPage == nullptr) {
							prevState = SlabPageState::Detached;
							pPage = alloc_page(sizeType);
						}
					}

#if GAIA_DEBUG
					void* pBlock = pPage->alloc_block(bytesWanted);
#else
					void* pBlock = pPage->alloc_block();
#endif
					const auto nextState = state_for(*pPage);
					move_page(container, pPage, {prevState, nextState});
					GAIA_ASSERT(pPage->m_sizeType == sizeType);
					verify_page(*pPage, nextState, true);
					return pBlock;
				}

				//! Releases a block previously returned by alloc().
				//! Forced inline so MSVC keeps inlining through the owning allocator wrapper.
				//! \param pBlock Pointer to usable storage.
				GAIA_FORCEINLINE void free(void* pBlock) {
					const ArenaLock arenaLock;
					const auto& header = *(const BlockHeader*)(const void*)((const uint8_t*)pBlock - TPolicy::UsableOffset);
					const auto pageAddr = header.m_pageAddr;
					GAIA_ASSERT(pageAddr % sizeof(uintptr_t) == 0);
#if GAIA_DEBUG
					GAIA_ASSERT(header.m_requestedBytes > 0);
#endif
					auto* pPage = (Page*)pageAddr;
					GAIA_ASSERT(pPage->m_sizeType < TPolicy::SizeClassCount);
					const auto prevState = state_for(*pPage);
					auto& container = m_pages[pPage->m_sizeType];

#if GAIA_ASSERT_ENABLED
					if (prevState == SlabPageState::Full) {
						const auto res = container.pagesFull.has(pPage);
						GAIA_ASSERT(res && "Slab page couldn't be found among full pages");
					} else if (prevState == SlabPageState::Partial) {
						const auto res = container.pagesPartial.has(pPage);
						GAIA_ASSERT(res && "Slab page couldn't be found among partial pages");
					} else {
						GAIA_ASSERT(false && "Allocated block can't belong to an empty page");
					}
#endif

					pPage->free_block(pBlock);
					const auto nextState = state_for(*pPage);
					move_page(container, pPage, {prevState, nextState});
					verify_page(*pPage, nextState, prevState != nextState);

					if GAIA_UNLIKELY (m_isDone && nextState == SlabPageState::Empty) {
						container.pagesEmpty.unlink(pPage);
						free_page(pPage);
					}
				}

				//! Flushes unused empty pages across all size classes.
				//! \param releaseAll When true, releases every empty page including warm pages.
				void flush(bool releaseAll = false) {
					const ArenaLock arenaLock;
					flush_unlocked(releaseAll);
				}

				//! Switches the pool to immediate page reclamation and releases all cached empty pages.
				void done() {
					const ArenaLock arenaLock;
					m_isDone = true;
					flush_unlocked(true);
				}

				//! Verifies invariants across all size classes.
				void verify() const {
#if GAIA_ASSERT_ENABLED
					for (uint32_t sizeType = 0; sizeType < TPolicy::SizeClassCount; ++sizeType)
						verify_container(m_pages[sizeType], sizeType);
#endif
				}

				//! Computes usage statistics for one size class.
				//! \tparam TPageStats Public page statistics struct populated by this call.
				//! \param sizeType Size class index.
				//! \return Populated page statistics.
				template <typename TPageStats>
				GAIA_NODISCARD TPageStats page_stats(uint32_t sizeType) const {
					TPageStats stats{};
					const auto& container = m_pages[sizeType];
					const auto blockStride = (uint64_t)TPolicy::block_stride(sizeType);
					const auto pageSize = blockStride * Page::NBlocks;

					stats.num_pages = (uint32_t)container.pagesEmpty.size() + (uint32_t)container.pagesPartial.size() +
														(uint32_t)container.pagesFull.size();
					stats.num_pages_free = (uint32_t)container.pagesEmpty.size() + (uint32_t)container.pagesPartial.size();
					stats.mem_total = stats.num_pages * pageSize;
					stats.mem_used = container.pagesFull.size() * pageSize;

#if GAIA_DEBUG
					stats.num_pages_empty = (uint32_t)container.pagesEmpty.size();

					for (const auto& page: container.pagesFull)
						stats.mem_requested += page.requested_bytes();

					for (const auto& page: container.pagesPartial) {
						stats.mem_used += page.used_blocks_cnt() * blockStride;
						stats.mem_requested += page.requested_bytes();
					}
#else
					for (const auto& page: container.pagesPartial)
						stats.mem_used += page.used_blocks_cnt() * blockStride;
#endif

					return stats;
				}

			private:
				GAIA_NOINLINE static Page* alloc_page(uint8_t sizeType) {
					const uint32_t size = TPolicy::block_stride(sizeType) * Page::NBlocks;
					auto* pPageData = AllocHelper::alloc_alig<uint8_t>(TPolicy::DataAllocName, TPolicy::Alignment, size);
					auto* pPage = AllocHelper::alloc<Page>(TPolicy::PageAllocName);
					return new (pPage) Page(pPageData, sizeType);
				}

				GAIA_NOINLINE static void free_page(Page* pPage) {
					GAIA_ASSERT(pPage != nullptr);

					AllocHelper::free_alig(TPolicy::DataAllocName, pPage->m_data);
					pPage->~Page();
					AllocHelper::free(TPolicy::PageAllocName, pPage);
				}

				void flush_unlocked(bool releaseAll) {
					for (uint32_t i = 0; i < TPolicy::SizeClassCount; ++i)
						flush_pages(m_pages[i], i, releaseAll);
					verify();
				}

				GAIA_FORCEINLINE static SlabPageState state_for(const Page& page) {
					if (page.empty())
						return SlabPageState::Empty;
					if (page.full())
						return SlabPageState::Full;
					return SlabPageState::Partial;
				}

				GAIA_FORCEINLINE static cnt::fwd_llist<Page>& page_list(PageContainer& container, SlabPageState state) {
					switch (state) {
						case SlabPageState::Empty:
							return container.pagesEmpty;
						case SlabPageState::Partial:
							return container.pagesPartial;
						default:
							GAIA_ASSERT(state == SlabPageState::Full);
							return container.pagesFull;
					}
				}

				[[maybe_unused]] static const cnt::fwd_llist<Page>&
				page_list(const PageContainer& container, SlabPageState state) {
					switch (state) {
						case SlabPageState::Empty:
							return container.pagesEmpty;
						case SlabPageState::Partial:
							return container.pagesPartial;
						default:
							GAIA_ASSERT(state == SlabPageState::Full);
							return container.pagesFull;
					}
				}

				GAIA_FORCEINLINE static void move_page(PageContainer& container, Page* pPage, SlabStateTransition transition) {
					if (transition.from == transition.to)
						return;

					if (transition.from != SlabPageState::Detached)
						page_list(container, transition.from).unlink(pPage);
					page_list(container, transition.to).link(pPage);
				}

				[[maybe_unused]] static void verify_page_membership(
						[[maybe_unused]] const Page& page, [[maybe_unused]] uint32_t sizeType,
						[[maybe_unused]] SlabPageState expectedState) {
					GAIA_ASSERT(page.m_sizeType == sizeType);
					GAIA_ASSERT(state_for(page) == expectedState);
					GAIA_ASSERT(page.get_fwd_llist_link().linked());
				}

				void verify_page(
						[[maybe_unused]] const Page& page, [[maybe_unused]] SlabPageState expectedState,
						[[maybe_unused]] bool expectHead) const {
#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT(page.m_sizeType < TPolicy::SizeClassCount);
					verify_page_membership(page, page.m_sizeType, expectedState);
					if (expectHead) {
						const auto& list = page_list(m_pages[page.m_sizeType], expectedState);
						GAIA_ASSERT(list.first == &page);
					}
					page.verify();
#endif
				}

				static void verify_container(const PageContainer& container, uint32_t sizeType) {
					for (const auto& page: container.pagesEmpty) {
						verify_page_membership(page, sizeType, SlabPageState::Empty);
						page.verify();
					}

					for (const auto& page: container.pagesPartial) {
						verify_page_membership(page, sizeType, SlabPageState::Partial);
						page.verify();
					}

					for (const auto& page: container.pagesFull) {
						verify_page_membership(page, sizeType, SlabPageState::Full);
						page.verify();
					}
				}

				static void flush_pages(PageContainer& container, uint32_t sizeType, bool releaseAll) {
					const uint32_t warmLimit = releaseAll ? 0U : TPolicy::warm_pages_to_keep(sizeType);
					uint32_t keptWarmPages = 0;

					for (auto it = container.pagesEmpty.begin(); it != container.pagesEmpty.end();) {
						auto* pPage = &(*it);
						++it;

						if (!pPage->empty())
							continue;

						if (keptWarmPages < warmLimit) {
							++keptWarmPages;
							continue;
						}

						container.pagesEmpty.unlink(pPage);
						free_page(pPage);
					}
				}
			};
		} // namespace detail
		//! \endcond
	} // namespace mem
} // namespace gaia
