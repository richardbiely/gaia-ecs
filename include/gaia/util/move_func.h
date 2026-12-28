#pragma once
#include "gaia/config/config.h"

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

#include "gaia/core/func.h"
#include "gaia/mem/mem_alloc.h"
#if GAIA_FUNC_WRAPPER_SMALLBLOCK
	#include "gaia/mem/smallblock_allocator.h"
#endif

namespace gaia {
	namespace util {
		template <typename Signature>
		class MoveFunc;

		GAIA_MSVC_WARNING_PUSH()
		GAIA_MSVC_WARNING_DISABLE(4324)

		//! Move-only function wrapper with inline storage for small callables.
		//! Callables too large for the inline buffer use SmallBlockAllocator when GAIA_FUNC_WRAPPER_SMALLBLOCK is enabled.
		template <typename R, typename... Args>
		class alignas(std::max_align_t) MoveFunc<R(Args...)> {
			static constexpr uint32_t BufferSize = 24;

			union Storage {
				uint8_t inlineData[BufferSize];
				void* pHeap;

				constexpr Storage(): pHeap(nullptr) {}
			};

			using InvokeFn = R (*)(Storage&, Args&&...);
			using DestroyFn = void (*)(MoveFunc&);
			using MoveFn = void (*)(MoveFunc&, MoveFunc&) noexcept;

			struct Ops {
				InvokeFn invoke;
				DestroyFn destroy;
				MoveFn move;
			};

			mutable Storage m_storage;
			const Ops* m_ops = nullptr;

			static bool is_destroying(const Ops* pOps) noexcept {
				return (reinterpret_cast<uintptr_t>(pOps) & uintptr_t(1)) != 0;
			}

			static MoveFunc* destroying_staged(const Ops* pOps) noexcept {
				return reinterpret_cast<MoveFunc*>(reinterpret_cast<uintptr_t>(pOps) & ~uintptr_t(1));
			}

			static const Ops* make_destroying_ops(MoveFunc* pStaged) noexcept {
				return reinterpret_cast<const Ops*>(reinterpret_cast<uintptr_t>(pStaged) | uintptr_t(1));
			}

			MoveFunc& resolve_live() noexcept {
				auto* pCur = this;
				while GAIA_UNLIKELY (is_destroying(pCur->m_ops))
					pCur = destroying_staged(pCur->m_ops);
				return *pCur;
			}

			const MoveFunc& resolve_live() const noexcept {
				const auto* pCur = this;
				while GAIA_UNLIKELY (is_destroying(pCur->m_ops))
					pCur = destroying_staged(pCur->m_ops);
				return *pCur;
			}

			template <typename Fn>
			static Fn* inline_ptr(Storage& storage) {
				return reinterpret_cast<Fn*>(storage.inlineData);
			}

			template <typename Fn>
			static R invoke_inline(Storage& storage, Args&&... args) {
				auto* pFn = inline_ptr<Fn>(storage);
				if constexpr (std::is_void_v<R>) {
					gaia::invoke(*pFn, GAIA_FWD(args)...);
					return;
				} else
					return gaia::invoke(*pFn, GAIA_FWD(args)...);
			}

			template <typename Fn>
			static void destroy_inline(MoveFunc& self) {
				auto* pFn = inline_ptr<Fn>(self.m_storage);
				if constexpr (!std::is_trivially_destructible_v<Fn>) {
					// Stage any reentrant installs outside m_storage until Fn and all its member destructors finish.
					MoveFunc staged;
					self.m_ops = make_destroying_ops(&staged);
					pFn->~Fn();
					self.m_ops = nullptr;
					if GAIA_UNLIKELY (staged.m_ops != nullptr)
						staged.m_ops->move(self, staged);
				}
			}

			template <typename Fn>
			static void move_inline(MoveFunc& dst, MoveFunc& src) noexcept {
				const auto* pOps = src.m_ops;
				auto* pSrcFn = inline_ptr<Fn>(src.m_storage);
				if constexpr (!std::is_trivially_move_constructible_v<Fn> || !std::is_trivially_destructible_v<Fn>) {
					// Stage reentrant installs outside inline storage across move construction and source destruction.
					MoveFunc srcStaged;
					src.m_ops = make_destroying_ops(&srcStaged);
					if constexpr (!std::is_trivially_move_constructible_v<Fn>) {
						MoveFunc dstStaged;
						dst.m_ops = make_destroying_ops(&dstStaged);
						new (dst.m_storage.inlineData) Fn(GAIA_MOV(*pSrcFn));
						dst.m_ops = pOps;
						if GAIA_UNLIKELY (dstStaged.m_ops != nullptr)
							dst = GAIA_MOV(dstStaged);
					} else {
						new (dst.m_storage.inlineData) Fn(GAIA_MOV(*pSrcFn));
						dst.m_ops = pOps;
					}
					if constexpr (!std::is_trivially_destructible_v<Fn>)
						pSrcFn->~Fn();
					src.m_ops = nullptr;
					if GAIA_UNLIKELY (srcStaged.m_ops != nullptr)
						srcStaged.m_ops->move(src, srcStaged);
				} else {
					src.m_ops = nullptr;
					new (dst.m_storage.inlineData) Fn(GAIA_MOV(*pSrcFn));
					dst.m_ops = pOps;
				}
			}

			template <typename Fn>
			static R invoke_heap(Storage& storage, Args&&... args) {
				auto* pFn = static_cast<Fn*>(storage.pHeap);
				GAIA_ASSERT(pFn != nullptr);
				if constexpr (std::is_void_v<R>) {
					gaia::invoke(*pFn, GAIA_FWD(args)...);
					return;
				} else
					return gaia::invoke(*pFn, GAIA_FWD(args)...);
			}

			template <typename Fn>
			static void destroy_heap(MoveFunc& self) {
				auto* pFn = static_cast<Fn*>(self.m_storage.pHeap);
				GAIA_ASSERT(pFn != nullptr);
				self.m_storage.pHeap = nullptr;
				if constexpr (!std::is_trivially_destructible_v<Fn>)
					pFn->~Fn();
				mem::AllocHelper::free(pFn);
			}

#if GAIA_FUNC_WRAPPER_SMALLBLOCK
			template <typename Fn>
			static void destroy_smallblock(MoveFunc& self) {
				auto* pFn = static_cast<Fn*>(self.m_storage.pHeap);
				GAIA_ASSERT(pFn != nullptr);
				self.m_storage.pHeap = nullptr;
				if constexpr (!std::is_trivially_destructible_v<Fn>)
					pFn->~Fn();
				mem::SmallBlockAllocator::get().free(pFn);
			}
#endif

			template <typename Fn>
			static void move_heap(MoveFunc& dst, MoveFunc& src) noexcept {
				dst.m_storage.pHeap = src.m_storage.pHeap;
				dst.m_ops = src.m_ops;
				src.m_storage.pHeap = nullptr;
				src.m_ops = nullptr;
			}

			template <typename Fn>
			static const Ops& inline_ops() {
				static const Ops ops = {&invoke_inline<Fn>, &destroy_inline<Fn>, &move_inline<Fn>};
				return ops;
			}

#if GAIA_FUNC_WRAPPER_SMALLBLOCK
			template <typename Fn>
			static const Ops& smallblock_ops() {
				static const Ops ops = {&invoke_heap<Fn>, &destroy_smallblock<Fn>, &move_heap<Fn>};
				return ops;
			}
#endif

			template <typename Fn>
			static const Ops& heap_ops() {
				static const Ops ops = {&invoke_heap<Fn>, &destroy_heap<Fn>, &move_heap<Fn>};
				return ops;
			}

			void destroy() {
				auto& live = resolve_live();
				if (live.m_ops != nullptr) {
					const auto* pOps = live.m_ops;
					live.m_ops = nullptr;
					pOps->destroy(live);
				}
			}

			template <typename F>
			void init(F&& f) {
				using Fn = std::decay_t<F>;
				static_assert(std::is_invocable_r_v<R, Fn&, Args...>, "MoveFunc requires a compatible callable");
				static_assert(std::is_move_constructible_v<Fn>, "Callable must be move-constructible");
				static_assert(
						alignof(Fn) <= alignof(std::max_align_t), "Over-aligned callables are not supported for MoveFunc");

				if constexpr (sizeof(Fn) <= BufferSize) {
					if constexpr (!std::is_trivially_constructible_v<Fn, F&&>) {
						MoveFunc staged;
						m_ops = make_destroying_ops(&staged);
						new (m_storage.inlineData) Fn(GAIA_FWD(f));
						m_ops = &inline_ops<Fn>();
						if GAIA_UNLIKELY (staged.m_ops != nullptr)
							*this = GAIA_MOV(staged);
					} else {
						new (m_storage.inlineData) Fn(GAIA_FWD(f));
						m_ops = &inline_ops<Fn>();
					}
#if GAIA_FUNC_WRAPPER_SMALLBLOCK
				} else if constexpr (sizeof(Fn) <= mem::SmallBlockMaxSize) {
					auto* pStorage = mem::SmallBlockAllocator::get().alloc((uint32_t)sizeof(Fn));
					GAIA_ASSERT((uintptr_t)pStorage % alignof(Fn) == 0);
					auto* pFunc = new (pStorage) Fn(GAIA_FWD(f));
					if GAIA_UNLIKELY (m_ops != nullptr) {
						if constexpr (!std::is_trivially_destructible_v<Fn>)
							pFunc->~Fn();
						mem::SmallBlockAllocator::get().free(pFunc);
						return;
					}
					m_storage.pHeap = pFunc;
					m_ops = &smallblock_ops<Fn>();
#endif
				} else {
					auto* pStorage = mem::AllocHelper::alloc<Fn>();
					GAIA_ASSERT((uintptr_t)pStorage % alignof(Fn) == 0);
					auto* pFunc = new (pStorage) Fn(GAIA_FWD(f));
					if GAIA_UNLIKELY (m_ops != nullptr) {
						if constexpr (!std::is_trivially_destructible_v<Fn>)
							pFunc->~Fn();
						mem::AllocHelper::free(pFunc);
						return;
					}
					m_storage.pHeap = pFunc;
					m_ops = &heap_ops<Fn>();
				}
			}

		public:
			MoveFunc() = default;

			//! Constructs an empty function wrapper.
			MoveFunc(std::nullptr_t) {}

			//! Destroys the stored callable, if any.
			~MoveFunc() {
				GAIA_ASSERT(!is_destroying(m_ops));
				while (m_ops != nullptr)
					destroy();
			}

			MoveFunc(const MoveFunc&) = delete;
			MoveFunc& operator=(const MoveFunc&) = delete;

			//! Move-constructs the wrapper.
			//! \param other Source wrapper.
			MoveFunc(MoveFunc&& other) noexcept {
				auto& src = other.resolve_live();
				if (src.m_ops != nullptr)
					src.m_ops->move(*this, src);
			}

			//! Move-assigns the wrapper.
			//! \param other Source wrapper.
			//! \return Reference to this wrapper.
			MoveFunc& operator=(MoveFunc&& other) noexcept {
				auto& dst = resolve_live();
				auto& src = other.resolve_live();
				if (&dst != &src) {
					MoveFunc old(GAIA_MOV(dst));
					while GAIA_UNLIKELY (dst.m_ops != nullptr)
						dst.destroy();
					auto& liveSrc = other.resolve_live();
					if (&dst != &liveSrc && liveSrc.m_ops != nullptr)
						liveSrc.m_ops->move(dst, liveSrc);
				}
				return *this;
			}

			//! Clears the wrapper.
			//! \return Reference to this wrapper.
			MoveFunc& operator=(std::nullptr_t) {
				reset();
				return *this;
			}

			//! Constructs a wrapper from a compatible callable.
			//! \tparam F Callable type.
			//! \param f Callable object.
			template <typename F, typename = std::enable_if_t<!std::is_same_v<std::decay_t<F>, MoveFunc>>>
			MoveFunc(F&& f) {
				init(GAIA_FWD(f));
			}

			//! Replaces the stored callable.
			//! \tparam F Callable type.
			//! \param f Callable object.
			//! \return Reference to this wrapper.
			template <typename F, typename = std::enable_if_t<!std::is_same_v<std::decay_t<F>, MoveFunc>>>
			MoveFunc& operator=(F&& f) {
				auto& dst = resolve_live();
				MoveFunc old(GAIA_MOV(dst));
				while GAIA_UNLIKELY (dst.m_ops != nullptr)
					dst.destroy();
				dst.init(GAIA_FWD(f));
				return *this;
			}

			//! Creates a wrapper from a callable compatible with the function signature.
			//! \tparam F Callable type.
			//! \param f Callable object.
			//! \return New function wrapper.
			template <typename F>
			static MoveFunc create(F&& f) {
				MoveFunc func;
				func.init(GAIA_FWD(f));
				return func;
			}

			//! Destroys the callable held by the wrapper.
			//! \param func Wrapper to clear.
			static void destroy(MoveFunc& func) {
				func.destroy();
			}

			//! Executes the stored callable.
			//! \param args Arguments forwarded to the callable.
			//! \return Callable result, or no value when R is void.
			R exec(Args... args) const {
				const auto& live = resolve_live();
				GAIA_ASSERT(live.m_ops != nullptr);
				if constexpr (std::is_void_v<R>) {
					live.m_ops->invoke(live.m_storage, GAIA_FWD(args)...);
					return;
				} else
					return live.m_ops->invoke(live.m_storage, GAIA_FWD(args)...);
			}

			//! Executes the stored callable.
			//! \param args Arguments forwarded to the callable.
			//! \return Callable result, or no value when R is void.
			R operator()(Args... args) const {
				if constexpr (std::is_void_v<R>) {
					exec(GAIA_FWD(args)...);
					return;
				} else
					return exec(GAIA_FWD(args)...);
			}

			//! Clears the wrapper.
			void reset() {
				destroy();
			}

			//! Returns true when a callable is stored.
			explicit operator bool() const {
				return resolve_live().m_ops != nullptr;
			}
		};

		GAIA_MSVC_WARNING_POP()
	} // namespace util
} // namespace gaia
