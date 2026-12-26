#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <type_traits>

#include "gaia/core/algorithm.h"

#include "gaia/cnt/darray_ext.h"
#include "gaia/cnt/dbitset.h"
#include "gaia/cnt/sarray_ext.h"
#include "gaia/ser/ser_buffer_binary.h"

#include "gaia/ecs/archetype.h"
#include "gaia/ecs/command_buffer_fwd.h"
#include "gaia/ecs/common.h"
#include "gaia/ecs/component.h"
#include "gaia/ecs/component_cache.h"
#include "gaia/ecs/component_cache_item.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/world.h"

namespace gaia {
	namespace ecs {
		//! Single-threaded command-buffer access guard. Locking is a no-op.
		struct AccessContextST {
			//! Acquires the access guard.
			void lock() {}
			//! Releases the access guard.
			void unlock() {}
		};

		//! Multi-threaded command-buffer access guard backed by a spin lock.
		struct AccessContextMT {
			//! Spin lock serializing command-buffer access across worker threads.
			mt::SpinLock m_lock;

			//! Acquires the access guard.
			void lock() {
				m_lock.lock();
			}

			//! Releases the access guard.
			void unlock() {
				m_lock.unlock();
			}
		};

		namespace detail {
			//! Buffer for deferred execution of some operations on entities.
			//!
			//! Adding, removing, copying, or instantiating entities inside World::each can result
			//! in changes of archetypes or chunk structure. This would lead to an undefined behavior.
			//! Therefore, such operations have to be executed after the loop is done.
			//! \tparam AccessContext Access guard. AccessContextST for single-threaded recording,
			//!                       AccessContextMT when multiple threads record into the same buffer.
			//! \tparam Optimize Merge and batch operations when true; replay each request in recorded order when false.
			template <typename AccessContext, bool Optimize>
			class CommandBuffer final {
				//! \cond INTERNAL
				enum class OpType : uint8_t {
					NONE = 0,
					ADD_ENTITY,
					CPY_ENTITY,
					INSTANTIATE_ENTITY,
					DEL_ENTITY,
					ADD_COMPONENT,
					ADD_COMPONENT_DATA,
					SET_COMPONENT,
					DEL_COMPONENT,
				};

				//! Flags describing the surviving component lifetime during reduction.
				enum : uint8_t {
					F_ADD = 1 << 0, //
					F_ADD_DATA = 1 << 1, //
					F_SET = 1 << 2, //
					F_DEL = 1 << 3 //
				};

				struct Op {
					//! Operation type.
					OpType type;
					//! Payload offset if any.
					uint32_t off;
					//! Entity being modified (may be temp before commit).
					Entity target;
					//! For ADD_COMPONENT/SET_COMPONENT/DEL_COMPONENT (other entity), CPY_ENTITY source,
					//! or INSTANTIATE_ENTITY prefab.
					Entity other;
					//! Pair target kept separately so temporary pair endpoints survive until commit.
					//! For INSTANTIATE_ENTITY this is the optional parent instance, or EntityBad.
					Entity pairTarget = EntityBad;
					//! Original insertion order, used to keep equal-key operations deterministic after sorting.
					uint32_t order = 0;
				};

				//! Parent world.
				ecs::World& m_world;
				//! Buffer with op codes.
				cnt::darray_ext<Op, 128> m_ops;
				//! Array to hold temporary->real entity mapping [0..next_temp).
				cnt::darray_ext<Entity, 128> m_temp2real;
				//! Bit layout for each temporary entity (a few bits per temporary entity in m_temp2real).
				cnt::dbitset<mem::DefaultAllocatorAdaptor> m_tmpFlags;
				//! Id of the next temporary entity to create.
				uint32_t m_nextTemp = 0;
				//! True if op sorting is necessary.
				bool m_needsSort = false;

				//! Buffer holding component data.
				ser::bin_stream m_data;
				//! Accessor object.
				AccessContext m_acc;
				//! \endcond

			public:
				//! Creates a command buffer bound to \a world.
				//! \param world World that receives the recorded operations on commit.
				explicit CommandBuffer(World& world): m_world(world) {}
				~CommandBuffer() = default;

				CommandBuffer(CommandBuffer&&) = delete;
				CommandBuffer(const CommandBuffer&) = delete;
				CommandBuffer& operator=(CommandBuffer&&) = delete;
				CommandBuffer& operator=(const CommandBuffer&) = delete;

				//! Requests a new entity to be created.
				//! \return Entity that will be created. The id is not usable right away. It
				//!         will be filled with proper data after commit().
				GAIA_NODISCARD Entity add() {
					core::lock_scope lock(m_acc);

					Entity temp = add_temp();
					push_op({OpType::ADD_ENTITY, 0, temp, EntityBad});
					return temp;
				}

				//! Requests a new entity to be created by cloning an already existing entity.
				//! \param entityFrom Entity to clone. Temporary entities from this buffer are resolved on commit.
				//! \return Entity that will be created. The id is not usable right away. It
				//!         will be filled with proper data after commit().
				GAIA_NODISCARD Entity copy(Entity entityFrom) {
					core::lock_scope lock(m_acc);

					Entity temp = add_temp();
					push_op({OpType::CPY_ENTITY, 0, temp, entityFrom});
					return temp;
				}

				//! Requests a prefab to be instantiated as a normal entity.
				//! Commit replays through World::instantiate, including Prefab removal, the direct
				//! Pair(Is, prefab) edge, skipped names, OnInstantiate policies, and recursive prefab children.
				//! Non-prefab sources fall back to copy. Exact pair records are a valid source.
				//! \param prefabEntity Prefab entity or exact pair record to instantiate.
				//! \return Temporary entity filled with the spawned root instance after commit().
				//! \warning The returned entity is not usable until commit(). Prefab children are not
				//!          exposed as temporaries; look them up with World::find_prefab_instance after commit.
				GAIA_NODISCARD Entity instantiate(Entity prefabEntity) {
					return instantiate(prefabEntity, EntityBad);
				}

				//! Requests a prefab to be instantiated as a normal entity parented under \a parentInstance.
				//! Commit replays through World::instantiate. Pair(Parent, parentInstance) is attached to the
				//! spawned root. Non-prefab sources fall back to a parented copy.
				//! Exact pair records are a valid source.
				//! \param prefabEntity Prefab entity or exact pair record to instantiate.
				//! \param parentInstance Entity receiving the spawned root through Parent, or EntityBad for an
				//!                      unparented root.
				//! \return Temporary entity filled with the spawned root instance after commit().
				//! \warning The returned entity is not usable until commit(). Prefab children are not
				//!          exposed as temporaries; look them up with World::find_prefab_instance after commit.
				GAIA_NODISCARD Entity instantiate(Entity prefabEntity, Entity parentInstance) {
					core::lock_scope lock(m_acc);

					Entity temp = add_temp();
					push_op({OpType::INSTANTIATE_ENTITY, 0, temp, prefabEntity, parentInstance});
					return temp;
				}

				//! Requests \a count prefab instantiations.
				//! Optimizing buffers group matching records through World::instantiate_n; plain buffers replay each instance.
				//! \param prefabEntity Prefab entity to instantiate.
				//! \param count Number of root instances to spawn. Zero is a no-op.
				void instantiate_n(Entity prefabEntity, uint32_t count) {
					instantiate_n(prefabEntity, EntityBad, count);
				}

				//! Requests \a count prefab instantiations parented under \a parentInstance.
				//! \param prefabEntity Prefab entity to instantiate.
				//! \param parentInstance Entity receiving each spawned root through Parent.
				//! \param count Number of root instances to spawn. Zero is a no-op.
				void instantiate_n(Entity prefabEntity, Entity parentInstance, uint32_t count) {
					if (count == 0U)
						return;

					core::lock_scope lock(m_acc);
					m_ops.reserve(m_ops.size() + count);
					GAIA_FOR(count) {
						const Entity temp = add_temp();
						push_op({OpType::INSTANTIATE_ENTITY, 0, temp, prefabEntity, parentInstance});
					}
				}

				//! Requests \a count prefab instantiations and records per-instance commands.
				//! The callback runs immediately while recording and receives temporary entity handles,
				//! matching add and copy. CopyIter callbacks are World-only.
				//! \tparam Func Callback type. Must be invocable as void(Entity).
				//! \param prefabEntity Prefab entity to instantiate.
				//! \param count Number of root instances to spawn. Zero is a no-op.
				//! \param func Functor invoked with each temporary root handle while recording.
				template <typename Func>
				void instantiate_n(Entity prefabEntity, uint32_t count, Func func) {
					instantiate_n(prefabEntity, EntityBad, count, func);
				}

				//! Requests \a count prefab instantiations parented under \a parentInstance and records
				//! per-instance commands.
				//! The callback runs immediately while recording and receives temporary entity handles,
				//! matching add and copy. CopyIter callbacks are World-only.
				//! \tparam Func Callback type. Must be invocable as void(Entity).
				//! \param prefabEntity Prefab entity to instantiate.
				//! \param parentInstance Entity receiving each spawned root through Parent, or EntityBad.
				//! \param count Number of root instances to spawn. Zero is a no-op.
				//! \param func Functor invoked with each temporary root handle while recording.
				template <typename Func>
				void instantiate_n(Entity prefabEntity, Entity parentInstance, uint32_t count, Func func) {
					static_assert(
							std::is_invocable_v<Func, Entity>,
							"Command-buffer instantiate_n callbacks receive temporary Entity handles");
					if (count == 0U)
						return;

					GAIA_FOR(count) {
						const Entity temp = instantiate(prefabEntity, parentInstance);
						func(temp);
					}
				}

				//! Requests a component \a T to be added to \a entity.
				//! \tparam T Component type.
				//! \param entity Destination entity.
				//! \warning Component \a T should be registered in the world before calling this function while
				//!          the world is locked for iteration. Registering a new component type is a structural change.
				template <typename T>
				void add(Entity entity) {
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					// Make sure the component is registered
					const auto& item = comp_cache_add<T>(m_world);

					push_op({OpType::ADD_COMPONENT, 0, entity, item.entity});
				}

				//! Requests an entity \a other to be added to entity \a entity.
				//! \param entity Destination entity.
				//! \param other Entity to add to \a entity.
				void add(Entity entity, Entity other) {
					core::lock_scope lock(m_acc);

					if (other.pair()) {
						push_op({OpType::ADD_COMPONENT, 0, entity, m_world.get(other.id()), m_world.get(other.gen())});
						return;
					}

					push_op({OpType::ADD_COMPONENT, 0, entity, other});
				}

				//! Requests a relationship pair to be added to entity \a entity.
				//! \param entity Destination entity.
				//! \param pair Relationship pair to add to \a entity.
				void add(Entity entity, const Pair& pair) {
					core::lock_scope lock(m_acc);

					push_op({OpType::ADD_COMPONENT, 0, entity, pair.first(), pair.second()});
				}

				//! Requests a component identified by \a object to be added to \a entity. Also sets its value.
				//! \tparam T Payload type stored on \a object.
				//! \param entity Destination entity or exact pair record.
				//! \param object Component entity or exact relationship pair.
				//! \param value Payload value.
				//! \warning Component \a T should be registered in the world before calling this function while
				//!          the world is locked for iteration. Registering a new component type is a structural change.
				//!          If used in concurrent environment, race conditions may occur otherwise.
				template <typename T>
				void add(Entity entity, Entity object, T&& value) {
					static_assert(core::is_raw_v<T>);
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					Entity other = object;
					Entity pairTarget = EntityBad;
					if (object.pair()) {
						other = m_world.get(object.id());
						pairTarget = m_world.get(object.gen());
					}

					const auto& item = comp_cache_add<T>(m_world);
					const auto pos = m_data.tell();
					auto serializer = ser::make_serializer(m_data);
					save_value(serializer, item, value);
					push_op({OpType::ADD_COMPONENT_DATA, pos, entity, other, pairTarget});
				}

				//! Requests a relationship pair to be added to \a entity. Also sets its payload.
				//! \tparam T Payload type stored on \a pair.
				//! \param entity Destination entity or exact pair record.
				//! \param pair Relationship pair to attach.
				//! \param value Payload value.
				//! \warning Component \a T should be registered in the world before calling this function while
				//!          the world is locked for iteration. Registering a new component type is a structural change.
				//!          If used in concurrent environment, race conditions may occur otherwise.
				template <typename T>
				void add(Entity entity, const Pair& pair, T&& value) {
					static_assert(core::is_raw_v<T>);
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					const auto& item = comp_cache_add<T>(m_world);
					const auto pos = m_data.tell();
					auto serializer = ser::make_serializer(m_data);
					save_value(serializer, item, value);
					push_op({OpType::ADD_COMPONENT_DATA, pos, entity, pair.first(), pair.second()});
				}

				//! Requests a component \a T to be added to entity. Also sets its value.
				//! \tparam T Component type.
				//! \param entity Destination entity.
				//! \param value Component value.
				//! \warning Component \a T should be registered in the world before calling this function while
				//!          the world is locked for iteration. Registering a new component type is a structural change.
				//!          If used in concurrent environment, race conditions may occur otherwise.
				template <typename T, std::enable_if_t<!is_pair<core::rem_cvref_t<T>>::value, int> = 0>
				void add(Entity entity, T&& value) {
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					// Make sure the component is registered
					const auto& item = comp_cache_add<T>(m_world);

					const auto pos = m_data.tell();
					auto serializer = ser::make_serializer(m_data);
					save_value(serializer, item, value);
					push_op({OpType::ADD_COMPONENT_DATA, pos, entity, item.entity});
				}

				//! Requests component data to be set to given values for a given entity.
				//! \tparam T Component type.
				//! \param entity Destination entity.
				//! \param value Component value.
				//! \warning Component \a T must be registered in the world before calling this function.
				//!          Calling set without a previous add of the component doesn't make sense.
				template <typename T>
				void set(Entity entity, T&& value) {
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					// Make sure the component is registered
					const auto& item = comp_cache(m_world).template get<T>();

					const auto pos = m_data.tell();
					auto serializer = ser::make_serializer(m_data);
					save_value(serializer, item, value);
					push_op({OpType::SET_COMPONENT, pos, entity, item.entity});
				}

				//! Requests component data identified by \a object to be set on \a entity.
				//! \tparam T Payload type stored on \a object.
				//! \param entity Destination entity or exact pair record.
				//! \param object Component entity or exact relationship pair.
				//! \param value Payload value.
				//! \warning Component \a T must be registered in the world before calling this function.
				//!          Calling set without a previous add of the component doesn't make sense.
				template <typename T>
				void set(Entity entity, Entity object, T&& value) {
					static_assert(core::is_raw_v<T>);
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					Entity other = object;
					Entity pairTarget = EntityBad;
					if (object.pair()) {
						other = m_world.get(object.id());
						pairTarget = m_world.get(object.gen());
					}

					const auto& item = comp_cache(m_world).template get<T>();
					const auto pos = m_data.tell();
					auto serializer = ser::make_serializer(m_data);
					save_value(serializer, item, value);
					push_op({OpType::SET_COMPONENT, pos, entity, other, pairTarget});
				}

				//! Requests relationship payload identified by \a pair to be set on \a entity.
				//! \tparam T Payload type stored on \a pair.
				//! \param entity Destination entity or exact pair record.
				//! \param pair Relationship pair whose payload is written.
				//! \param value Payload value.
				//! \warning Component \a T must be registered in the world before calling this function.
				//!          Calling set without a previous add of the component doesn't make sense.
				template <typename T>
				void set(Entity entity, const Pair& pair, T&& value) {
					static_assert(core::is_raw_v<T>);
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					const auto& item = comp_cache(m_world).template get<T>();
					const auto pos = m_data.tell();
					auto serializer = ser::make_serializer(m_data);
					save_value(serializer, item, value);
					push_op({OpType::SET_COMPONENT, pos, entity, pair.first(), pair.second()});
				}

				//! Requests an existing \a entity to be removed.
				//! \param entity Entity to remove.
				void del(Entity entity) {
					core::lock_scope lock(m_acc);

					push_op({OpType::DEL_ENTITY, 0, entity, EntityBad});
				}

				//! Requests removal of component \a T from \a entity.
				//! \tparam T Component type.
				//! \param entity Source entity.
				//! \warning Component \a T must be registered in the world before calling this function.
				//!          Calling del without a previous add of the component doesn't make sense.
				template <typename T>
				void del(Entity entity) {
					verify_comp<T>();
					core::lock_scope lock(m_acc);

					// Make sure the component is registered
					const auto& item = comp_cache(m_world).template get<T>();

					push_op({OpType::DEL_COMPONENT, 0, entity, item.entity});
				}

				//! Requests removal of entity \a object from entity \a entity.
				//! \param entity Source entity.
				//! \param object Entity to remove.
				void del(Entity entity, Entity object) {
					core::lock_scope lock(m_acc);

					if (object.pair()) {
						push_op({OpType::DEL_COMPONENT, 0, entity, m_world.get(object.id()), m_world.get(object.gen())});
						return;
					}

					push_op({OpType::DEL_COMPONENT, 0, entity, object});
				}

				//! Requests removal of a relationship pair from entity \a entity.
				//! \param entity Source entity.
				//! \param pair Relationship pair to remove from \a entity.
				void del(Entity entity, const Pair& pair) {
					core::lock_scope lock(m_acc);

					push_op({OpType::DEL_COMPONENT, 0, entity, pair.first(), pair.second()});
				}

			private:
				//! \cond INTERNAL
				//! Serializes a standalone payload without interpreting it as chunk storage.
				//! \tparam T Payload type, deduced without reference or const qualification.
				//! \param serializer Destination command stream.
				//! \param item Component metadata for ordinary storage serialization.
				//! \param value Standalone C++ component value.
				template <typename T>
				static void save_value(ser::serializer& serializer, const ComponentCacheItem& item, const T& value) {
					if constexpr (mem::is_soa_layout_v<T>) {
#if GAIA_ASSERT_ENABLED
						serializer.check(value);
#endif
						serializer.save(value);
					} else {
						item.save(serializer, &value, 0, 1, 1);
					}
				}

				//! Returns true if the op modifies a relationship between entities (e.g. adds or removes a component).
				//! \param t Operation type.
				//! \return True when \a t is a component add, set, or delete.
				GAIA_NODISCARD bool is_rel(OpType t) const {
					return (uint32_t)t >= (uint32_t)OpType::ADD_COMPONENT;
				}

				//! Returns true if an entity is a temporary one.
				//! \param e Entity to test.
				//! \return True when \a e was allocated by this command buffer.
				GAIA_NODISCARD bool is_tmp(Entity e) const {
					return e.data.tmp != 0;
				}

				//! Maps a temporary entity to a real one, or returns the real one immediately.
				//! \param e Entity to resolve.
				//! \return Real entity, or EntityBad when a temporary cannot be mapped.
				GAIA_NODISCARD Entity resolve(Entity e) const {
					if (!is_tmp(e))
						return e;

					const auto ti = e.id();
					if (ti < m_temp2real.size())
						return m_temp2real[ti];

					return EntityBad;
				}

				//! Resolves an operation's component or pair identifier.
				//! \param op Operation whose component or pair endpoints are resolved.
				//! \return Resolved component or pair identifier, or EntityBad when a temporary endpoint cannot be resolved.
				GAIA_NODISCARD Entity resolve_object(const Op& op) const {
					if (op.pairTarget == EntityBad)
						return resolve(op.other);

					const auto relation = resolve(op.other);
					const auto target = resolve(op.pairTarget);
					if (relation == EntityBad || target == EntityBad)
						return EntityBad;

					return (Entity)Pair(relation, target);
				}

				//! Direct-hashed lookup key grouping INSTANTIATE_ENTITY operations by (prefab, parent).
				struct InstantiateGroupKey {
					//! Direct hash type used for instantiate group lookups.
					using LookupHash = core::direct_hash_key<uint64_t>;
					//! Marks this key as a direct hash key for cnt::map.
					static constexpr bool IsDirectHashKey = true;

					//! Prefab entity recorded in Op::other.
					Entity prefab = EntityBad;
					//! Optional parent entity recorded in Op::pairTarget.
					Entity parent = EntityBad;
					//! Precomputed combined hash of \a prefab and \a parent.
					LookupHash hashVal{};

					InstantiateGroupKey() = default;
					//! Constructs a grouping key for (\a p, \a par).
					//! \param p Prefab entity.
					//! \param par Parent entity or EntityBad.
					InstantiateGroupKey(Entity p, Entity par):
							prefab(p), parent(par),
							hashVal{core::hash_combine(core::calculate_hash64(p.value()), core::calculate_hash64(par.value()))} {}

					//! Returns the precomputed hash value.
					//! \return Combined hash value.
					GAIA_NODISCARD size_t hash() const {
						return (size_t)hashVal.hash;
					}

					//! Compares two grouping keys for equality.
					//! \param other Key to compare against.
					//! \return True when both prefab and parent match.
					GAIA_NODISCARD bool operator==(const InstantiateGroupKey& other) const {
						if GAIA_LIKELY (hashVal != other.hashVal)
							return false;
						return prefab == other.prefab && parent == other.parent;
					}
				};

				//! Allocates real entities for one instantiate group linked through \a nextSameInst.
				//! Matching means the same prefab and parent keys. Results are replayed through
				//! World::instantiate / instantiate_n so Prefab, Is, and child-hierarchy rules stay identical.
				//! \param firstIdx Index of the first INSTANTIATE_ENTITY operation in the group.
				//! \param opIdxStart Start index of the current commit slice.
				//! \param nextSameInst Per-slice intrusive next links connecting operations with identical (prefab, parent).
				void allocate_instantiate_group(
						uint32_t firstIdx, uint32_t opIdxStart, const cnt::darray<uint32_t>& nextSameInst) {
					const Op& first = m_ops[firstIdx];
					const Entity prefab = resolve(first.other);
					if (prefab == EntityBad)
						return;

					Entity parent = EntityBad;
					if (first.pairTarget != EntityBad) {
						parent = resolve(first.pairTarget);
						if (parent == EntityBad)
							return;
					}

					cnt::darray_ext<uint32_t, 16> tempIds;
					for (uint32_t j = firstIdx; j != UINT32_MAX; j = nextSameInst[j - opIdxStart]) {
						const Op& op = m_ops[j];
						if (!is_tmp(op.target))
							continue;

						const uint32_t ti = op.target.id();
						if (ti >= m_temp2real.size() || m_temp2real[ti] != EntityBad || is_canceled_temp(ti))
							continue;

						tempIds.push_back(ti);
					}

					if (tempIds.empty())
						return;

					if (tempIds.size() == 1) {
						m_temp2real[tempIds[0]] =
								parent == EntityBad ? m_world.instantiate(prefab) : m_world.instantiate(prefab, parent);
						return;
					}

					uint32_t mapped = 0;
					auto mapRoot = [&](Entity instance) {
						GAIA_ASSERT(mapped < tempIds.size());
						m_temp2real[tempIds[mapped++]] = instance;
					};
					if (parent == EntityBad)
						m_world.instantiate_n(prefab, tempIds.size(), mapRoot);
					else
						m_world.instantiate_n(prefab, parent, tempIds.size(), mapRoot);
					GAIA_ASSERT(mapped == tempIds.size());
				}

				//! Replays a component or relationship pair addition.
				//! \param target Entity receiving the component or pair.
				//! \param object Resolved component or pair identifier.
				void replay_add(Entity target, Entity object) {
					if (object.pair()) {
						World::EntityBuilder(m_world, target).add(Pair(m_world.get(object.id()), m_world.get(object.gen())));
						return;
					}

					const auto* pItem = m_world.comp_cache().find(object);
					if (pItem != nullptr) {
						const auto mode = m_world.sparse_storage_mode(object);
						if (mode != World::SparseStorageMode::None) {
							(void)m_world.add_sparse_component_inter(target, object, mode, [&]() {
								auto& store = m_world.sparse_component_store_erased_mut(object, *pItem);
								(void)store.func_add(store.pStore, target);
							});
							return;
						}
					}

					World::EntityBuilder(m_world, target).add(object);
				}

				//! Replays a component or relationship pair removal.
				//! \param target Entity losing the component or pair.
				//! \param object Resolved component or pair identifier.
				void replay_del(Entity target, Entity object) {
					if (object.pair())
						m_world.del(target, Pair(m_world.get(object.id()), m_world.get(object.gen())));
					else
						m_world.del(target, object);
				}

				//! Loads serialized component data into a base slot provided by a derived column.
				//! Out of line so direct column loads in replay_data() keep the plain base-pointer path.
				//! \tparam Reset Initialize a new lifetime in existing trivially destructible storage.
				//! \tparam TSerializer Serializer type reading from the command buffer.
				//! \param pChunk Chunk storing the derived column.
				//! \param row Entity row within \a pChunk.
				//! \param object Base component id being loaded.
				//! \param item Component cache item describing the base payload.
				//! \param serializer Serializer positioned at the payload bytes.
				//! \return True when the derived column existed and received the payload. False otherwise.
				template <bool Reset, typename TSerializer>
				GAIA_NOINLINE static bool replay_data_base(
						Chunk* pChunk, uint16_t row, Entity object, const ComponentCacheItem& item, TSerializer& serializer) {
					const auto compIdx = pChunk->base_comp_idx(object);
					GAIA_ASSERT(compIdx != BadIndex);
					if (compIdx == BadIndex)
						return false;
					if constexpr (Reset)
						pChunk->call_ctor(row, compIdx, item);
					if (item.comp.soa() != 0) {
						auto* pComponentData = (void*)pChunk->comp_ptr_mut(compIdx);
						item.load(serializer, pComponentData, row, row + 1, pChunk->capacity());
					} else {
						// Derived columns are wider than the base item, so advance by column stride before loading one element
						auto* pComponentData = (void*)pChunk->comp_ptr_mut(compIdx, row);
						item.load(serializer, pComponentData, 0, 1, 1);
					}
					return true;
				}

				//! Replays serialized component data into table or sparse storage.
				//! \tparam Reset Initialize a new lifetime in existing trivially destructible storage.
				//! \param target Entity receiving the payload.
				//! \param object Component id whose payload is restored.
				//! \param dataPos Serialized payload offset in the command-buffer data stream.
				//! \param finishWrite Whether to publish changed state and `OnSet` after loading.
				template <bool Reset = false>
				void replay_data(Entity target, Entity object, uint32_t dataPos, bool finishWrite = true) {
					auto serializer = ser::make_serializer(m_data);
					serializer.seek(dataPos);
					const auto* pItem =
							object.pair() ? m_world.comp_cache().find_pair_payload(object) : m_world.comp_cache().find(object);
					GAIA_ASSERT(pItem != nullptr);
					if (pItem == nullptr)
						return;
					const auto& item = *pItem;

					if (m_world.component_uses_sparse_storage(object)) {
						const auto payload = m_world.mut_raw(target, object);
						GAIA_ASSERT(payload.valid());
						if (!payload.valid())
							return;
						if constexpr (Reset) {
							if (item.func_ctor != nullptr)
								item.func_ctor(payload.data, 1);
						}
						item.load(serializer, payload.data, 0, 1, 1);
						if (finishWrite)
							m_world.finish_write(target, object);
						return;
					}

					const auto& ec = target.pair() ? m_world.fetch(target) : m_world.m_recs.entities[target.id()];
					const auto row = ec.row;
					const auto compIdx = ec.pChunk->comp_idx_stored(object);
					if GAIA_LIKELY (compIdx != BadIndex) {
						if constexpr (Reset)
							ec.pChunk->call_ctor(row, compIdx, item);
						auto* pComponentData = (void*)ec.pChunk->comp_ptr_mut(compIdx);
						item.load(serializer, pComponentData, row, row + 1, ec.pChunk->capacity());
					} else if (!replay_data_base<Reset>(ec.pChunk, row, object, item, serializer)) {
						return;
					}
					if (finishWrite)
						m_world.finish_write(target, object);
				}

				//! Replays a component add whose serialized payload must be initialized before add notification.
				//! \param target Entity receiving the component.
				//! \param object Component id being added.
				//! \param dataPos Serialized payload offset in the command-buffer data stream.
				//! \return True when \a object was newly attached and initialized. False otherwise.
				bool replay_add_data(Entity target, Entity object, uint32_t dataPos) {
					const auto* pItem =
							object.pair() ? m_world.comp_cache().find_pair_payload(object) : m_world.comp_cache().find(object);
					GAIA_ASSERT(pItem != nullptr);
					if (pItem == nullptr)
						return false;
					const auto& item = *pItem;
					if (gaia::ecs::component_uses_sparse_storage(item.comp)) {
						const auto mode = m_world.sparse_storage_mode(object);
						GAIA_ASSERT(mode != World::SparseStorageMode::None);
						return m_world.add_sparse_component_inter(target, object, mode, [&]() {
							auto& store = m_world.sparse_component_store_erased_mut(object, item);
							auto* pPayload = store.func_add(store.pStore, target);

							auto serializer = ser::make_serializer(m_data);
							serializer.seek(dataPos);
							item.load(serializer, pPayload, 0, 1, 1);
						});
					}

					World::EntityBuilder builder(m_world, target);
#if GAIA_OBSERVERS_ENABLED
					if GAIA_UNLIKELY (m_world.m_observers.has_diff_on_add_observers()) {
						if (m_world.add_init_with_diff_observers(builder, target, object, [&]() {
									replay_data(target, object, dataPos, false);
								}))
							return true;
						const auto& ec = m_world.fetch(target);
						if (ec.pChunk->find_comp_idx(object) != BadIndex)
							replay_data(target, object, dataPos, true);
						return false;
					}
#endif
#if GAIA_ENABLE_ADD_DEL_HOOKS || GAIA_OBSERVERS_ENABLED
					const auto* pSrcArchetype = builder.m_pArchetypeSrc;
#endif
					const bool added = builder.add_inter_init(object);
					builder.commit();
					if (!added) {
						const auto& ec = m_world.fetch(target);
						if (ec.pChunk->find_comp_idx(object) != BadIndex)
							replay_data(target, object, dataPos, true);
						return false;
					}
					replay_data(target, object, dataPos, false);
#if GAIA_ENABLE_ADD_DEL_HOOKS || GAIA_OBSERVERS_ENABLED
					if GAIA_LIKELY (pSrcArchetype->base_index() == nullptr && builder.m_pArchetypeSrc->base_index() == nullptr)
						m_world.notify_add_single(target, object);
					else
						m_world.notify_add_single_with_bases(*pSrcArchetype, target, object);
#endif
					return true;
				}

				//! Replays one component operation through the normal World mutation paths.
				//! \param op Recorded operation.
				//! \param target Resolved entity being modified.
				//! \param object Resolved component or relationship pair.
				void replay_op(const Op& op, Entity target, Entity object) {
					switch (op.type) {
						case OpType::DEL_COMPONENT:
							replay_del(target, object);
							break;
						case OpType::ADD_COMPONENT:
							replay_add(target, object);
							break;
						case OpType::ADD_COMPONENT_DATA:
							replay_add_data(target, object, op.off);
							break;
						case OpType::SET_COMPONENT:
							replay_data(target, object, op.off);
							break;
						default:
							break;
					}
				}

				//! Accumulates one component operation into a group's lifetime mask and latest payload offset.
				//! \param op Recorded operation.
				//! \param mask Surviving operation bitmask for the current lifetime.
				//! \param dataPos Latest serialized payload offset in the current lifetime.
				static GAIA_FORCEINLINE void accumulate_component_op(const Op& op, uint8_t& mask, uint32_t& dataPos) {
					switch (op.type) {
						case OpType::ADD_COMPONENT:
							mask |= F_ADD;
							break;
						case OpType::ADD_COMPONENT_DATA:
							mask |= F_ADD_DATA;
							dataPos = op.off;
							break;
						case OpType::SET_COMPONENT:
							mask |= F_SET;
							dataPos = op.off;
							break;
						case OpType::DEL_COMPONENT:
							// A delete discards payloads from the preceding component lifetime.
							mask = F_DEL;
							break;
						default:
							break;
					}
				}

				//! Checks world-level policy and observer preconditions shared by command-buffer reduction paths.
				//! \return True when no global add/del policies or observers prevent collapsing component ops.
				GAIA_NODISCARD bool can_reduce_world_state() const {
					if (m_world.m_hasRequiresPolicy || m_world.m_hasCantCombinePolicy)
						return false;
#if GAIA_OBSERVERS_ENABLED
					if (m_world.m_observers.has_on_add_observers() || m_world.m_observers.has_on_del_observers())
						return false;
#endif
					return true;
				}

				//! Checks component lifecycle and hook preconditions shared by command-buffer reduction paths.
				//! \param pItem Component cache item, or nullptr for unregistered tag entities.
				//! \return True when the component has no lifecycle destructor, tag ctor, or hooks blocking reduction.
				GAIA_NODISCARD static bool can_reduce_component_item(const ComponentCacheItem* pItem) {
					if (pItem == nullptr)
						return true;
					// Tags with constructors need World's chunk-backed construction path.
					if (pItem->func_dtor != nullptr || (pItem->comp.size() == 0 && pItem->func_ctor != nullptr))
						return false;
#if GAIA_ENABLE_ADD_DEL_HOOKS
					if (pItem->hooks().func_add != nullptr || pItem->hooks().func_del != nullptr)
						return false;
#endif
#if GAIA_ENABLE_SET_HOOKS
					if (pItem->hooks().func_set != nullptr)
						return false;
#endif
					return true;
				}

				//! Reduces a deletion-containing group or replays policy-sensitive operations in order.
				//! Keeping this work out of line avoids inflating the add/set-only commit path.
				//! \param i First recorded operation in the group.
				//! \param j End of the group, exclusive.
				//! \param target Resolved entity being modified.
				//! \param object Resolved component or relationship pair.
				//! \param mask Operations surviving the last recorded delete.
				//! \param dataPos Last payload in the surviving lifetime.
				GAIA_NOINLINE void
				replay_merged(uint32_t i, uint32_t j, Entity target, Entity object, uint8_t mask, uint32_t dataPos) {
					// Reduce ordinary component lifetimes when intermediate mutations have no ECS side effects.
					bool canReduce = !object.pair() && object.id() > GAIA_ID(LastCoreComponent).id() &&
													 can_reduce_world_state() && !m_world.has_direct(object, Requires);
					if (canReduce) {
						const auto* pEc = m_world.try_live_record(target);
						// A base supplied by a derived column ignores bare deletes and cannot drop surrounding writes.
						if (pEc != nullptr && pEc->pArchetype != nullptr &&
								m_world.archetype_has_derived_provider(*pEc->pArchetype, object))
							canReduce = false;
					}
#if GAIA_OBSERVERS_ENABLED
					// A derived id also notifies OnSet observers of its bases, so those block the reduction too
					canReduce = canReduce && !(m_world.m_observers.has_on_set_observers() &&
																		 (m_world.m_observers.has_on_set_observers(object) ||
																			m_world.on_set_reaches_related(object)));
#endif
					const bool initial = canReduce && m_world.has_direct(target, object);
					const bool hasAdd = (mask & (F_ADD | F_ADD_DATA)) != 0;
					const auto* pItem = canReduce ? m_world.comp_cache().find(object) : nullptr;
					canReduce = canReduce && can_reduce_component_item(pItem);
					if (canReduce) {
						const bool hasData = (mask & (F_ADD_DATA | F_SET)) != 0;
						GAIA_ASSERT(!hasData || hasAdd);
						if (!hasAdd) {
							if (initial)
								replay_del(target, object);
						} else if (hasData) {
							if (initial)
								replay_data<true>(target, object, dataPos);
							else
								replay_add_data(target, object, dataPos);
						} else if (initial) {
							// Bare re-adds run their default constructor without moving the entity.
							if (pItem != nullptr && pItem->func_ctor != nullptr) {
								const auto payload = m_world.mut_raw(target, object);
								GAIA_ASSERT(payload.valid());
								pItem->func_ctor(payload.data, 1);
								m_world.finish_write(target, object);
							}
						} else {
							replay_add(target, object);
						}
						return;
					}

					bool addRejected = false;
					for (uint32_t k = i; k < j; ++k) {
						const Op& op = m_ops[k];
						// Merged groups may contain redundant deletes of an absent component,
						// or a set following a policy-rejected add.
						if (op.type == OpType::DEL_COMPONENT) {
							addRejected = false;
							if (m_world.has_direct(target, object))
								replay_op(op, target, object);
							continue;
						}
						if (op.type == OpType::ADD_COMPONENT) {
							replay_add(target, object);
							addRejected = !m_world.has_direct(target, object);
							continue;
						}
						if (op.type == OpType::ADD_COMPONENT_DATA) {
							addRejected = !replay_add_data(target, object, op.off) && !m_world.has_direct(target, object);
							continue;
						}
						if (op.type == OpType::SET_COMPONENT && addRejected)
							continue;
						replay_op(op, target, object);
					}
				}

				//! Batches independent table-component groups into one entity-builder commit.
				//! Preflights a contiguous eligible prefix before mutation; unsupported suffixes retain normal replay.
				//! \param p First operation for the target, advanced past applied groups on success.
				//! \param q End of the target's operations, exclusive.
				//! \param target Resolved entity being modified.
				//! \return True when at least two component groups were applied.
				GAIA_NOINLINE bool replay_batch(uint32_t& p, uint32_t q, Entity target) {
					if (target.pair() || !can_reduce_world_state())
						return false;
					struct Group {
						Entity object;
						uint32_t dataPos;
						uint8_t mask;
						bool initial;
					};
					cnt::sarray_ext<Group, ChunkHeader::MAX_COMPONENTS> groups;
					bool hasStructural = false;
					const Archetype* pArchetype = nullptr;
					uint32_t end = p;
					for (uint32_t i = p; i < q;) {
						// Allocation records were already applied, entity deletion remains deferred.
						if (m_ops[i].type < OpType::ADD_COMPONENT) {
							++i;
							continue;
						}
						if (m_ops[i].pairTarget != EntityBad || groups.size() == groups.capacity())
							break;
						const Entity object = resolve_object(m_ops[i]);
						if (object == EntityBad || object.pair() || object.id() <= GAIA_ID(LastCoreComponent).id())
							break;
						const auto* pItem = m_world.comp_cache().find(object);
						if ((pItem != nullptr && pItem->comp.storage_type() == DataStorageType::Sparse) ||
								!can_reduce_component_item(pItem))
							break;
						// Inheritance-related components can alias and depend on recorded operation order across ids,
						// so replay them sequentially instead of flattening into one EntityBuilder batch.
						if GAIA_UNLIKELY (m_world.on_set_reaches_related(object))
							break;
#if GAIA_OBSERVERS_ENABLED
						if (m_world.m_observers.has_on_set_observers() && m_world.m_observers.has_on_set_observers(object))
							break;
#endif
						if (m_world.component_is_non_fragmenting(object))
							break;
						if (pArchetype == nullptr)
							pArchetype = m_world.fetch(target).pArchetype;
						Group group{object, 0, 0, pArchetype->has_stored(object)};
						GAIA_ASSERT(pArchetype->has(object) == group.initial);
						const Entity key = m_ops[i].other;
						do {
							accumulate_component_op(m_ops[i], group.mask, group.dataPos);
							++i;
						} while (i < q && m_ops[i].other == key && m_ops[i].pairTarget == EntityBad);
						if ((group.mask & F_DEL) != 0 && m_world.has_direct(object, Requires))
							break;
						const bool hasAdd = (group.mask & (F_ADD | F_ADD_DATA)) != 0;
						hasStructural |= hasAdd ? !group.initial : ((group.mask & F_DEL) != 0 && group.initial);
						groups.push_back(group);
						end = i;
					}
					if (groups.size() < 2)
						return false;

					if (hasStructural) {
						World::EntityBuilder builder(m_world, target);
						for (const auto& group: groups) {
							const bool hasAdd = (group.mask & (F_ADD | F_ADD_DATA)) != 0;
							if (hasAdd && !group.initial)
								builder.add_inter_init(group.object);
							else if (!hasAdd && (group.mask & F_DEL) != 0 && group.initial)
								builder.del_inter(group.object);
						}
						builder.commit();
					}

					// Restore surviving payloads only after the destination storage is available.
					for (const auto& group: groups) {
						const bool hasAdd = (group.mask & (F_ADD | F_ADD_DATA)) != 0;
						const bool hasDel = (group.mask & F_DEL) != 0;
						if (hasDel && !hasAdd) {
							GAIA_ASSERT((group.mask & F_SET) == 0);
							continue;
						}
						if ((group.mask & (F_ADD_DATA | F_SET)) != 0) {
							if (hasDel && group.initial)
								replay_data<true>(target, group.object, group.dataPos);
							else
								replay_data(target, group.object, group.dataPos, !hasAdd || (group.mask & F_SET) != 0);
						} else if (hasDel && group.initial) {
							const auto* pItem = m_world.comp_cache().find(group.object);
							if (pItem != nullptr && pItem->func_ctor != nullptr) {
								const auto& ec = m_world.fetch(target);
								ec.pChunk->call_ctor(ec.row, ec.pChunk->comp_idx_any(group.object), *pItem);
								m_world.finish_write(target, group.object);
							}
						}
					}
					p = end;
					return true;
				}

				//! Returns true if a temporary entity was created and then destroyed within the same command buffer,
				//! meaning all its operations cancel out and it should be completely ignored during commit.
				//! \param idx Temporary entity index.
				//! \return True when the temporary can be discarded.
				GAIA_NODISCARD bool is_canceled_temp(uint32_t idx) const {
					const uint32_t base = idx * 2;
					if (base + 1 >= m_tmpFlags.size())
						return false;

					const bool destroy = m_tmpFlags.test(base);
					const bool usedOther = m_tmpFlags.test(base + 1);

					// If deleted in this batch and not referenced by others, cancel entirely
					return destroy && !usedOther;
				}

				//! Create a temporary entity.
				//! \return Temporary entity handle valid until commit.
				GAIA_NODISCARD Entity add_temp() {
					m_temp2real.push_back(EntityBad);
					Entity tmp(m_nextTemp++, 0, true, false);
					// Use the unused flag to mark temporary entities
					tmp.data.tmp = 1;
					return tmp;
				}

				//! Returns the per-target sort bucket for \a op.
				//! Bucket 0 contains ordinary non-pair operations sorted by id.
				//! Bucket 1 contains inheritance-related component operations, kept in recorded order.
				//! Bucket 2 contains pair operations, kept in recorded order.
				//! \param op Operation to classify.
				//! \return Bucket index in `[0, 2]`.
				GAIA_NODISCARD uint8_t op_sort_bucket(const Op& op) const {
					if (op.pairTarget != EntityBad)
						return 2;
					if (is_rel(op.type) && !is_tmp(op.other) && m_world.on_set_reaches_related(op.other))
						return 1;
					return 0;
				}

				//! Compares operation grouping buckets without considering insertion order.
				//! \param a Left operation.
				//! \param b Right operation.
				//! \return True when the grouping bucket of \p a sorts before the grouping bucket of \p b.
				GAIA_NODISCARD bool less_op_key(const Op& a, const Op& b) const {
					if (a.target != b.target)
						return a.target < b.target;

					const uint8_t bucketA = op_sort_bucket(a);
					const uint8_t bucketB = op_sort_bucket(b);
					if (bucketA != bucketB)
						return bucketA < bucketB;
					if (bucketA != 0)
						return false;

					if (a.other != b.other)
						return a.other < b.other;
					return false;
				}

				//! Verifies if sorting is necessary after a given operation is added.
				//! \param op Operation about to be appended.
				void check_sort(const Op& op) {
					if (!m_ops.empty() && less_op_key(op, m_ops.back()))
						m_needsSort = true;
				}

				//! Pushes an operation to the operation buffer.
				//! \param op Operation to append.
				void push_op(Op&& op) {
					if constexpr (Optimize) {
						op.order = m_ops.size();
						check_sort(op);
					}
					m_ops.push_back(GAIA_MOV(op));
				}

				//! Replays a half-open slice of requests in insertion order without sorting, cancellation or batching.
				void replay_plain_range(uint32_t opIdxStart, uint32_t opIdxEnd) {
					for (uint32_t idx = opIdxStart; idx < opIdxEnd; ++idx) {
						const Op& op = m_ops[idx];
						switch (op.type) {
							case OpType::ADD_ENTITY:
								m_temp2real[op.target.id()] = m_world.add();
								break;
							case OpType::CPY_ENTITY:
								m_temp2real[op.target.id()] = m_world.copy(resolve(op.other));
								break;
							case OpType::INSTANTIATE_ENTITY:
								m_temp2real[op.target.id()] = op.pairTarget == EntityBad ?
										m_world.instantiate(resolve(op.other)) :
										m_world.instantiate(resolve(op.other), resolve(op.pairTarget));
								break;
							case OpType::DEL_ENTITY:
								m_world.del(resolve(op.target));
								break;
							default:
								replay_op(op, resolve(op.target), resolve_object(op));
								break;
						}
					}
				}

				//! Clears the internal buffers and effectively resets the object to its default state.
				void clear() {
					m_ops.clear();
					m_temp2real.clear();
					m_tmpFlags.reset();
					m_nextTemp = 0;
					m_data.reset();

					m_needsSort = false;
				}
				//! \endcond

			public:
				//! Returns the number of currently recorded operations.
				//! \return Queued operation count.
				GAIA_NODISCARD uint32_t op_cnt() const {
					return (uint32_t)m_ops.size();
				}

				//! Returns the number of currently allocated temporary entities.
				//! \return Temporary entity count.
				GAIA_NODISCARD uint32_t temp_cnt() const {
					return m_nextTemp;
				}

				//! Clears all recorded operations and temporary entities without committing them.
				void clear_buffer() {
					core::lock_scope lock(m_acc);
					clear();
				}

				//! Commits a single self-contained slice [slice.opIdxStart, slice.opIdxEnd) without clearing the buffer.
				//! Call clear_buffer() after all slices have been committed.
				//! \param slice Operation and temporary-entity range produced by one batch.
				//! \warning Must be called on the coordinator thread while the World is unlocked.
				void commit_slice(CommandBufferSlice slice) {
					core::lock_scope lock(m_acc);
					if (slice.opIdxStart >= slice.opIdxEnd)
						return;
					GAIA_ASSERT(slice.opIdxEnd <= m_ops.size());

					GAIA_PROF_SCOPE(cmdbuf::commit_slice);

					if constexpr (!Optimize) {
						replay_plain_range(slice.opIdxStart, slice.opIdxEnd);
					} else {
						bool sliceNeedsSort = false;
						for (uint32_t i = slice.opIdxStart + 1; i < slice.opIdxEnd; ++i) {
							if (less_op_key(m_ops[i], m_ops[i - 1])) {
								sliceNeedsSort = true;
								break;
							}
						}
						commit_optimized_range(
								slice.opIdxStart, slice.opIdxEnd, slice.tempIdxEnd > slice.tempIdxStart, sliceNeedsSort);
					}
				}

				//! Commits all queued changes.
				//! Plain buffers replay every request in recorded order, including entity creation and deletion.
				//! In optimizing buffers, entity create, copy, and instantiate records are allocated first, then component
				//! operations are merged and replayed, then entity deletions are applied.
				//! Component groups containing a delete reduce in recorded order from initial membership.
				//! Independent table-component groups can share one entity-builder commit before payload replay.
				//! Observable or policy-sensitive groups replay through World. Groups with only adds
				//! and sets merge using the last payload. Relationship operations retain their order
				//! per entity and merge only consecutive requests for the same pair.
				//! Optimizing commit does not promise global replay order across entities and components.
				void commit() {
					CommandBuffer staged(m_world);
					{
						core::lock_scope lock(m_acc);
						if (m_ops.empty())
							return;

						staged.m_ops = GAIA_MOV(m_ops);
						staged.m_temp2real = GAIA_MOV(m_temp2real);
						staged.m_tmpFlags = GAIA_MOV(m_tmpFlags);
						staged.m_nextTemp = m_nextTemp;
						staged.m_needsSort = m_needsSort;
						staged.m_data = GAIA_MOV(m_data);

						m_nextTemp = 0;
						m_needsSort = false;
						m_data.reset();
					}

					GAIA_PROF_SCOPE(cmdbuf::commit);

					if constexpr (!Optimize)
						staged.replay_plain_range(0, (uint32_t)staged.m_ops.size());
					else
						staged.commit_optimized_range(0, (uint32_t)staged.m_ops.size(), staged.m_nextTemp > 0, staged.m_needsSort);

					staged.clear();
					{
						core::lock_scope lock(m_acc);
						if (m_ops.empty()) {
							m_ops = GAIA_MOV(staged.m_ops);
							m_temp2real = GAIA_MOV(staged.m_temp2real);
							m_tmpFlags = GAIA_MOV(staged.m_tmpFlags);
							m_data = GAIA_MOV(staged.m_data);
						}
					}
				}

			private:
				//! Replays queued operations in [opIdxStart, opIdxEnd) with entity allocation first, merged component
				//! operations next and entity deletions last. See commit() for the merging rules.
				void commit_optimized_range(uint32_t opIdxStart, uint32_t opIdxEnd, bool hasTemps, bool needsSort) {
					// Build flags + allocate entities
					if (hasTemps && m_nextTemp > 0) {
						GAIA_PROF_SCOPE(cmdbuf::alloc);

						// Bit layout for each temporary entity:
						// bit 0 -> marked for destruction (DEL_ENTITY recorded)
						// bit 1 -> used as a relation source / dependency (appeared as other/pairTarget in component ops)
						if (m_tmpFlags.size() < m_nextTemp * 2)
							m_tmpFlags.resize(m_nextTemp * 2);

						// Pre-map surviving temps for ADD/CPY/INSTANTIATE (avoid allocating canceled temps)
						if (m_temp2real.size() < m_nextTemp) {
							const auto from = m_temp2real.size();
							m_temp2real.resize(m_nextTemp);
							GAIA_FOR2(from, m_nextTemp) m_temp2real[i] = EntityBad;
						}

						// Build all flags for this slice
						bool hasInstantiate = false;
						for (uint32_t i = opIdxStart; i < opIdxEnd; ++i) {
							const Op& o = m_ops[i];
							if (o.type == OpType::INSTANTIATE_ENTITY)
								hasInstantiate = true;
							// Set flag bits
							if (is_tmp(o.target) && o.type == OpType::DEL_ENTITY)
								m_tmpFlags.set(o.target.id() * 2, true);

							if (is_tmp(o.other) && o.other.id() < m_nextTemp)
								m_tmpFlags.set((o.other.id() * 2) + 1, true);
							if (is_tmp(o.pairTarget) && o.pairTarget.id() < m_nextTemp)
								m_tmpFlags.set((o.pairTarget.id() * 2) + 1, true);
						}

						cnt::darray<uint32_t> nextSameInst;
						if (hasInstantiate) {
							const uint32_t sliceLen = opIdxEnd - opIdxStart;
							nextSameInst.resize(sliceLen, UINT32_MAX);
							cnt::map<InstantiateGroupKey, uint32_t> tailByKey;
							for (uint32_t i = opIdxStart; i < opIdxEnd; ++i) {
								const Op& o = m_ops[i];
								if (o.type != OpType::INSTANTIATE_ENTITY || !is_tmp(o.target))
									continue;
								const InstantiateGroupKey key(o.other, o.pairTarget);
								const auto res = tailByKey.try_emplace(key, i);
								if (!res.second) {
									nextSameInst[res.first->second - opIdxStart] = i;
									res.first->second = i;
								}
							}
						}

						// Allocate real entities for the surviving temporaries in this slice
						for (uint32_t i = opIdxStart; i < opIdxEnd; ++i) {
							const Op& o = m_ops[i];
							if (!is_tmp(o.target))
								continue;

							const uint32_t ti = o.target.id();
							if (is_canceled_temp(ti) || m_temp2real[ti] != EntityBad)
								continue;

							if (o.type == OpType::ADD_ENTITY) {
								m_temp2real[ti] = m_world.add();
							} else if (o.type == OpType::CPY_ENTITY) {
								const Entity src = resolve(o.other);
								if (src != EntityBad)
									m_temp2real[ti] = m_world.copy(src);
							} else if (o.type == OpType::INSTANTIATE_ENTITY) {
								allocate_instantiate_group(i, opIdxStart, nextSameInst);
							}
						}
					}

					// Sort by (target, other), reduce each component group, apply relations.
					// Preserve recorded order within each component group and each target's pair operations.
					if (needsSort) {
						GAIA_PROF_SCOPE(cmdbuf::sort);

						core::sort(m_ops.begin() + opIdxStart, m_ops.begin() + opIdxEnd, [this](const Op& a, const Op& b) {
							if (less_op_key(a, b))
								return true;
							if (less_op_key(b, a))
								return false;
							return a.order < b.order;
						});
					}

					// Replay batched operations
					Entity lastKey = EntityBad;
					Entity lastResolved = EntityBad;
					auto resolve_cached = [&](Entity e) {
						if (e == lastKey)
							return lastResolved;
						lastKey = e;
						return lastResolved = resolve(e);
					};

					cnt::darray_ext<Entity, 16> deleteTargets;
					{
						GAIA_PROF_SCOPE(cmdbuf::merges);
						for (uint32_t p = opIdxStart; p < opIdxEnd;) {
							GAIA_PROF_SCOPE(cmdbuf::merge);

							const Entity tgtKey = m_ops[p].target;

							const bool tgtIsTemp = is_tmp(tgtKey);
							const uint32_t ti = tgtIsTemp ? tgtKey.id() : 0u;
							const Entity tgtReal =
									tgtIsTemp ? (ti < m_temp2real.size() ? m_temp2real[ti] : EntityBad) : resolve_cached(tgtKey);

							// Range for this target
							uint32_t q = p;
							bool hasDelEntity = false;
							while (q < opIdxEnd && m_ops[q].target == tgtKey) {
								if (m_ops[q].type == OpType::DEL_ENTITY)
									hasDelEntity = true;
								++q;
							}

							// Skip canceled or non-existent temporary entities
							if (tgtReal == EntityBad) {
								p = q;
								continue;
							}
							if (tgtIsTemp && is_canceled_temp(ti)) {
								p = q;
								continue;
							}

							if GAIA_UNLIKELY (m_ops[p].other != m_ops[q - 1].other &&
									(m_ops[p].type != OpType::SET_COMPONENT || m_ops[q - 1].type != OpType::SET_COMPONENT) &&
									replay_batch(p, q, tgtReal) && p == q) {
								if (hasDelEntity)
									deleteTargets.push_back(tgtReal);
								p = q;
								continue;
							}

							// Emit relation groups.
							// Inside [p..q) range (same target), process groups by 'other'.
							// We perform per-component reduction.
							for (uint32_t i = p; i < q;) {
								const Entity othKey = m_ops[i].other;
								const Entity pairTargetKey = m_ops[i].pairTarget;
								const Entity othReal = resolve_object(m_ops[i]);

								// Group ops with same (target, other)
								uint32_t j = i + 1;
								while (j < q && m_ops[j].other == othKey && m_ops[j].pairTarget == pairTargetKey)
									++j;

								if (tgtReal != EntityBad) {
									const uint32_t groupSize = j - i;
									// Fast path - single op
									if (groupSize == 1) {
										replay_op(m_ops[i], tgtReal, othReal);
									}
									// Slow path: merge multiple ops
									else {
										uint8_t mask = 0;
										uint32_t dataPos = 0;

										for (uint32_t k = i; k < j; ++k)
											accumulate_component_op(m_ops[k], mask, dataPos);

										const bool hasAdd = mask & F_ADD;
										const bool hasAddData = mask & F_ADD_DATA;
										const bool hasSet = mask & F_SET;
										const bool hasDel = mask & F_DEL;

										// 1) DEL present: reduce the surviving component lifetime.
										// Replay in order when World policies or observable side effects require it.
										if (hasDel) {
											replay_merged(i, j, tgtReal, othReal, mask, dataPos);
										}
										// 2) ADD/ADD_WITH_DATA combined with SET: preserve OnSet/func_set/changed() and avoid
										//    spurious OnAdd when the entity already owns the component.
										else if ((hasAdd || hasAddData) && hasSet) {
											if (m_world.has_direct(tgtReal, othReal)) {
												replay_data(tgtReal, othReal, dataPos);
											} else if (replay_add_data(tgtReal, othReal, dataPos)) {
												m_world.finish_write(tgtReal, othReal);
											}
										}
										// 3) ADD_WITH_DATA only
										else if (hasAddData) {
											(void)replay_add_data(tgtReal, othReal, dataPos);
										}
										// 3) ADD only
										else if (hasAdd) {
											replay_add(tgtReal, othReal);
										}
										// 4) SET only
										else if (hasSet) {
											replay_data(tgtReal, othReal, dataPos);
										}
									}
								}

								// Advance to next component group
								i = j;
							}

							// Apply deletions after every relationship operation so sorting target groups cannot
							// invalidate an endpoint that a later group still needs to resolve.
							if (hasDelEntity)
								deleteTargets.push_back(tgtReal);

							// Advance to next target group
							p = q;
						}
					}
					for (auto entity: deleteTargets) {
						if (m_world.valid(entity))
							m_world.del(entity);
					}
				}
			};
		} // namespace detail

		//! Single-threaded command buffer.
		using CommandBufferST = detail::CommandBuffer<AccessContextST>;
		//! Multi-threaded command buffer serialized by a spin lock.
		using CommandBufferMT = detail::CommandBuffer<AccessContextMT>;
		//! Single-threaded command buffer replaying every request in recorded order without optimization.
		using CommandBufferPlainST = detail::CommandBuffer<AccessContextST, false>;
		//! Plain command buffer with recording and commit serialized by a spin lock.
		//! Recording order is lock acquisition order; competing threads have no predetermined order.
		using CommandBufferPlainMT = detail::CommandBuffer<AccessContextMT, false>;

		//! Creates a heap-allocated single-threaded command buffer.
		//! \param world World that receives the recorded operations on commit.
		//! \return Pointer to the new command buffer. Destroy it with cmd_buffer_destroy.
		inline CommandBufferST* cmd_buffer_st_create(World& world) {
			return new CommandBufferST(world);
		}
		//! Destroys a heap-allocated single-threaded command buffer.
		//! \param cmdBuffer Command buffer previously returned by cmd_buffer_st_create.
		inline void cmd_buffer_destroy(CommandBufferST& cmdBuffer) {
			delete &cmdBuffer;
		}
		//! Commits a single-threaded command buffer.
		//! \param cmdBuffer Command buffer to replay into the world.
		inline void cmd_buffer_commit(CommandBufferST& cmdBuffer) {
			cmdBuffer.commit();
		}
		//! Returns the number of queued operations in \a cmdBuffer.
		//! \param cmdBuffer Single-threaded command buffer to inspect.
		//! \return Number of recorded operations.
		inline uint32_t cmd_buffer_op_cnt(const CommandBufferST& cmdBuffer) {
			return cmdBuffer.op_cnt();
		}
		//! Returns the number of allocated temporary entities in \a cmdBuffer.
		//! \param cmdBuffer Single-threaded command buffer to inspect.
		//! \return Number of temporary entities allocated in the buffer.
		inline uint32_t cmd_buffer_temp_cnt(const CommandBufferST& cmdBuffer) {
			return cmdBuffer.temp_cnt();
		}
		//! Commits one self-contained slice from \a cmdBuffer without clearing the buffer.
		//! \param cmdBuffer Single-threaded command buffer holding the recorded commands.
		//! \param slice Half-open operation and temporary-entity slice to replay.
		inline void cmd_buffer_commit_slice(CommandBufferST& cmdBuffer, CommandBufferSlice slice) {
			cmdBuffer.commit_slice(slice);
		}
		//! Clears all queued operations from \a cmdBuffer after slice commits finish.
		//! \param cmdBuffer Single-threaded command buffer to clear.
		inline void cmd_buffer_clear(CommandBufferST& cmdBuffer) {
			cmdBuffer.clear_buffer();
		}

		//! Creates a heap-allocated multi-threaded command buffer.
		//! \param world World that receives the recorded operations on commit.
		//! \return Pointer to the new command buffer. Destroy it with cmd_buffer_destroy.
		inline CommandBufferMT* cmd_buffer_mt_create(World& world) {
			return new CommandBufferMT(world);
		}
		//! Destroys a heap-allocated multi-threaded command buffer.
		//! \param cmdBuffer Command buffer previously returned by cmd_buffer_mt_create.
		inline void cmd_buffer_destroy(CommandBufferMT& cmdBuffer) {
			delete &cmdBuffer;
		}
		//! Commits a multi-threaded command buffer.
		//! \param cmdBuffer Command buffer to replay into the world.
		inline void cmd_buffer_commit(CommandBufferMT& cmdBuffer) {
			cmdBuffer.commit();
		}
	} // namespace ecs
} // namespace gaia
