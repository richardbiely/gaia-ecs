#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest/doctest.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string_view>
#include <thread>

#if defined(GAIA_TEST_SINGLE_HEADER) && GAIA_TEST_SINGLE_HEADER
	#include <gaia.h>
#else
	#include "gaia/cnt/bitset.h"
	#include "gaia/cnt/darray_ext_soa.h"
	#include "gaia/cnt/darray_soa.h"
	#include "gaia/cnt/dbitset.h"
	#include "gaia/cnt/ilist.h"
	#include "gaia/cnt/paged_storage.h"
	#include "gaia/cnt/sarray_ext_soa.h"
	#include "gaia/cnt/sarray_soa.h"
	#include "gaia/cnt/sparse_storage.h"
	#include "gaia/cnt/sringbuffer.h"
	#include "gaia/core/dyn_singleton.h"
	#include "gaia/mem/mem_utils.h"
	#include "gaia/mem/paged_allocator.h"
	#include "gaia/mem/raw_data_holder.h"
	#include "gaia/mem/smallblock_allocator.h"
	#include "gaia/mem/stack_allocator.h"
	#include "gaia/mt/event.h"
	#include "gaia/mt/futex.h"
	#include "gaia/mt/semaphore.h"
	#include "gaia/mt/spinlock.h"
	#include "gaia/util/signal.h"
	#include "gaia/util/small_func.h"
#endif

using namespace gaia;

namespace {
	//! Owning non-trivial type tracking live instances.
	struct FoundOwner {
		inline static int live = 0;
		int* value = nullptr;

		FoundOwner(int v = 0): value(new int(v)) {
			++live;
		}
		FoundOwner(const FoundOwner& other): FoundOwner(other.value != nullptr ? *other.value : 0) {}
		FoundOwner(FoundOwner&& other) noexcept: value(other.value) {
			other.value = nullptr;
			++live;
		}
		FoundOwner& operator=(const FoundOwner& other) {
			if (this != &other) {
				const int v = other.value != nullptr ? *other.value : 0;
				if (value == nullptr)
					value = new int(v);
				else
					*value = v;
			}
			return *this;
		}
		FoundOwner& operator=(FoundOwner&& other) noexcept {
			if (this != &other) {
				delete value;
				value = other.value;
				other.value = nullptr;
			}
			return *this;
		}
		~FoundOwner() {
			delete value;
			--live;
		}

		int get() const noexcept {
			return value != nullptr ? *value : -1;
		}

		bool operator==(const FoundOwner& other) const noexcept {
			return get() == other.get();
		}
	};

	struct FoundSoA {
		GAIA_LAYOUT(SoA);
		uint32_t a;
		float b;
		uint16_t c;
	};
	bool operator==(const FoundSoA& lhs, const FoundSoA& rhs) noexcept {
		return lhs.a == rhs.a && lhs.b == rhs.b && lhs.c == rhs.c;
	}

	struct FoundSoA8 {
		GAIA_LAYOUT(SoA8);
		uint8_t tag;
		uint32_t value;
	};
	bool operator==(const FoundSoA8& lhs, const FoundSoA8& rhs) noexcept {
		return lhs.tag == rhs.tag && lhs.value == rhs.value;
	}

	struct FoundSoA16 {
		GAIA_LAYOUT(SoA16);
		uint32_t id;
		double weight;
	};
	bool operator==(const FoundSoA16& lhs, const FoundSoA16& rhs) noexcept {
		return lhs.id == rhs.id && lhs.weight == rhs.weight;
	}

	struct FoundListHandle {
		static constexpr uint32_t IdMask = uint32_t(-1);
		uint32_t m_id = IdMask;
		uint32_t m_gen = 0;

		FoundListHandle() = default;
		FoundListHandle(uint32_t id, uint32_t gen): m_id(id), m_gen(gen) {}

		uint32_t id() const noexcept {
			return m_id;
		}
		uint32_t gen() const noexcept {
			return m_gen;
		}
	};

	struct FoundListItem: cnt::ilist_item {
		uint32_t payload = 0;

		FoundListItem() = default;
		FoundListItem(uint32_t index, uint32_t generation): cnt::ilist_item(index, generation) {}

		static FoundListItem create(uint32_t index, uint32_t generation, void* ctx) {
			FoundListItem item(index, generation);
			if (ctx != nullptr)
				item.payload = *static_cast<const uint32_t*>(ctx);
			return item;
		}

		static FoundListHandle handle(const FoundListItem& item) {
			return FoundListHandle(item.idx, item.data.gen);
		}
	};

	struct FoundPagedAllocTag {};

	struct FoundSparseItem {
		uint32_t id = 0;
		uint32_t value = 0;
	};

	struct FoundSparseTag {};

	struct FoundPagedSoA {
		GAIA_LAYOUT(SoA);
		uint32_t id;
		uint32_t value;
	};

	struct FoundSingletonState {
		uint32_t value = 0;
		bool doneCalled = false;

		void done() noexcept {
			doneCalled = true;
		}
	};

	struct FoundSmall24 {
		uint32_t* calls;
		uint32_t* dtors;
		uint64_t pad;

		void operator()() const {
			++(*calls);
		}
		~FoundSmall24() {
			if (dtors != nullptr)
				++(*dtors);
		}
		FoundSmall24(uint32_t* c, uint32_t* d): calls(c), dtors(d), pad(0) {}
		FoundSmall24(FoundSmall24&& other) noexcept: calls(other.calls), dtors(other.dtors), pad(other.pad) {
			other.dtors = nullptr;
		}
		FoundSmall24(const FoundSmall24&) = delete;
		FoundSmall24& operator=(const FoundSmall24&) = delete;
		FoundSmall24& operator=(FoundSmall24&&) = delete;
	};
	static_assert(sizeof(FoundSmall24) == 24);

	struct FoundSpilled32 {
		uint32_t* calls;
		uint32_t* dtors;
		uint64_t pad[2];

		void operator()() const {
			++(*calls);
		}
		~FoundSpilled32() {
			if (dtors != nullptr)
				++(*dtors);
		}
		FoundSpilled32(uint32_t* c, uint32_t* d): calls(c), dtors(d), pad{0, 0} {}
		FoundSpilled32(FoundSpilled32&& other) noexcept: calls(other.calls), dtors(other.dtors), pad{0, 0} {
			other.dtors = nullptr;
		}
		FoundSpilled32(const FoundSpilled32&) = delete;
		FoundSpilled32& operator=(const FoundSpilled32&) = delete;
		FoundSpilled32& operator=(FoundSpilled32&&) = delete;
	};
	static_assert(sizeof(FoundSpilled32) == 32);

	int found_free_add(int a, int b) {
		return a + b;
	}

	int found_erased_add(const void* ctx, int a, int b) {
		const int bias = ctx != nullptr ? *static_cast<const int*>(ctx) : 0;
		return bias + a + b;
	}

	struct FoundReceiver {
		int base = 10;
		int member = 77;
		int calls = 0;

		int add(int a, int b) {
			++calls;
			return base + a + b;
		}

		int add_const(int a, int b) const {
			return base * 2 + a + b;
		}

		void bump_one(int delta) {
			base += delta;
			++calls;
		}

		void bump_two(int delta) {
			base += delta * 2;
			++calls;
		}
	};

	int found_ctx_add(FoundReceiver& r, int a, int b) {
		++r.calls;
		return r.base + a + b;
	}

	int found_ptr_add(FoundReceiver* r, int a, int b) {
		++r->calls;
		return r->base + a + b;
	}

	void found_sig_a(int& out) {
		out = out * 10 + 1;
	}

	void found_sig_b(int& out) {
		out = out * 10 + 2;
	}

	void found_sig_erased(const void* ctx, int& out) {
		out = out * 10 + *static_cast<const int*>(ctx);
	}

	void found_sig_erased_add(const void* ctx, int& out) {
		out += *static_cast<const int*>(ctx);
	}

	size_t found_sv_len(std::string_view sv) {
		return sv.size();
	}

	int found_uptr_val(const std::unique_ptr<int>& ptr) {
		return ptr != nullptr ? *ptr : -1;
	}

	struct StackDtorRecorder {
		inline static uint32_t order[16]{};
		inline static uint32_t count = 0;

		uint32_t tag = 0;

		StackDtorRecorder() = default;
		~StackDtorRecorder() {
			if (count < 16)
				order[count++] = tag;
		}
	};

	GAIA_MSVC_WARNING_PUSH()
	GAIA_MSVC_WARNING_DISABLE(4324)
	struct alignas(32) OverAligned32 {
		uint64_t words[4];
	};

	struct alignas(64) OverAligned64 {
		uint64_t words[8];
	};

	struct AlignedSoA8 {
		GAIA_LAYOUT(SoA8);
		uint32_t id;
		OverAligned32 vec;
	};

	struct alignas(32) OverAlignedOuterSoA {
		GAIA_LAYOUT(SoA);
		float x;
		float y;
		float z;
		float w;
	};
	GAIA_MSVC_WARNING_POP()

	template <typename SoAArray>
	void check_soa_resizable_basics() {
		using T = typename SoAArray::value_type;
		const T v0{1U, 1.5f, 10U};
		const T v1{2U, 2.5f, 20U};
		const T v2{3U, 3.5f, 30U};
		const T v3{4U, 4.5f, 40U};

		SoAArray a;
		CHECK(a.empty());
		a.push_back(v0);
		a.push_back(v2);
		a.insert(a.begin() + 1, v1);
		a.push_back(v3);

		CHECK(a.size() == 4);
		CHECK(a.front() == v0);
		CHECK(a.back() == v3);
		CHECK(a[1] == v1);
		CHECK(a[2] == v2);

		// Member views
		auto viewA = a.template view<0>();
		CHECK(viewA[0] == 1U);
		CHECK(viewA[3] == 4U);
		auto viewMutB = a.template view_mut<1>();
		viewMutB[2] = 99.5f;
		CHECK(a[2] == T{3U, 99.5f, 30U});
		viewMutB[2] = 3.5f;

		// Copy-assign and equality
		SoAArray b;
		b = a;
		CHECK(b == a);
		CHECK_FALSE(b != a);

		b.pop_back();
		CHECK(b.size() == 3);
		CHECK(b != a);
		b.erase(b.begin() + 1);
		CHECK(b.size() == 2);
		CHECK(b[0] == v0);
		CHECK(b[1] == v2);

		// Move constructor and move assignment
		SoAArray movedCtor(GAIA_MOV(b));
		CHECK(movedCtor.size() == 2);
		CHECK(movedCtor[0] == v0);
		CHECK(movedCtor[1] == v2);

		SoAArray movedAssign;
		movedAssign = GAIA_MOV(movedCtor);
		CHECK(movedAssign.size() == 2);
		CHECK(movedAssign[0] == v0);
		CHECK(movedAssign[1] == v2);

		movedAssign.clear();
		CHECK(movedAssign.empty());
	}
} // namespace

namespace gaia {
	namespace cnt {
		template <>
		struct to_sparse_id<FoundSparseItem> {
			static sparse_id get(const FoundSparseItem& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<FoundPagedSoA> {
			static page_storage_id get(const FoundPagedSoA& item) noexcept {
				return item.id;
			}
		};
	} // namespace cnt
} // namespace gaia

TEST_CASE("Foundation - SmallFunc boundaries, ownership transfers, and static helpers") {
	SUBCASE("exact 24-byte inline callable and 32-byte spilled callable move ownership") {
		auto& alloc = mem::SmallBlockAllocator::get();
		alloc.flush(true);

		uint32_t inlineCalls = 0;
		uint32_t inlineDtors = 0;
		{
			util::SmallFunc fn(FoundSmall24(&inlineCalls, &inlineDtors));
			util::SmallFunc moved(GAIA_MOV(fn));
			CHECK_FALSE((bool)fn);
			CHECK((bool)moved);
			moved.exec();
			CHECK(inlineCalls == 1);
			CHECK(inlineDtors == 0);
		}
		CHECK(inlineDtors == 1);

		uint32_t spillCalls = 0;
		uint32_t spillDtors = 0;
		{
			util::SmallFunc fn(FoundSpilled32(&spillCalls, &spillDtors));
			util::SmallFunc moved(GAIA_MOV(fn));
			CHECK_FALSE((bool)fn);
			CHECK((bool)moved);
			moved.exec();
			CHECK(spillCalls == 1);
			CHECK(spillDtors == 0);

			util::SmallFunc dst;
			dst = GAIA_MOV(moved);
			CHECK_FALSE((bool)moved);
			CHECK((bool)dst);
			dst();
			CHECK(spillCalls == 2);
		}
		CHECK(spillDtors == 1);
		alloc.flush(true);
		alloc.verify();
	}

	SUBCASE("self move-assignment and moving empty onto occupied target") {
		uint32_t calls = 0;
		uint32_t dtors = 0;
		util::SmallFunc fn(FoundSmall24(&calls, &dtors));
		util::SmallFunc* pSelf = &fn;
		fn = GAIA_MOV(*pSelf);
		CHECK((bool)fn);
		CHECK(dtors == 0);
		fn();
		CHECK(calls == 1);

		util::SmallFunc emptyFn;
		fn = GAIA_MOV(emptyFn);
		CHECK_FALSE((bool)fn);
		CHECK(dtors == 1);
	}

	SUBCASE("move onto occupied target destroys previous callable") {
		uint32_t c1 = 0, d1 = 0;
		uint32_t c2 = 0, d2 = 0;
		util::SmallFunc dst(FoundSpilled32(&c1, &d1));
		util::SmallFunc src(FoundSmall24(&c2, &d2));

		dst = GAIA_MOV(src);
		CHECK(d1 == 1);
		CHECK(d2 == 0);
		CHECK_FALSE((bool)src);
		dst();
		CHECK(c2 == 1);
		util::SmallFunc::destroy(dst);
		CHECK(d2 == 1);
		CHECK_FALSE((bool)dst);
	}

	SUBCASE("lvalue callable and static create") {
		uint32_t count = 0;
		auto lvalueLambda = [&count]() {
			++count;
		};
		util::SmallFunc a(lvalueLambda);
		util::SmallFunc b = util::SmallFunc::create(lvalueLambda);
		a();
		b();
		CHECK(count == 2);

		auto mutableLambda = [n = 0U, ptr = std::make_unique<uint32_t>(5), &count]() mutable {
			n += *ptr;
			count = n;
		};
		util::SmallFunc c = CreateSmallFunc(mutableLambda);
		c();
		CHECK(count == 5);
		c();
		CHECK(count == 10);
	}
}

TEST_CASE("Foundation - delegate, signal, and sink full API") {
	SUBCASE("delegate CTAD, non-void returns, const members, data members, and equality") {
		FoundReceiver r1;
		FoundReceiver r2;
		r2.base = 20;
		const FoundReceiver cr{30, 88, 0};

		util::delegate dFree(util::detail::connect_arg<found_free_add>);
		CHECK(dFree.has_func());
		CHECK(dFree.instance() == nullptr);
		CHECK(dFree(2, 3) == 5);

		util::delegate dMem(util::detail::connect_arg<&FoundReceiver::add>, r1);
		CHECK(dMem.instance() == &r1);
		CHECK(dMem(2, 3) == 15);
		CHECK(r1.calls == 1);

		util::delegate dConstMem(util::detail::connect_arg<&FoundReceiver::add_const>, cr);
		CHECK(dConstMem.instance() == &cr);
		CHECK(dConstMem(1, 2) == 63);

		util::delegate dData(util::detail::connect_arg<&FoundReceiver::member>, r1);
		CHECK(dData() == 77);

		util::delegate<int(int, int)> dPtr;
		dPtr.bind<&FoundReceiver::add>(&r2);
		CHECK(dPtr.instance() == &r2);
		CHECK(dPtr(4, 5) == 29);

		util::delegate<int(int, int)> dCtxRef;
		dCtxRef.bind<found_ctx_add>(r1);
		CHECK(dCtxRef(1, 2) == 13);

		util::delegate<int(int, int)> dCtxPtr;
		dCtxPtr.bind<found_ptr_add>(&r2);
		CHECK(dCtxPtr(1, 2) == 23);

		const int bias = 100;
		util::delegate dErased(&found_erased_add, &bias);
		CHECK(dErased.instance() == &bias);
		CHECK(dErased(4, 6) == 110);

		util::delegate<int(int, int)> dMemCopy;
		dMemCopy.bind<&FoundReceiver::add>(r1);
		CHECK(dMem == dMemCopy);
		CHECK_FALSE(dMem != dMemCopy);
		CHECK(dMem != dPtr);

		// std:: argument types must not trigger ADL ambiguity with std::invoke
		util::delegate<size_t(std::string_view)> dSv;
		dSv.bind<found_sv_len>();
		CHECK(dSv("gaia") == 4);

		util::delegate<int(const std::unique_ptr<int>&, int)> dPtrFewer;
		dPtrFewer.bind<found_uptr_val>();
		auto owned = std::make_unique<int>(99);
		CHECK(dPtrFewer(owned, 0) == 99);

		// Overloaded operator& must not break delegate/sink instance binding or unbinding
		struct EvilAddressOf {
			int value = 7;
			int calls = 0;
			EvilAddressOf* operator&() noexcept {
				return nullptr;
			}
			void on_ping() {
				++calls;
				value += 1;
			}
		};
		EvilAddressOf evil;
		util::signal<void()> evilSig;
		util::sink evilSink{evilSig};
		evilSink.bind<&EvilAddressOf::on_ping>(evil);
		evilSig.emit();
		CHECK(evil.calls == 1);
		CHECK(evil.value == 8);
		evilSink.unbind(evil);
		CHECK(evilSig.empty());
	}

	SUBCASE("signal deduplication, instance unbind, erased bind, and move_from") {
		util::signal<void(int&)> s1;
		util::signal<void(int&)> s2;
		util::sink k1{s1};
		util::sink k2{s2};

		const int digit = 3;
		k1.bind<found_sig_a>();
		k1.bind<found_sig_a>(); // duplicate ignored
		k1.bind(&found_sig_erased, &digit);
		CHECK(s1.size() == 2);

		k2.bind<found_sig_a>(); // shared listener must be deduplicated on move_from
		k2.bind<found_sig_b>();
		CHECK(s2.size() == 2);

		k1.move_from(k2);
		CHECK(s2.empty());
		CHECK(s1.size() == 3);

		int out = 0;
		s1.emit(out);
		CHECK(out == 132);

		// Unbind all callbacks registered for a specific instance
		FoundReceiver r1;
		FoundReceiver r2;
		util::signal<void(int)> sigInst;
		util::sink sinkInst{sigInst};
		sinkInst.bind<&FoundReceiver::bump_one>(r1);
		sinkInst.bind<&FoundReceiver::bump_two>(r1);
		sinkInst.bind<&FoundReceiver::bump_one>(r2);
		CHECK(sigInst.size() == 3);

		sinkInst.unbind(r1);
		CHECK(sigInst.size() == 1);
		sigInst.emit(5);
		CHECK(r1.calls == 0);
		CHECK(r2.calls == 1);
		CHECK(r2.base == 15);

		sinkInst.unbind(&r2);
		CHECK(sigInst.empty());
		FoundReceiver* nullRecv = nullptr;
		sinkInst.unbind(nullRecv);
		CHECK(sigInst.empty());
	}

	SUBCASE("emit stays safe when listeners bind or unbind during emission") {
		struct EmitMutator {
			util::signal<void(int&)>* sig = nullptr;
			int addedCtx[16]{};
			uint32_t selfCalls = 0;
			uint32_t otherCalls = 0;

			void on_bind_many(int& out) {
				++selfCalls;
				util::sink sk{*sig};
				GAIA_FOR(16) {
					addedCtx[i] = (int)(i + 1);
					sk.bind(&found_sig_erased_add, &addedCtx[i]);
				}
				++out;
			}

			void on_unbind_other(int& out) {
				++selfCalls;
				util::sink sk{*sig};
				sk.unbind<&EmitMutator::on_other>(*this);
				++out;
			}

			void on_unbind_self(int& out) {
				++selfCalls;
				util::sink sk{*sig};
				sk.unbind<&EmitMutator::on_unbind_self>(*this);
				++out;
			}

			void on_other(int& out) {
				++otherCalls;
				out += 100;
			}
		};

		// Binding enough listeners to force darray reallocation during emit must not run them in the same emit
		{
			util::signal<void(int&)> sig;
			util::sink sk{sig};
			EmitMutator mut{&sig};
			sk.bind<&EmitMutator::on_bind_many>(mut);
			int out = 0;
			sig.emit(out);
			CHECK(mut.selfCalls == 1);
			CHECK(sig.size() == 17);
			CHECK(out == 1);

			// Subsequent emit delivers to all newly bound listeners too
			out = 0;
			sig.emit(out);
			CHECK(mut.selfCalls == 2);
			CHECK(out == 1 + 16 * 17 / 2);
		}

		// Self-unbinding a one-shot listener must still deliver to the following listener
		{
			util::signal<void(int&)> sig;
			util::sink sk{sig};
			EmitMutator mut{&sig};
			sk.bind<&EmitMutator::on_unbind_self>(mut);
			sk.bind<&EmitMutator::on_other>(mut);
			int out = 0;
			sig.emit(out);
			CHECK(mut.selfCalls == 1);
			CHECK(mut.otherCalls == 1);
			CHECK(out == 101);
			CHECK(sig.size() == 1);
		}

		// Unbinding the next listener during emit must neither read past end nor double-call
		{
			util::signal<void(int&)> sig;
			util::sink sk{sig};
			EmitMutator mut{&sig};
			sk.bind<&EmitMutator::on_unbind_other>(mut);
			sk.bind<&EmitMutator::on_other>(mut);
			int out = 0;
			sig.emit(out);
			CHECK(mut.selfCalls == 1);
			CHECK(mut.otherCalls == 0);
			CHECK(out == 1);
			CHECK(sig.size() == 1);
		}
	}
}

TEST_CASE("Foundation - sringbuffer owning types, wrap-around, and iterators") {
	REQUIRE(FoundOwner::live == 0);
	{
		cnt::sringbuffer<FoundOwner, 4> rb;
		CHECK(rb.capacity() == 4);
		CHECK(rb.max_size() == 4);
		CHECK(rb.empty());

		rb.push_back(FoundOwner(10));
		rb.push_back(FoundOwner(20));
		rb.push_back(FoundOwner(30));
		rb.push_back(FoundOwner(40));

		FoundOwner popped;
		rb.pop_front(popped);
		CHECK(popped.get() == 10);
		rb.pop_front(popped);
		CHECK(popped.get() == 20);

		rb.push_back(FoundOwner(50));
		rb.push_back(FoundOwner(60));
		CHECK(rb.size() == 4);
		CHECK(rb.front().get() == 30);
		CHECK(rb.back().get() == 60);

		// Wrapped copy and move
		cnt::sringbuffer<FoundOwner, 4> copied(rb);
		CHECK(copied == rb);
		CHECK(copied.front().get() == 30);
		CHECK(copied.back().get() == 60);

		cnt::sringbuffer<FoundOwner, 4> assigned;
		assigned = rb;
		CHECK(assigned == rb);

		cnt::sringbuffer<FoundOwner, 4> moved(GAIA_MOV(copied));
		CHECK(copied.empty());
		CHECK(moved == rb);

		cnt::sringbuffer<FoundOwner, 4> moveAssigned;
		moveAssigned = GAIA_MOV(moved);
		CHECK(moved.empty());
		CHECK(moveAssigned == rb);

		// Random-access iterator operators across wrap boundary
		auto it = rb.begin();
		CHECK(it->get() == 30);
		it += 2;
		CHECK(it->get() == 50);
		--it;
		CHECK(it->get() == 40);
		it -= 1;
		CHECK(it == rb.begin());
		CHECK(it < rb.end());
		CHECK(it <= rb.begin());
		CHECK(rb.end() > it);
		CHECK(rb.end() >= it);
	}
	CHECK(FoundOwner::live == 0);

	// to_sringbuffer helper
	const uint32_t raw[3] = {7U, 8U, 9U};
	auto fromArr = cnt::to_sringbuffer(raw);
	CHECK(fromArr.size() == 3);
	CHECK(fromArr.front() == 7U);
	CHECK(fromArr.back() == 9U);
}

TEST_CASE("Foundation - StackAllocator LIFO dtors, over-alignment, and OOM handling") {
	SUBCASE("destroys blocks in reverse LIFO order on free, reset, and destructor") {
		StackDtorRecorder::count = 0;
		{
			mem::StackAllocator<512> a;
			auto* b1 = a.alloc<StackDtorRecorder>(2);
			REQUIRE(b1 != nullptr);
			b1[0].tag = 10;
			b1[1].tag = 11;

			auto* b2 = a.alloc<StackDtorRecorder>(1);
			REQUIRE(b2 != nullptr);
			b2[0].tag = 20;

			auto* b3 = a.alloc<StackDtorRecorder>(1);
			REQUIRE(b3 != nullptr);
			b3[0].tag = 30;

			a.free(b3, 1);
			CHECK(StackDtorRecorder::count == 1);
			CHECK(StackDtorRecorder::order[0] == 30);

			// Remaining blocks (b2 then b1) destroyed by ~StackAllocator
		}
		REQUIRE(StackDtorRecorder::count == 4);
		CHECK(StackDtorRecorder::order[1] == 20);
		CHECK(StackDtorRecorder::order[2] == 10);
		CHECK(StackDtorRecorder::order[3] == 11);
	}

	SUBCASE("over-aligned allocations mixed with trivial and non-trivial objects") {
		StackDtorRecorder::count = 0;
		mem::StackAllocator<512> a;
		auto* t0 = a.alloc<uint8_t>(1);
		REQUIRE(t0 != nullptr);
		*t0 = 0x5A;

		auto* p32 = a.alloc<OverAligned32>(1);
		REQUIRE(p32 != nullptr);
		CHECK(((uintptr_t)p32 % 32) == 0);
		p32->words[0] = 0x11223344ULL;

		auto* rec = a.alloc<StackDtorRecorder>(1);
		REQUIRE(rec != nullptr);
		rec->tag = 99;

		auto* p64 = a.alloc<OverAligned64>(1);
		REQUIRE(p64 != nullptr);
		CHECK(((uintptr_t)p64 % 64) == 0);
		p64->words[7] = 0xAABBCCDDULL;

		a.free(p64, 1);
		a.free(rec, 1);
		CHECK(StackDtorRecorder::count == 1);
		CHECK(StackDtorRecorder::order[0] == 99);
		CHECK(p32->words[0] == 0x11223344ULL);
		a.free(p32, 1);
		CHECK(*t0 == 0x5A);
		a.free(t0, 1);
	}

	SUBCASE("zero count, oversized type, and OOM leave allocator usable") {
		mem::StackAllocator<64> a;
		CHECK(std::as_const(a).capacity() == 64U);
		CHECK(a.alloc<uint32_t>(0) == nullptr);
		CHECK(a.alloc<OverAligned64>(1) == nullptr); // sizeof + overhead > 64

		struct Big128 {
			uint8_t bytes[128];
		};
		CHECK(a.alloc<Big128>(1) == nullptr);

		auto* p = a.alloc<uint32_t>(4);
		REQUIRE(p != nullptr);
		p[0] = 1234U;
		CHECK(a.alloc<uint32_t>(32) == nullptr); // OOM must not corrupt live allocation
		CHECK(p[0] == 1234U);

		a.reset();
		auto* p2 = a.alloc<uint32_t>(4);
		REQUIRE(p2 != nullptr);
		p2[0] = 5678U;
		CHECK(p2[0] == 5678U);
	}
}

TEST_CASE("Foundation - SoA array containers across layouts") {
	SUBCASE("sarr_ext_soa, darr_soa, darr_ext_soa operations and views") {
		check_soa_resizable_basics<cnt::sarr_ext_soa<FoundSoA, 8>>();
		check_soa_resizable_basics<cnt::darr_soa<FoundSoA>>();
		check_soa_resizable_basics<cnt::darr_ext_soa<FoundSoA, 2>>();
	}

	SUBCASE("sarr_soa fixed operations, views, and to_array_soa") {
		const FoundSoA raw[3] = {{1U, 1.0f, 10U}, {2U, 2.0f, 20U}, {3U, 3.0f, 30U}};
		auto arr = cnt::to_array_soa(raw);
		CHECK(arr.size() == 3);
		CHECK(arr.front() == raw[0]);
		CHECK(arr.back() == raw[2]);

		auto viewC = arr.view<2>();
		CHECK(viewC[0] == 10U);
		CHECK(viewC[2] == 30U);
		auto viewMutA = arr.view_mut<0>();
		viewMutA[1] = 22U;
		CHECK(arr[1] == FoundSoA{22U, 2.0f, 20U});

		cnt::sarr_soa<FoundSoA, 3> assigned(core::zero);
		CHECK(assigned != arr);
		assigned = arr;
		CHECK(assigned == arr);
	}

	SUBCASE("SoA8 and SoA16 layouts") {
		cnt::darr_soa<FoundSoA8> a8;
		a8.push_back({1U, 100U});
		a8.push_back({2U, 200U});
		CHECK(a8.size() == 2);
		CHECK(a8[0] == FoundSoA8{1U, 100U});
		CHECK(a8[1] == FoundSoA8{2U, 200U});
		CHECK(a8.view<1>()[1] == 200U);

		cnt::darr_ext_soa<FoundSoA16, 2> a16;
		a16.push_back({10U, 1.25});
		a16.push_back({20U, 2.5});
		a16.push_back({30U, 3.75}); // grows to heap
		CHECK(a16.size() == 3);
		CHECK(a16[0] == FoundSoA16{10U, 1.25});
		CHECK(a16[2] == FoundSoA16{30U, 3.75});
		CHECK(a16.view<1>()[2] == 3.75);
		a16.shrink_to_fit();
		CHECK(a16.size() == 3);
		CHECK(a16[1] == FoundSoA16{20U, 2.5});

		cnt::darr_soa<AlignedSoA8> aligned8;
		aligned8.push_back({1U, {{1ULL, 2ULL, 3ULL, 4ULL}}});
		CHECK(((uintptr_t)aligned8.view<1>().data() % 32) == 0);
		CHECK(aligned8.view<1>()[0].words[3] == 4ULL);

		// Outer struct alignment above 16B is fine when every reflected field fits within SoA alignment
		cnt::darr_soa<OverAlignedOuterSoA> outerAligned;
		outerAligned.push_back({1.0f, 2.0f, 3.0f, 4.0f});
		CHECK(outerAligned.view<3>()[0] == 4.0f);
	}

	SUBCASE("proxy-to-proxy assignment writes through across all SoA containers and views") {
		const FoundSoA v0{1U, 1.5f, 10U};
		const FoundSoA v1{2U, 2.5f, 20U};

		cnt::sarr_soa<FoundSoA, 2> sFixed{v0, v1};
		sFixed[0] = sFixed[1];
		CHECK(sFixed[0] == v1);

		cnt::sarr_ext_soa<FoundSoA, 2> sExt{v0, v1};
		sExt[0] = sExt[1];
		CHECK(sExt[0] == v1);

		cnt::darr_soa<FoundSoA> dArr{v0, v1};
		dArr[0] = dArr[1];
		CHECK(dArr[0] == v1);

		cnt::darr_ext_soa<FoundSoA, 2> dExt{v0, v1};
		dExt[0] = dExt[1];
		CHECK(dExt[0] == v1);

		using Policy = mem::data_view_policy_soa<FoundSoA::gaia_Data_Layout, FoundSoA>;
		mem::raw_data_holder<FoundSoA, Policy::get_min_byte_size(0, 2)> buf{};
		auto view =
				mem::data_view_policy_soa_set<FoundSoA::gaia_Data_Layout, FoundSoA>(std::span<uint8_t>{(uint8_t*)buf, 2});
		view[0] = v0;
		view[1] = v1;
		view[0] = view[1];
		CHECK(std::as_const(view)[0] == v1);

		// core::swap and ADL swap exchange the underlying values of SoA proxies
		dArr[0] = v0;
		dArr[1] = v1;
		auto p = dArr[0];
		auto q = dArr[1];
		core::swap(p, q);
		CHECK(dArr[0] == v1);
		CHECK(dArr[1] == v0);
		using std::swap;
		swap(dArr[0], dArr[1]);
		CHECK(dArr[0] == v0);
		CHECK(dArr[1] == v1);

		view[0] = v0;
		view[1] = v1;
		auto vp = view[0];
		auto vq = view[1];
		core::swap(vp, vq);
		CHECK(std::as_const(view)[0] == v1);
		CHECK(std::as_const(view)[1] == v0);
	}

	SUBCASE("copy construction and core::distance work for all four SoA arrays") {
		const FoundSoA v0{1U, 1.5f, 10U};
		const FoundSoA v1{2U, 2.5f, 20U};
		const FoundSoA v2{3U, 3.5f, 30U};

		cnt::sarr_soa<FoundSoA, 3> sFixed{v0, v1, v2};
		cnt::sarr_soa<FoundSoA, 3> sFixedCopy(sFixed);
		CHECK(sFixedCopy == sFixed);
		CHECK(core::distance(sFixed.cbegin(), sFixed.cend()) == 3);

		cnt::sarr_ext_soa<FoundSoA, 4> sExt{v0, v1, v2};
		cnt::sarr_ext_soa<FoundSoA, 4> sExtCopy(sExt);
		CHECK(sExtCopy == sExt);
		CHECK(core::distance(sExt.begin(), sExt.end()) == 3);

		cnt::darr_soa<FoundSoA> dArr{v0, v1, v2};
		cnt::darr_soa<FoundSoA> dArrCopy(dArr);
		CHECK(dArrCopy == dArr);
		CHECK(core::distance(dArr.cbegin(), dArr.cend()) == 3);

		cnt::darr_ext_soa<FoundSoA, 2> dExt{v0, v1, v2}; // heap-backed
		cnt::darr_ext_soa<FoundSoA, 2> dExtCopy(dExt);
		CHECK(dExtCopy == dExt);
		CHECK(core::distance(dExt.begin(), dExt.end()) == 3);

		cnt::darr_ext_soa<FoundSoA, 4> dExtInline{v0, v1}; // inline-backed
		cnt::darr_ext_soa<FoundSoA, 4> dExtInlineCopy(dExtInline);
		CHECK(dExtInlineCopy == dExtInline);
	}

	SUBCASE("emplace_back supports aggregate initialization across resizable SoA arrays") {
		cnt::sarr_ext_soa<FoundSoA, 4> sExt;
		sExt.emplace_back(1U, 1.5f, (uint16_t)10);
		sExt.emplace_back(sExt[0]);
		CHECK(sExt.size() == 2);
		CHECK(sExt[0] == FoundSoA{1U, 1.5f, 10U});
		CHECK(sExt[1] == FoundSoA{1U, 1.5f, 10U});

		cnt::darr_soa<FoundSoA> dArr;
		dArr.emplace_back(2U, 2.5f, (uint16_t)20);
		dArr.emplace_back(dArr[0]);
		CHECK(dArr.size() == 2);
		CHECK(dArr[0] == FoundSoA{2U, 2.5f, 20U});
		CHECK(dArr[1] == FoundSoA{2U, 2.5f, 20U});

		cnt::darr_ext_soa<FoundSoA, 2> dExt;
		dExt.emplace_back(3U, 3.5f, (uint16_t)30);
		dExt.emplace_back(4U, 4.5f, (uint16_t)40);
		dExt.emplace_back(dExt[0]); // grows from inline to heap with aliased proxy
		CHECK(dExt.size() == 3);
		CHECK(dExt[0] == FoundSoA{3U, 3.5f, 30U});
		CHECK(dExt[1] == FoundSoA{4U, 4.5f, 40U});
		CHECK(dExt[2] == FoundSoA{3U, 3.5f, 30U});
	}
}

TEST_CASE("Foundation - ilist copy and clear") {
	cnt::ilist<FoundListItem, FoundListHandle> list;
	uint32_t v1 = 101, v2 = 202, v3 = 303;
	const auto h1 = list.alloc(&v1);
	const auto h2 = list.alloc(&v2);
	const auto h3 = list.alloc(&v3);
	CHECK(list.item_count() == 3);

	list.free(h2);
	CHECK(list.get_free_items() == 1);
	CHECK(list.get_next_free_item() == h2.id());

	// Copy preserves live items and free list
	cnt::ilist<FoundListItem, FoundListHandle> copy(list);
	CHECK(copy.item_count() == 2);
	CHECK(copy.get_free_items() == 1);
	CHECK(copy[h1.id()].payload == 101);
	CHECK(copy[h3.id()].payload == 303);

	uint32_t v4 = 404;
	const auto h4 = copy.alloc(&v4);
	CHECK(h4.id() == h2.id());
	CHECK(h4.gen() == h2.gen() + 1);
	CHECK(copy[h4.id()].payload == 404);

	list.clear();
	CHECK(list.empty());
	CHECK(list.get_free_items() == 0);
	CHECK(list.get_next_free_item() == FoundListHandle::IdMask);

	// Move constructor and move assignment must reset the moved-from free list
	{
		cnt::ilist<FoundListItem, FoundListHandle> src;
		const auto a0 = src.alloc(&v1);
		const auto a1 = src.alloc(&v2);
		src.free(a0);
		CHECK(src.get_free_items() == 1);

		cnt::ilist<FoundListItem, FoundListHandle> movedCtor(GAIA_MOV(src));
		CHECK(src.empty());
		CHECK(src.get_free_items() == 0);
		CHECK(src.get_next_free_item() == FoundListHandle::IdMask);
		const auto reusedSrc = src.alloc(&v3);
		CHECK(reusedSrc.id() == 0);
		CHECK(src[reusedSrc.id()].payload == 303);

		CHECK(movedCtor.item_count() == 1);
		CHECK(movedCtor.get_free_items() == 1);
		CHECK(movedCtor[a1.id()].payload == 202);

		cnt::ilist<FoundListItem, FoundListHandle> movedAssign;
		movedAssign = GAIA_MOV(movedCtor);
		CHECK(movedCtor.empty());
		CHECK(movedCtor.get_free_items() == 0);
		CHECK(movedCtor.get_next_free_item() == FoundListHandle::IdMask);
		const auto fresh = movedCtor.alloc(&v4);
		CHECK(fresh.id() == 0);
		CHECK(movedCtor[fresh.id()].payload == 404);

		const auto recycled = movedAssign.alloc(&v3);
		CHECK(recycled.id() == a0.id());
		CHECK(recycled.gen() == a0.gen() + 1);
	}
}

TEST_CASE("Foundation - PagedAllocator full, partial, and empty page lifecycle") {
	using Alloc = mem::PagedAllocator<FoundPagedAllocTag, 64>;
	using Page = mem::MemoryPage<FoundPagedAllocTag, 64>;
	auto& alloc = Alloc::get();
	alloc.flush();
	alloc.verify();

	const auto initial = alloc.stats();
	CHECK(initial.num_pages == 0);

	constexpr uint32_t TotalBlocks = Page::NBlocks + 5;
	void* blocks[TotalBlocks]{};

	// Fill one complete page
	GAIA_FOR(Page::NBlocks) {
		blocks[i] = alloc.alloc(0);
		REQUIRE(blocks[i] != nullptr);
	}
	{
		const auto st = alloc.stats();
		CHECK(st.num_pages == 1);
		CHECK(st.num_pages_free == 0);
		CHECK(st.mem_used == (size_t)Page::NBlocks * Page::MemoryBlockBytes);
	}

	// Spill into a second page
	GAIA_FOR2(Page::NBlocks, TotalBlocks) {
		blocks[i] = alloc.alloc(0);
		REQUIRE(blocks[i] != nullptr);
	}
	{
		const auto st = alloc.stats();
		CHECK(st.num_pages == 2);
		CHECK(st.num_pages_free == 1);
		CHECK(st.mem_used == (size_t)TotalBlocks * Page::MemoryBlockBytes);
	}

	// Free one block from the full page so it moves back to the open list
	alloc.free(blocks[0]);
	blocks[0] = nullptr;
	{
		const auto st = alloc.stats();
		CHECK(st.num_pages == 2);
		CHECK(st.num_pages_free == 2);
		CHECK(st.mem_used == (size_t)(TotalBlocks - 1) * Page::MemoryBlockBytes);
	}

	// Free all remaining blocks and flush empty pages
	GAIA_FOR2(1, TotalBlocks) {
		alloc.free(blocks[i]);
	}
	alloc.flush();
	alloc.verify();
	{
		const auto st = alloc.stats();
		CHECK(st.num_pages == 0);
		CHECK(st.num_pages_free == 0);
		CHECK(st.mem_used == 0);
	}
}

TEST_CASE("Foundation - mem_utils shifts, swaps, and cross-capacity SoA transfers") {
	SUBCASE("AoS owning shifts and swaps") {
		REQUIRE(FoundOwner::live == 0);
		{
			FoundOwner arr[6] = {FoundOwner(0), FoundOwner(1), FoundOwner(2), FoundOwner(3), FoundOwner(4), FoundOwner(5)};

			// Single-step left shift of [1, 4): arr[1..3] <= arr[2..4]
			mem::shift_elements_left<FoundOwner, false>((uint8_t*)arr, 4, 1, 6);
			CHECK(arr[0].get() == 0);
			CHECK(arr[1].get() == 2);
			CHECK(arr[2].get() == 3);
			CHECK(arr[3].get() == 4);

			// Multi-step right shift by 2 on [0, 6): arr[2..5] <= arr[0..3]
			arr[0] = FoundOwner(10);
			arr[1] = FoundOwner(20);
			arr[2] = FoundOwner(30);
			arr[3] = FoundOwner(40);
			arr[4] = FoundOwner(50);
			arr[5] = FoundOwner(60);
			mem::shift_elements_right_fast<FoundOwner, false>((uint8_t*)arr, 6, 0, 2, 6);
			CHECK(arr[2].get() == 10);
			CHECK(arr[3].get() == 20);
			CHECK(arr[4].get() == 30);
			CHECK(arr[5].get() == 40);

			// Multi-step left shift by 2 on [0, 6): arr[0..3] <= arr[2..5]
			mem::shift_elements_left_fast<FoundOwner, false>((uint8_t*)arr, 6, 0, 2, 6);
			CHECK(arr[0].get() == 10);
			CHECK(arr[1].get() == 20);
			CHECK(arr[2].get() == 30);
			CHECK(arr[3].get() == 40);

			// Single-step right shift
			mem::shift_elements_right<FoundOwner, false>((uint8_t*)arr, 4, 1, 6);
			CHECK(arr[2].get() == 20);
			CHECK(arr[3].get() == 30);
			CHECK(arr[4].get() == 40);

			// Swap two distinct live slots
			mem::swap_elements<FoundOwner, false>((uint8_t*)arr, (uint8_t*)arr, 0, 4, 6, 6);
			CHECK(arr[0].get() == 40);
			CHECK(arr[4].get() == 10);
		}
		CHECK(FoundOwner::live == 0);
	}

	SUBCASE("SoA cross-capacity copy, move, swap, and multi-step shifts") {
		using Policy = mem::data_view_policy_soa<FoundSoA::gaia_Data_Layout, FoundSoA>;
		constexpr uint32_t CapSrc = 4;
		constexpr uint32_t CapDst = 7;

		mem::raw_data_holder<FoundSoA, Policy::get_min_byte_size(0, CapSrc)> srcBuf{};
		mem::raw_data_holder<FoundSoA, Policy::get_min_byte_size(0, CapDst)> dstBuf{};

		auto srcView = mem::data_view_policy_soa_set<FoundSoA::gaia_Data_Layout, FoundSoA>(
				std::span<uint8_t>{(uint8_t*)srcBuf, CapSrc});
		auto dstView = mem::data_view_policy_soa_set<FoundSoA::gaia_Data_Layout, FoundSoA>(
				std::span<uint8_t>{(uint8_t*)dstBuf, CapDst});
		GAIA_FOR(CapSrc) srcView[i] = FoundSoA{i + 1U, (float)(i + 1) * 10.0f, (uint16_t)(i + 100U)};

		mem::copy_elements<FoundSoA, true>((uint8_t*)dstBuf, (const uint8_t*)srcBuf, CapSrc, 0, CapDst, CapSrc);
		GAIA_FOR(CapSrc) {
			const FoundSoA got = std::as_const(dstView)[i];
			CHECK(got == FoundSoA{i + 1U, (float)(i + 1) * 10.0f, (uint16_t)(i + 100U)});
		}

		// Shift right by 2 within dstBuf ([0, 6) -> slots 2..5)
		mem::shift_elements_right_fast<FoundSoA, true>((uint8_t*)dstBuf, 6, 0, 2, CapDst);
		CHECK(std::as_const(dstView)[2] == FoundSoA{1U, 10.0f, 100U});
		CHECK(std::as_const(dstView)[5] == FoundSoA{4U, 40.0f, 103U});

		// Shift left by 2 back to 0..3
		mem::shift_elements_left_fast<FoundSoA, true>((uint8_t*)dstBuf, 6, 0, 2, CapDst);
		CHECK(std::as_const(dstView)[0] == FoundSoA{1U, 10.0f, 100U});
		CHECK(std::as_const(dstView)[3] == FoundSoA{4U, 40.0f, 103U});

		// Swap across differing capacities
		srcView[0] = FoundSoA{99U, 99.0f, 999U};
		mem::swap_elements<FoundSoA, true>((uint8_t*)dstBuf, (uint8_t*)srcBuf, 3, 0, CapDst, CapSrc);
		CHECK(std::as_const(dstView)[3] == FoundSoA{99U, 99.0f, 999U});
		CHECK(std::as_const(srcView)[0] == FoundSoA{4U, 40.0f, 103U});
	}
}

TEST_CASE("Foundation - bitset_iterator empty dbitset and iterator operations") {
	// Moved-from dbitset has size() == 0 and must iterate cleanly in all four directions
	cnt::dbitset src(16);
	src.set(3, true);
	src.set(11, true);
	cnt::dbitset moved(GAIA_MOV(src));
	CHECK(src.size() == 0);
	CHECK(src.begin() == src.end());
	CHECK(src.rbegin() == src.rend());
	CHECK(src.ibegin() == src.iend());
	CHECK(src.ribegin() == src.riend());

	// Direct iterator API: index(), operator->(), post-increment, default construction
	cnt::const_iterator<cnt::dbitset<>> defA;
	cnt::const_iterator<cnt::dbitset<>> defB;
	CHECK(defA == defB);

	auto it = moved.begin();
	CHECK(it.index() == 3);
	CHECK(it.operator->() == 3);
	const auto prev = it++;
	CHECK(*prev == 3);
	CHECK(*it == 11);
	++it;
	CHECK(it == moved.end());
}

TEST_CASE("Foundation - page_storage SoA iterator arrow access and distance") {
	cnt::page_storage<FoundPagedSoA> storage;
	storage.add(FoundPagedSoA{1U, 100U});
	storage.add(FoundPagedSoA{2U, 200U});

	auto it = storage.begin();
	CHECK(it->id == 1U);
	CHECK(it->value == 100U);
	++it;
	CHECK(it->id == 2U);
	CHECK(it->value == 200U);
	CHECK(core::distance(storage.begin(), storage.end()) == 2);

	const auto& cstorage = storage;
	auto cit = cstorage.cbegin();
	CHECK(cit->id == 1U);
	CHECK(cit->value == 100U);
	CHECK(core::distance(cstorage.cbegin(), cstorage.cend()) == 2);

	static_assert(
			std::is_same_v<typename cnt::page_storage<FoundPagedSoA>::iterator_category, core::forward_iterator_tag>);
	static_assert(std::is_same_v<
								typename cnt::page_storage<FoundPagedSoA>::iterator::iterator_category, core::forward_iterator_tag>);
	static_assert(
			std::is_same_v<
					typename cnt::page_storage<FoundPagedSoA>::const_iterator::iterator_category, core::forward_iterator_tag>);
	static_assert(std::is_signed_v<typename cnt::page_storage<FoundPagedSoA>::difference_type>);
}

TEST_CASE("Foundation - sparse_storage avoids 32-bit page index truncation") {
	constexpr cnt::sparse_id LowId = 5;
	constexpr cnt::sparse_id AliasId = (cnt::sparse_id(1) << 44) + LowId;

	// Payload specialization (default PageCapacity = 4096 -> to_page_index = 12)
	{
		cnt::sparse_storage<FoundSparseItem> storage;
		storage.add(FoundSparseItem{5U, 123U});
		CHECK(storage.has(LowId));
		CHECK_FALSE(storage.has(AliasId));

		storage.del(AliasId);
		CHECK(storage.size() == 1);
		CHECK(storage.has(LowId));
		CHECK(storage[LowId].value == 123U);
		CHECK(storage.begin() - storage.end() == -1);
		CHECK(storage.end() + (storage.begin() - storage.end()) == storage.begin());
		auto it = storage.end();
		it += (storage.begin() - storage.end());
		CHECK(it == storage.begin());
		CHECK(storage.end()[-1] == storage.begin());
		static_assert(std::is_signed_v<typename cnt::sparse_storage<FoundSparseItem>::difference_type>);
	}

	// Empty-tag specialization
	{
		cnt::sparse_storage<FoundSparseTag> tags;
		tags.add(LowId);
		CHECK(tags.has(LowId));
		CHECK_FALSE(tags.has(AliasId));

		tags.del(AliasId);
		CHECK(tags.size() == 1);
		CHECK(tags.has(LowId));
		CHECK(tags.end() + (tags.begin() - tags.end()) == tags.begin());
		CHECK(tags.cend()[-1] == tags.cbegin());
	}
}

TEST_CASE("Foundation - raw_data_holder and dyn_singleton") {
	using HolderSoA16 = mem::raw_data_holder<FoundSoA16, 64>;
	static_assert(alignof(HolderSoA16) >= 16);
	HolderSoA16 h{};
	uint8_t* p = h;
	const uint8_t* cp = std::as_const(h);
	CHECK(p == cp);
	CHECK(((uintptr_t)p % 16) == 0);

	mem::detail::raw_data_holder<16, 0> unaligned{};
	CHECK((uint8_t*)unaligned == (const uint8_t*)std::as_const(unaligned));

	auto& s1 = core::dyn_singleton<FoundSingletonState>::get();
	auto& s2 = core::dyn_singleton<FoundSingletonState>::get();
	CHECK(&s1 == &s2);
	s1.value = 42;
	CHECK(s2.value == 42);

	// unaligned_ref proxy-to-proxy assignment must copy the underlying value, not rebind m_p
	alignas(8) uint8_t unalignedBuf[sizeof(uint32_t) * 2 + 2]{};
	mem::unaligned_ref<uint32_t> refA(unalignedBuf + 1);
	mem::unaligned_ref<uint32_t> refB(unalignedBuf + 1 + sizeof(uint32_t));
	refA = 0x11223344U;
	refB = 0xAABBCCDDU;
	refA = refB;
	refB = 0x55667788U;
	CHECK((uint32_t)refA == 0xAABBCCDDU);
	CHECK((uint32_t)refB == 0x55667788U);
	core::swap(refA, refB);
	CHECK((uint32_t)refA == 0x55667788U);
	CHECK((uint32_t)refB == 0xAABBCCDDU);

	// core::find* on std:: element pointers must not trigger ADL ambiguity with std::distance
	const std::string_view words[3] = {"alpha", "beta", "gamma"};
	CHECK(core::find(words, words + 3, std::string_view("beta")) == words + 1);
	CHECK(core::find_if(words, words + 3, [](std::string_view sv) {
					return sv.size() == 5 && sv[0] == 'g';
				}) == words + 2);
	CHECK(core::find_if_not(words, words + 3, [](std::string_view sv) {
					return sv.size() == 5;
				}) == words + 1);
}

TEST_CASE("Foundation - mt::SpinLock, mt::Semaphore(0), and mt::Futex") {
	SUBCASE("SpinLock try_lock and multi-thread exclusion") {
		mt::SpinLock lock;
		CHECK(lock.try_lock());
		CHECK_FALSE(lock.try_lock());
		lock.unlock();
		CHECK(lock.try_lock());
		lock.unlock();

		uint32_t counter = 0;
		constexpr uint32_t Threads = 4;
		constexpr uint32_t Iters = 2000;
		std::thread workers[Threads];
		GAIA_FOR(Threads) {
			workers[i] = std::thread([&]() {
				GAIA_FOR(Iters) {
					lock.lock();
					++counter;
					lock.unlock();
				}
			});
		}
		GAIA_FOR(Threads) workers[i].join();
		CHECK(counter == Threads * Iters);
	}

	SUBCASE("Semaphore(0) producer/consumer release and wait") {
		mt::Semaphore sem(0);
		std::atomic_uint32_t acquired{0};
		std::thread consumer([&]() {
			GAIA_FOR(4) {
				CHECK(sem.wait());
				acquired.fetch_add(1, std::memory_order_relaxed);
			}
		});
		sem.release(1);
		sem.release(3);
		consumer.join();
		CHECK(acquired.load(std::memory_order_relaxed) == 4);
	}

	SUBCASE("Semaphore(N) with positive initial count can be consumed and destroyed") {
		{
			mt::Semaphore sem(3);
			CHECK(sem.wait());
			CHECK(sem.wait());
			// Destroy with count (1) below initial count (3)
		}
		{
			mt::Semaphore sem(2);
			CHECK(sem.wait());
			CHECK(sem.wait());
			// Destroy with count (0) below initial count (2)
		}
	}

	SUBCASE("Futex mismatch returns Change and selective mask/count wake") {
		std::atomic_uint32_t word{1};
		CHECK(mt::Futex::wait(&word, 2, 0x1) == mt::Futex::Result::Change);

		std::atomic_uint32_t ready{0};
		std::atomic_uint32_t wokenA{0};
		std::atomic_uint32_t wokenB{0};

		std::thread waiterA([&]() {
			ready.fetch_add(1, std::memory_order_release);
			const auto res = mt::Futex::wait(&word, 1, 0x1);
			if (res == mt::Futex::Result::WakeUp)
				wokenA.store(1, std::memory_order_release);
		});
		std::thread waiterB([&]() {
			ready.fetch_add(1, std::memory_order_release);
			const auto res = mt::Futex::wait(&word, 1, 0x2);
			if (res == mt::Futex::Result::WakeUp)
				wokenB.store(1, std::memory_order_release);
		});

		while (ready.load(std::memory_order_acquire) < 2)
			std::this_thread::yield();

		// Wake only mask 0x2 until waiterB is parked and awoken
		uint32_t awoken = 0;
		while (awoken == 0) {
			awoken = mt::Futex::wake(&word, 1, 0x2);
			if (awoken == 0)
				std::this_thread::yield();
		}
		waiterB.join();
		CHECK(awoken == 1);
		CHECK(wokenB.load(std::memory_order_acquire) == 1);
		CHECK(wokenA.load(std::memory_order_acquire) == 0);

		// Now wake waiterA
		awoken = 0;
		while (awoken == 0) {
			awoken = mt::Futex::wake(&word, 1, 0x1);
			if (awoken == 0)
				std::this_thread::yield();
		}
		waiterA.join();
		CHECK(awoken == 1);
		CHECK(wokenA.load(std::memory_order_acquire) == 1);
	}
}
