#pragma once
#include <cstdlib>
#include <type_traits>

namespace gaia {
	namespace core {
		//! Process-wide arena with a stable address, including during static destruction.
		//! At exit, done() releases cached pages and switches the arena to immediate reclamation.
		//! Older static owners can still allocate and release blocks after that callback.
		//! The arena itself has no destructor to race with these calls.
		//!
		//! \warning The instance is process-wide, not thread-local and not per-World. All callers
		//!          on all threads share the same object. Allocation arenas built on dyn_singleton
		//!          (SmallBlockAllocator, ChunkAllocator, PagedAllocator) are unsynchronized unless
		//!          GAIA_ALLOC_ARENA_LOCK is 1, in which case alloc/free/flush take a process-wide
		//!          spinlock so independent Worlds may mutate concurrently. The lock does not make
		//!          structural mutation of one World thread-safe. When the lock is off, assert builds abort if two
		//!          threads enter an arena at once.
		template <typename T>
		class dyn_singleton final {
			T m_obj{};

			dyn_singleton() {
				static_assert(std::is_trivially_destructible_v<T>, "Arena cleanup belongs in done()");
				if (std::atexit([] { get().done(); }) != 0)
					m_obj.done();
			}

		public:
			//! Returns the process-wide singleton object.
			//! \return Reference to the singleton instance.
			static T& get() noexcept {
				static dyn_singleton<T> singleton;
				return singleton.m_obj;
			}

			dyn_singleton(dyn_singleton&& world) = delete;
			dyn_singleton(const dyn_singleton& world) = delete;
			dyn_singleton& operator=(dyn_singleton&&) = delete;
			dyn_singleton& operator=(const dyn_singleton&) = delete;
		};
	} // namespace core
} // namespace gaia
