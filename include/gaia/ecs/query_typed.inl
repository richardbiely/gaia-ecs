#pragma once

#include "gaia/ecs/query_adapter_typed.inl"

namespace gaia {
	namespace ecs {
		namespace detail {
			//! \cond INTERNAL
			inline TypedQueryExecState build_typed_query_exec_state(
					World& world, const QueryInfo& queryInfo, const TypedQueryArgMeta* pMetas, uint32_t argCount) {
				TypedQueryExecState state{};
				QueryImpl::DirectChunkArgEvalDesc directChunkDescs[MAX_ITEMS_IN_QUERY]{};
				bool hasSparseArgs = false;
				state.argCount = argCount;
				GAIA_FOR(argCount) {
#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT(ChunkIterImpl::allows_term_access(queryInfo.ctx().data, pMetas[i].termId, false));
#endif
					state.argIds[i] = pMetas[i].termId;
					state.writeFlags[i] = pMetas[i].isWrite;
					state.sparseFlags[i] = pMetas[i].usesSparseStorage;
					state.fieldIndices[i] = 0xFF;
					if (!pMetas[i].isEntity) {
						state.srcEntities[i] = ChunkIterImpl::resolve_fixed_term_src(queryInfo.ctx().data, pMetas[i].termId);
						if (state.srcEntities[i] != EntityBad)
							state.hasFixedSrcTerms = true;
						else {
							bool hasDynamicSrc = false;
							for (const auto& term: queryInfo.ctx().data.terms_view()) {
								if (term.op == QueryOpKind::Not || term.id != pMetas[i].termId)
									continue;
								if (query_term_maps_to_current_archetype(term)) {
									state.fieldIndices[i] = term.fieldIndex;
									hasDynamicSrc = false;
									break;
								}
								if (term.src != EntityBad)
									hasDynamicSrc = true;
							}
							if (hasDynamicSrc)
								state.hasDynamicSrcTerms = true;
						}
					}
					if (pMetas[i].isWrite) {
						state.hasWriteArgs = true;
						if (state.firstWriteArg == MAX_ITEMS_IN_QUERY)
							state.firstWriteArg = (uint32_t)i;
					}
					state.needsInheritedArgIds =
							state.needsInheritedArgIds ||
							(!pMetas[i].isEntity && state.srcEntities[i] == EntityBad && state.fieldIndices[i] != 0xFF);
					hasSparseArgs = hasSparseArgs || pMetas[i].usesSparseStorage;
					directChunkDescs[i] = {pMetas[i].termId, pMetas[i].isEntity, pMetas[i].isPair, pMetas[i].usesSparseStorage};
				}

				state.hasSparseArgs = hasSparseArgs;
				state.canUseDirectChunkEval =
						!state.hasFixedSrcTerms && !state.hasDynamicSrcTerms &&
						QueryImpl::can_use_direct_chunk_term_eval_descs(world, queryInfo, directChunkDescs, argCount);
				state.canUseSparseChunkEval =
						!state.hasFixedSrcTerms && !state.hasDynamicSrcTerms && hasSparseArgs &&
						QueryImpl::can_use_sparse_chunk_term_eval_descs(world, queryInfo, directChunkDescs, argCount);
				if (state.needsInheritedArgIds)
					state.hasInheritedTerms = queryInfo.has_potential_inherited_id_terms();
				return state;
			}

#if GAIA_ECS_TEST_HOOKS
			template <typename Func>
			inline QueryImpl::QueryPlan QueryImpl::test_typed_plan(Func func) {
				auto& queryInfo = fetch();
				match_all(queryInfo);

				using InputArgs = decltype(core::func_args(&Func::operator()));
	#if GAIA_ASSERT_ENABLED
				GAIA_ASSERT(typed_query_args_match_query(queryInfo, InputArgs{}));
	#endif
				auto& world = *const_cast<World*>(queryInfo.world());
				TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
				const auto argCount = init_typed_query_arg_metas(metas, world, InputArgs{});
				const auto state = build_typed_query_exec_state(world, queryInfo, metas, argCount);
				(void)func;
				return prepare_query_plan(queryInfo, state);
			}

			inline QueryImpl::QueryPlan QueryImpl::test_iter_plan(Constraints constraints) {
				auto& queryInfo = fetch();
				match_all(queryInfo);
				return prepare_query_plan(queryInfo, constraints);
			}
#endif

			inline void finish_typed_chunk_state(
					World& world, Chunk* pChunk, uint16_t from, uint16_t to, const TypedQueryExecState& state);

			inline void finish_fixed_src_writes(World& world, const TypedQueryExecState& state, bool* pNonSrcWriteFlags);

			inline void finish_typed_iter_state(QueryImpl& query, Iter& it, const TypedQueryExecState& state);

			inline void noop_row_done(uint32_t) {}

			template <typename Func, typename ViewsTuple, typename... T>
			inline void invoke_typed_query_row_erased(
					void* pFunc, Iter& it, ViewsTuple& dataPointerTuple, uint32_t row, bool directLocalIndex);

			template <typename OnRowDone, typename... T>
			inline void run_typed_chunk_views(
					const QueryInfo* pQueryInfo, Iter& it, void* pFunc, bool directViews, OnRowDone&& onRowDone,
					void (*invokeDirectRow)(
							void*, Iter&, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>&, uint32_t, bool),
					void (*invokeMappedRow)(
							void*, Iter&, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>&, uint32_t,
							bool),
					core::func_type_list<T...>);

			template <typename Func, typename... T>
			inline void run_typed_chunk_direct_iter_fast_cb(QueryImpl&, Iter& it, void* pFunc, const TypedQueryExecState&);

			template <typename Func, typename... T>
			inline void
			run_typed_chunk_direct_iter_cb(QueryImpl& query, Iter& it, void* pFunc, const TypedQueryExecState& state);

			template <typename Func, typename... T>
			inline void run_typed_chunk_mapped_iter_cb(
					QueryImpl& query, const QueryInfo& queryInfo, Iter& it, void* pFunc, const TypedQueryExecState& state);

			template <typename Func, typename... T>
			inline void run_typed_sparse_chunk_rows(
					Chunk* pChunk, uint16_t from, uint16_t to, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...> types);

			template <typename Func, typename... T>
			GAIA_NODISCARD inline auto typed_run_direct_fast_chunk_ptr(core::func_type_list<T...>) {
				return &run_typed_chunk_direct_iter_fast_cb<Func, T...>;
			}

			template <typename Func, typename... T>
			GAIA_NODISCARD inline auto typed_run_direct_chunk_ptr(core::func_type_list<T...>) {
				return &run_typed_chunk_direct_iter_cb<Func, T...>;
			}

			template <typename Func, typename... T>
			GAIA_NODISCARD inline auto typed_run_mapped_chunk_ptr(core::func_type_list<T...>) {
				return &run_typed_chunk_mapped_iter_cb<Func, T...>;
			}

			template <typename Func, typename... T>
			inline void run_typed_sparse_plan_cb(
					QueryImpl& query, QueryInfo& queryInfo, const QueryImpl::QueryPlan& plan, void* pFunc,
					const TypedQueryExecState& state) {
				auto& func = *static_cast<Func*>(pFunc);
				if (plan.mode == QueryImpl::QueryPlanMode::EntitySeed) {
					query.run_query_on_sparse_entities_typed(queryInfo, state, func, core::func_type_list<T...>{});
					return;
				}

				GAIA_ASSERT(plan.mode == QueryImpl::QueryPlanMode::SparseDense);
				if ((plan.flags & QueryImpl::QueryPlanFlag_Filtered) != 0)
					query.run_query_on_chunks_sparse_typed<true>(queryInfo, plan, state, func, core::func_type_list<T...>{});
				else
					query.run_query_on_chunks_sparse_typed<false>(queryInfo, plan, state, func, core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			GAIA_NODISCARD inline auto typed_run_sparse_plan_ptr(core::func_type_list<T...>) {
				using RunSparsePlan =
						void (*)(QueryImpl&, QueryInfo&, const QueryImpl::QueryPlan&, void*, const TypedQueryExecState&);
				if constexpr (typed_query_args_use_sparse_storage_v<T...>)
					return RunSparsePlan(&run_typed_sparse_plan_cb<Func, T...>);
				else
					return RunSparsePlan(nullptr);
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_direct_iter_fast_cb(QueryImpl&, Iter& it, void* pFunc, const TypedQueryExecState&) {
				run_typed_chunk_views(
						nullptr, it, pFunc, true, noop_row_done,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
						core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			inline void
			run_typed_chunk_direct_iter_cb(QueryImpl& query, Iter& it, void* pFunc, const TypedQueryExecState& state) {
				auto& func = *static_cast<Func*>(pFunc);
				run_typed_chunk_direct_finish(query, it, func, state, core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_mapped_iter_cb(
					QueryImpl& query, const QueryInfo& queryInfo, Iter& it, void* pFunc, const TypedQueryExecState& state) {
				auto& func = *static_cast<Func*>(pFunc);
				if constexpr (typed_query_args_use_sparse_storage_v<T...>) {
					if (state.canUseSparseChunkEval) {
						auto boundState = state;
						auto& world = *const_cast<World*>(queryInfo.world());
						bind_typed_sparse_stores(boundState, world, core::func_type_list<T...>{});
						auto* pChunk = const_cast<Chunk*>(it.chunk());
						run_typed_sparse_chunk_rows(
								pChunk, it.row_begin(), it.row_end(), func, boundState, core::func_type_list<T...>{});
						if (boundState.hasWriteArgs)
							finish_typed_chunk_state(world, pChunk, it.row_begin(), it.row_end(), boundState);
						return;
					}
				}
				run_typed_chunk_mapped_finish(query, queryInfo, it, func, state, core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			inline void each_iter_dispatch(
					const QueryInfo& queryInfo, Iter& it, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...>) {
				if (state.canUseDirectChunkEval) {
					run_typed_chunk_views(
							nullptr, it, &func, true, noop_row_done,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
							core::func_type_list<T...>{});
					finish_typed_chunk_state(*it.world(), const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), state);
				} else
					run_typed_chunk_unmapped(queryInfo, it, func, state, core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_direct_finish(
					QueryImpl& query, Iter& it, Func& func, const TypedQueryExecState& state, core::func_type_list<T...>) {
				run_typed_chunk_views(
						nullptr, it, &func, true, noop_row_done,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
						core::func_type_list<T...>{});
				finish_typed_iter_state(query, it, state);
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_mapped_finish(
					QueryImpl& query, const QueryInfo& queryInfo, Iter& it, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...>) {
				if (!queryInfo.has_entity_filter_terms() || !state.hasWriteArgs) {
					run_typed_chunk_views(
							&queryInfo, it, &func, false, noop_row_done,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
							core::func_type_list<T...>{});
					if (state.hasWriteArgs)
						finish_typed_iter_state(query, it, state);
					else
						it.clear_touched_writes();
					return;
				}

				bool nonSrcWrites[MAX_ITEMS_IN_QUERY]{};
				const bool* pRowWriteFlags = nullptr;
				if (state.hasFixedSrcTerms) {
					GAIA_FOR(state.argCount) {
						nonSrcWrites[i] =
								state.writeFlags[i] && state.argIds[i] != EntityBad && state.srcEntities[i] == EntityBad;
					}
					pRowWriteFlags = nonSrcWrites;
				}

				bool anyMatched = false;
				run_typed_chunk_views(
						&queryInfo, it, &func, false,
						[&](uint32_t row) {
							anyMatched = true;
							const auto rowAbs = (uint16_t)(it.row_begin() + row);
							query.finish_typed_iter_writes_range(it, state, {rowAbs, (uint16_t)(rowAbs + 1)}, pRowWriteFlags);
						},
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
						core::func_type_list<T...>{});

				if (anyMatched && state.hasFixedSrcTerms) {
					bool ignored[MAX_ITEMS_IN_QUERY]{};
					finish_fixed_src_writes(*it.world(), state, ignored);
				}
				it.clear_touched_writes();
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_direct_walk_cb(
					QueryImpl& query, const QueryInfo&, Iter& it, void* pFunc, const TypedQueryExecState& state) {
				run_typed_chunk_direct_finish(query, it, *static_cast<Func*>(pFunc), state, core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_mapped_walk_cb(
					QueryImpl& query, const QueryInfo& queryInfo, Iter& it, void* pFunc, const TypedQueryExecState& state) {
				run_typed_chunk_mapped_finish(
						query, queryInfo, it, *static_cast<Func*>(pFunc), state, core::func_type_list<T...>{});
			}

			template <typename Func, typename... T>
			inline void each_walk_dispatch_direct(
					QueryImpl& query, QueryInfo& queryInfo, std::span<const Entity> entities, Constraints constraints, Func& func,
					const TypedQueryExecState& state, core::func_type_list<T...>) {
				query.each_walk_inter(
						queryInfo, entities, constraints, &func, state, &run_typed_chunk_direct_walk_cb<Func, T...>);
			}

			template <typename Func, typename... T>
			inline void each_walk_dispatch_mapped(
					QueryImpl& query, QueryInfo& queryInfo, std::span<const Entity> entities, Constraints constraints, Func& func,
					const TypedQueryExecState& state, core::func_type_list<T...>) {
				query.each_walk_inter(
						queryInfo, entities, constraints, &func, state, &run_typed_chunk_mapped_walk_cb<Func, T...>);
			}

			template <typename Func, typename... T>
			inline void run_typed_chunk_unmapped(
					const QueryInfo& queryInfo, Iter& it, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...> types) {
				auto& world = *const_cast<World*>(queryInfo.world());
				auto* pChunk = const_cast<Chunk*>(it.chunk());
				const bool hasEntityFilters = queryInfo.has_entity_filter_terms();

				if (!hasEntityFilters) {
					run_typed_chunk_views(
							&queryInfo, it, &func, false, noop_row_done,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
							types);
					finish_typed_chunk_state(world, pChunk, it.row_begin(), it.row_end(), state);
				} else {
					run_typed_chunk_views(
							&queryInfo, it, &func, false,
							[&](uint32_t row) {
								finish_typed_chunk_state(
										world, pChunk, (uint16_t)(it.row_begin() + row), (uint16_t)(it.row_begin() + row + 1), state);
							},
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
							&invoke_typed_query_row_erased<
									Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
							types);
				}

				it.clear_touched_writes();
			}

			template <typename Func, typename... T>
			inline void run_typed_cached_seed_runs_basic(
					QueryImpl& query, World& world, Constraints constraints, Func& func, std::span<const BfsChunkRun> runs,
					const TypedQueryExecState& state) {
				Iter it;
				it.init_query_state(&world, constraints, false);
				const Archetype* pLastArchetype = nullptr;
				for (const auto& run: runs) {
					if (run.pArchetype != pLastArchetype) {
						it.set_archetype(run.pArchetype);
						pLastArchetype = run.pArchetype;
					}

					it.set_chunk(run.pChunk, run.from, run.to);
					it.set_group_id(0);
					run_typed_chunk_direct_finish(query, it, func, state, core::func_type_list<T...>{});
				}
			}

			template <typename Func, typename... T>
			inline void run_typed_cached_seed_runs_entity_init(
					QueryImpl& query, QueryInfo& queryInfo, World& world, Constraints constraints, Func& func,
					std::span<const BfsChunkRun> runs, const TypedQueryExecState& state) {
				Iter it;
				it.init_query_state(&world, constraints, false);
				it.set_query_access(&queryInfo.ctx().data);
				const Archetype* pLastArchetype = nullptr;
				uint8_t indices[ChunkHeader::MAX_COMPONENTS];
				Entity termIds[ChunkHeader::MAX_COMPONENTS];
				for (const auto& run: runs) {
					const auto& ec = ::gaia::ecs::fetch(world, run.pChunk->entity_view()[run.from]);
					query.init_direct_entity_iter(queryInfo, world, ec, it, indices, termIds, pLastArchetype);
					it.set_chunk(run.pChunk, run.from, run.to);
					it.set_group_id(0);
					run_typed_chunk_direct_finish(query, it, func, state, core::func_type_list<T...>{});
				}
			}

			template <typename Func, typename... T>
			inline void run_typed_cached_seed_runs(
					QueryImpl& query, QueryInfo& queryInfo, World& world, Constraints constraints, Func& func,
					std::span<const BfsChunkRun> runs, bool canUseBasicInit, const TypedQueryExecState& state) {
				if (canUseBasicInit)
					run_typed_cached_seed_runs_basic<Func, T...>(query, world, constraints, func, runs, state);
				else
					run_typed_cached_seed_runs_entity_init<Func, T...>(query, queryInfo, world, constraints, func, runs, state);
			}

			inline void QueryImpl::each_walk_inter(
					QueryInfo& queryInfo, std::span<const Entity> entities, Constraints constraints, void* pFunc,
					const TypedQueryExecState& state,
					void (*runChunk)(QueryImpl&, const QueryInfo&, Iter&, void*, const TypedQueryExecState&)) {
				if (entities.empty())
					return;

				auto& world = *queryInfo.world();
				auto& walkData = ensure_each_walk_data();
				Iter it;
				it.init_query_state(&world, constraints, false);
				it.set_query_access(&queryInfo.ctx().data);
				if (!walkData.cachedRuns.empty()) {
					const auto& runs = walkData.cachedRuns;
					const Archetype* pLastArchetype = nullptr;
					for (const auto& run: runs) {
						if (run.pArchetype != pLastArchetype) {
							it.set_archetype(run.pArchetype);
							pLastArchetype = run.pArchetype;
						}

						it.set_chunk(run.pChunk, run.from, run.to);
						it.set_group_id(0);
						runChunk(*this, queryInfo, it, pFunc, state);
					}
					return;
				}

				const Archetype* pLastArchetype = nullptr;
				uint8_t indices[ChunkHeader::MAX_COMPONENTS];
				Entity termIds[ChunkHeader::MAX_COMPONENTS];
				for (const auto entity: entities) {
					const auto& ec = ::gaia::ecs::fetch(world, entity);
					init_direct_entity_iter(queryInfo, world, ec, it, indices, termIds, pLastArchetype);
					runChunk(*this, queryInfo, it, pFunc, state);
				}
			}

			inline void finish_fixed_src_writes(
					World& world, const TypedQueryExecState& state, bool* pNonSrcWriteFlags) {
				Entity finishedTerms[MAX_ITEMS_IN_QUERY]{};
				Entity finishedTargets[MAX_ITEMS_IN_QUERY]{};
				uint32_t finishedCnt = 0;

				GAIA_FOR(state.argCount) {
					pNonSrcWriteFlags[i] = false;
					if (!state.writeFlags[i] || state.argIds[i] == EntityBad)
						continue;

					const auto srcEntity = state.srcEntities[i];
					if (srcEntity == EntityBad) {
						pNonSrcWriteFlags[i] = true;
						continue;
					}

					bool seen = false;
					GAIA_FOR_(finishedCnt, j) {
						if (finishedTerms[j] == state.argIds[i] && finishedTargets[j] == srcEntity) {
							seen = true;
							break;
						}
					}
					if (!seen) {
						finishedTerms[finishedCnt] = state.argIds[i];
						finishedTargets[finishedCnt++] = srcEntity;
						world_finish_write(world, state.argIds[i], srcEntity);
					}
				}
			}

			inline void finish_typed_iter_state(QueryImpl& query, Iter& it, const TypedQueryExecState& state) {
				if (!state.hasFixedSrcTerms) {
					query.finish_typed_iter_writes_runtime(it, state);
				} else if (state.hasWriteArgs) {
					bool nonSrcWrites[MAX_ITEMS_IN_QUERY]{};
					finish_fixed_src_writes(*it.world(), state, nonSrcWrites);
					query.finish_typed_iter_writes_runtime(it, state, nonSrcWrites);
				}
				it.clear_touched_writes();
			}

			inline void finish_typed_chunk_state(
					World& world, Chunk* pChunk, uint16_t from, uint16_t to, const TypedQueryExecState& state) {
				if (!state.hasFixedSrcTerms) {
					QueryImpl::finish_typed_chunk_writes_runtime(
							world, pChunk, from, to, state.argIds, state.writeFlags, state.argCount, state.firstWriteArg,
							state.sparseStores);
					return;
				}
				if (!state.hasWriteArgs)
					return;

				bool nonSrcWrites[MAX_ITEMS_IN_QUERY]{};
				finish_fixed_src_writes(world, state, nonSrcWrites);
				QueryImpl::finish_typed_chunk_writes_runtime(
						world, pChunk, from, to, state.argIds, nonSrcWrites, state.argCount, state.firstWriteArg,
						state.sparseStores);
			}

			template <typename InvokeRow, typename OnRowDone>
			inline void run_typed_query_rows_runtime(
					const QueryInfo* pQueryInfo, Iter& it, InvokeRow&& invokeRow, OnRowDone&& onRowDone) {
				const auto cnt = it.size();
				const bool hasEntityFilters = pQueryInfo != nullptr && pQueryInfo->has_entity_filter_terms();

				if (!hasEntityFilters) {
					GAIA_FOR(cnt) {
						invokeRow((uint32_t)i);
						onRowDone((uint32_t)i);
					}
					return;
				}

				const auto entities = it.template view<Entity>();
				GAIA_FOR(cnt) {
					if (!QueryImpl::match_entity_filters(*pQueryInfo->world(), entities[i], *pQueryInfo))
						continue;
					invokeRow((uint32_t)i);
					onRowDone((uint32_t)i);
				}
			}

			template <typename Func, typename ViewsTuple, typename... T>
			inline void invoke_typed_query_row(
					Iter& it, Func& func, ViewsTuple& dataPointerTuple, uint32_t row, bool directLocalIndex,
					core::func_type_list<T...>) {
				if constexpr (sizeof...(T) > 0) {
					if (directLocalIndex) {
						std::apply(
								[&](auto&... views) {
									func(views[row]...);
								},
								dataPointerTuple);
					} else {
						std::apply(
								[&](auto&... views) {
									func(views[it.template acc_index<T>(row)]...);
								},
								dataPointerTuple);
					}
				} else
					func();
			}

			template <typename Func, typename ViewsTuple, typename... T>
			inline void invoke_typed_query_row_erased(
					void* pFunc, Iter& it, ViewsTuple& dataPointerTuple, uint32_t row, bool directLocalIndex) {
				auto& func = *static_cast<Func*>(pFunc);
				invoke_typed_query_row(it, func, dataPointerTuple, row, directLocalIndex, core::func_type_list<T...>{});
			}

			template <typename OnRowDone, typename ViewsTuple>
			inline void run_typed_tuple_rows(
					const QueryInfo* pQueryInfo, Iter& it, void* pFunc, ViewsTuple& dataPointerTuple, bool directLocalIndex,
					void (*invokeRow)(void*, Iter&, ViewsTuple&, uint32_t, bool), OnRowDone&& onRowDone) {
				run_typed_query_rows_runtime(
						pQueryInfo, it,
						[&](uint32_t row) {
							invokeRow(pFunc, it, dataPointerTuple, row, directLocalIndex);
						},
						GAIA_FWD(onRowDone));
			}

			template <typename OnRowDone, typename... T>
			inline void run_typed_chunk_views(
					const QueryInfo* pQueryInfo, Iter& it, void* pFunc, bool directViews, OnRowDone&& onRowDone,
					void (*invokeDirectRow)(
							void*, Iter&, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>&, uint32_t, bool),
					void (*invokeMappedRow)(
							void*, Iter&, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>&, uint32_t,
							bool),
					core::func_type_list<T...>) {
				if constexpr (sizeof...(T) > 0) {
					if (directViews) {
						auto dataPointerTuple = std::make_tuple(it.template sview_auto<T>()...);
						run_typed_tuple_rows(pQueryInfo, it, pFunc, dataPointerTuple, true, invokeDirectRow, GAIA_FWD(onRowDone));
					} else {
						auto dataPointerTuple = std::make_tuple(it.template view_auto_any<T>()...);
						run_typed_tuple_rows(pQueryInfo, it, pFunc, dataPointerTuple, false, invokeMappedRow, GAIA_FWD(onRowDone));
					}
				} else {
					auto dataPointerTuple = std::tuple<>{};
					run_typed_tuple_rows(
							pQueryInfo, it, pFunc, dataPointerTuple, directViews, directViews ? invokeDirectRow : invokeMappedRow,
							GAIA_FWD(onRowDone));
				}
			}

			template <typename ContainerOut>
			inline void typed_arr_push(World& world, Entity entity, ContainerOut& outArray) {
				using ContainerItemType = typename ContainerOut::value_type;
				if constexpr (std::is_same_v<ContainerItemType, Entity>)
					outArray.push_back(entity);
				else {
					auto tmp = world_direct_entity_arg<ContainerItemType>(world, entity);
					outArray.push_back(tmp);
				}
			}

			template <bool UseFilters, typename ContainerOut>
			inline void run_typed_arr_rows(
					QueryImpl& query, const QueryInfo& queryInfo, Iter& it, ContainerOut& outArray, uint32_t changedWorldVersion,
					uint32_t archetypeIdx, const Archetype* pArchetype, Chunk* pChunk, uint16_t from, uint16_t to,
					bool needsBarrierCache, bool canUseDirectChunkEval) {
				using ContainerItemType = typename ContainerOut::value_type;
				const bool barrierPasses = !needsBarrierCache || queryInfo.barrier_passes(archetypeIdx);
				if GAIA_UNLIKELY (!query.can_process_archetype_inter(queryInfo, *pArchetype, it.constraints(), barrierPasses))
					return;
				if GAIA_UNLIKELY (from >= to)
					return;

				GAIA_PROF_SCOPE(query::arr);

				it.set_archetype(pArchetype);
				it.set_chunk(pChunk, from, to);
				it.set_group_id(0);

				const auto cnt = it.size();
				if (cnt == 0)
					return;

				if constexpr (UseFilters) {
					if (!QueryImpl::match_filters(*pChunk, queryInfo, changedWorldVersion))
						return;
				}

				const bool hasEntityFilters = queryInfo.has_entity_filter_terms();
				if (canUseDirectChunkEval) {
					const auto dataView = it.template sview_auto<ContainerItemType>();
					GAIA_FOR(cnt) {
						auto tmp = dataView[i];
						outArray.push_back(tmp);
					}
					return;
				}

				const auto dataView = it.template view_auto_any<ContainerItemType>();
				if (!hasEntityFilters) {
					GAIA_FOR(cnt) {
						auto tmp = dataView[i];
						outArray.push_back(tmp);
					}
					return;
				}

				const auto entities = it.template view<Entity>();
				GAIA_FOR(cnt) {
					if (!QueryImpl::match_entity_filters(*queryInfo.world(), entities[i], queryInfo))
						continue;
					auto tmp = dataView[i];
					outArray.push_back(tmp);
				}
			}

			inline void QueryImpl::finish_typed_chunk_writes_runtime(
					World& world, Chunk* pChunk, uint16_t from, uint16_t to, const Entity* pArgIds, const bool* pWriteFlags,
					uint32_t argCnt, uint32_t firstWriteArg, void* const* pSparseStores) {
				if (firstWriteArg >= argCnt || from >= to)
					return;

				Entity seenTerms[ChunkHeader::MAX_COMPONENTS]{};
				uint32_t seenCnt = 0;
				const auto entities = pChunk->entity_view();
				const auto finish_term = [&](Entity term, bool sparseStoreBound) {
					GAIA_FOR(seenCnt) {
						if (seenTerms[i] == term)
							return;
					}

					seenTerms[seenCnt++] = term;
					if (sparseStoreBound) {
						world_finish_sparse_chunk_write(world, *pChunk, term, {from, to});
						return;
					}
					if (!world_component_uses_sparse_storage(world, term)) {
						const auto compIdx = pChunk->find_comp_idx(term);
						if (compIdx != BadIndex) {
							pChunk->finish_write(compIdx, from, to);
							return;
						}
					}

					for (uint16_t row = from; row < to; ++row)
						world_finish_write(world, term, entities[row]);
				};

				for (uint32_t i = firstWriteArg; i < argCnt; ++i) {
					if (!pWriteFlags[i])
						continue;
					const auto term = pArgIds[i];
					if (term != EntityBad)
						finish_term(term, pSparseStores != nullptr && pSparseStores[i] != nullptr);
				}
			}

			template <typename... T>
			inline void QueryImpl::finish_typed_chunk_writes(World& world, Chunk* pChunk, uint16_t from, uint16_t to) {
				TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
				const auto argCount = init_typed_query_arg_metas(metas, world, core::func_type_list<T...>{});
				Entity argIds[MAX_ITEMS_IN_QUERY]{};
				bool writeFlags[MAX_ITEMS_IN_QUERY]{};
				uint32_t firstWriteArg = argCount;
				GAIA_FOR(argCount) {
					argIds[i] = metas[i].termId;
					writeFlags[i] = metas[i].isWrite;
					if (metas[i].isWrite && firstWriteArg == argCount)
						firstWriteArg = (uint32_t)i;
				}
				finish_typed_chunk_writes_runtime(world, pChunk, from, to, argIds, writeFlags, argCount, firstWriteArg);
			}

			inline void QueryImpl::finish_typed_iter_writes_range(
					Iter& it, const TypedQueryExecState& state, SparseChunkWriteRange range, const bool* pWriteFlagsOverride) {
				if (state.firstWriteArg >= state.argCount)
					return;

				auto* pChunk = const_cast<Chunk*>(it.chunk());
				if (pChunk == nullptr || range.from >= range.to)
					return;

				const bool* pWriteFlags = pWriteFlagsOverride != nullptr ? pWriteFlagsOverride : state.writeFlags;
				auto& world = *it.world();
				const auto entities = pChunk->entity_view();
				Entity seenTerms[ChunkHeader::MAX_COMPONENTS]{};
				uint32_t seenCnt = 0;
				const auto finish_term = [&](Entity term, uint8_t fieldIdx) {
					GAIA_FOR(seenCnt) {
						if (seenTerms[i] == term)
							return;
					}

					seenTerms[seenCnt++] = term;
					const bool usesSparseStorage = world_component_uses_sparse_storage(world, term);
					auto compIdx = uint8_t(0xFF);
					if (it.comp_indices() != nullptr && fieldIdx < ChunkHeader::MAX_COMPONENTS)
						compIdx = it.comp_indices()[fieldIdx];
					else if (!usesSparseStorage) {
						const auto foundIdx = pChunk->find_comp_idx(term);
						if (foundIdx != BadIndex)
							compIdx = (uint8_t)foundIdx;
					}

					if (compIdx != 0xFF && !usesSparseStorage) {
						pChunk->finish_write(compIdx, range.from, range.to);
						return;
					}

					for (uint16_t row = range.from; row < range.to; ++row)
						world_finish_write(world, term, entities[row]);
				};

				for (uint32_t i = state.firstWriteArg; i < state.argCount; ++i) {
					if (!pWriteFlags[i])
						continue;

					Entity term = state.argIds[i];
					const auto fieldIdx = state.fieldIndices[i];
					if (it.term_ids() != nullptr && fieldIdx < ChunkHeader::MAX_COMPONENTS &&
							it.term_ids()[fieldIdx] != EntityBad)
						term = it.term_ids()[fieldIdx];
					if (term == EntityBad)
						continue;

					finish_term(term, fieldIdx);
				}
			}

			inline void QueryImpl::finish_typed_iter_writes_runtime(
					Iter& it, const TypedQueryExecState& state, const bool* pWriteFlagsOverride) {
				finish_typed_iter_writes_range(it, state, {it.row_begin(), it.row_end()}, pWriteFlagsOverride);
			}

			//! Returns a typed direct-chunk view element.
			//! SoA views are chunk-relative, so they need the absolute row offset. AoS views are already sliced.
			//! \tparam T Typed query argument represented by \a view.
			//! \tparam View Prepared chunk view type.
			//! \param view Direct chunk view for the argument.
			//! \param row Row relative to the currently processed chunk range.
			//! \param from Absolute row offset of the current chunk range.
			//! \return Reference or value selected from \a view for the current row.
			//! \see run_typed_direct_chunk_rows(const TypedDirectChunkRun&, Func&, const TypedQueryExecState&,
			//! core::func_type_list<T...>)
			template <typename T, typename View>
			GAIA_NODISCARD inline decltype(auto) typed_direct_chunk_arg_at(View& view, uint32_t row, uint16_t from) {
				using U = typename actual_type_t<T>::Type;
				if constexpr (mem::is_soa_layout_v<U>)
					return view[from + row];
				else
					return view[row];
			}

			//! Invokes a row callback from prepared direct chunk views.
			//! \tparam Func Callback type.
			//! \tparam ViewsTuple Tuple type containing prepared direct chunk views.
			//! \tparam T Typed query argument list.
			//! \tparam I Tuple indices matching \a T.
			//! \param func Callback invoked for the selected row.
			//! \param views Prepared direct chunk views.
			//! \param row Row relative to the current chunk range.
			//! \param from Absolute row offset of the current chunk range.
			//! \see typed_direct_chunk_arg_at(View&, uint32_t, uint16_t)
			template <typename Func, typename ViewsTuple, typename... T, size_t... I>
			inline void invoke_typed_direct_chunk_row(
					Func& func, ViewsTuple& views, uint32_t row, uint16_t from, core::func_type_list<T...>,
					std::index_sequence<I...>) {
				func(typed_direct_chunk_arg_at<T>(std::get<I>(views), row, from)...);
			}

			//! Direct typed chunk execution input.
			//! Carries the chunk range plus optional prepared term-to-column mapping for the matched archetype.
			struct TypedDirectChunkRun {
				//! Chunk supplying entity and component rows.
				Chunk* pChunk = nullptr;
				//! Prepared query-field to chunk-column mapping for pChunk's archetype, or null for uncached direct scans.
				const uint8_t* pCompIndices = nullptr;
				//! Cached base data pointers for selected callback fields, or null when unavailable.
				const void* const* pData = nullptr;
				//! First absolute row to process.
				uint16_t from = 0;
				//! One-past-the-end absolute row to process.
				uint16_t to = 0;
			};

			//! Runs a single typed argument over a direct chunk range without constructing a view tuple.
			//! \tparam Func Callback type.
			//! \tparam T Single typed query argument.
			//! \param chunkRun Chunk, row range, and optional prepared term mapping.
			//! \param func Callback invoked for each matching row.
			//! \param state Typed callback metadata, including fallback component ids for uncached direct scans.
			//! \note pData[0] is selected for the sole callback argument when available. Otherwise the chunk-local
			//! component lookup preserves correctness for ordinary direct scans.
			template <typename Func, typename T>
			inline void run_typed_direct_chunk_row_arg(
					const TypedDirectChunkRun& chunkRun, Func& func, const TypedQueryExecState& state, core::func_type_list<T>) {
				Chunk* pChunk = chunkRun.pChunk;
				const auto from = chunkRun.from;
				const auto cnt = (uint32_t)(chunkRun.to - from);
				using U = typename actual_type_t<T>::Type;
				if constexpr (std::is_same_v<U, Entity>) {
					const auto data = pChunk->entity_view();
					GAIA_FOR(cnt)
					func(data[from + i]);
				} else if constexpr (!mem::is_soa_layout_v<U>) {
					if constexpr (mem::is_strided_aos_v<U>) {
						// An inheritable base read through a wider derived column steps by the column's own size.
						// Columns of the base's own size keep the plain loop below.
						const auto compIdx = pChunk->comp_idx_any(state.argIds[0]);
						const auto stride = (uint32_t)pChunk->comp_stride(compIdx);
						if (stride != (uint32_t)sizeof(U)) {
							auto* data = pChunk->comp_rec_view()[compIdx].pData + (uintptr_t)from * stride;
							GAIA_FOR(cnt)
							func(*(U*)(void*)(data + (uintptr_t)i * stride));
							return;
						}
					}

					const auto* pData = chunkRun.pData != nullptr ? chunkRun.pData[0] : nullptr;
					if (pData == nullptr) {
						if constexpr (mem::is_strided_aos_v<U>)
							pData = pChunk->comp_rec_view()[pChunk->comp_idx_any(state.argIds[0])].pData;
						else
							pData = pChunk->comp_rec_view()[pChunk->comp_idx(state.argIds[0])].pData;
					}
					auto* data = (U*)pData + from;
					GAIA_FOR(cnt)
					func(data[i]);
				} else {
					auto view = pChunk->template sview_auto<T>(from, chunkRun.to);
					GAIA_FOR(cnt)
					func(view[from + i]);
				}
			}

			template <typename T>
			GAIA_NODISCARD constexpr bool typed_direct_chunk_data_cacheable_arg() {
				using U = typename actual_type_t<T>::Type;
				// Cached column pointers assume sizeof(U) rows. Inheritable bases use the strided chunk views instead.
				return !std::is_same_v<U, Entity> && !mem::is_soa_layout_v<U> && !mem::is_strided_aos_v<U>;
			}

			template <typename... T>
			GAIA_NODISCARD constexpr bool typed_direct_chunk_data_cacheable(core::func_type_list<T...>) {
				if constexpr (sizeof...(T) == 0)
					return false;
				else
					return (typed_direct_chunk_data_cacheable_arg<T>() && ...);
			}

			template <typename T>
			GAIA_NODISCARD inline decltype(auto)
			typed_direct_chunk_cached_arg(const void* const* pData, uint32_t argIdx, uint32_t row) {
				using U = typename actual_type_t<T>::Type;
				auto* data = (U*)pData[argIdx];
				return data[row];
			}

			template <typename Func, typename... T, size_t... I>
			inline void invoke_typed_direct_chunk_cached_row(
					Func& func, const void* const* pData, uint32_t row, core::func_type_list<T...>, std::index_sequence<I...>) {
				func(typed_direct_chunk_cached_arg<T>(pData, (uint32_t)I, row)...);
			}

			template <uint32_t ArgCount>
			GAIA_NODISCARD inline bool typed_direct_chunk_cached_data_valid(const void* const* pData) {
				if (pData == nullptr)
					return false;
				GAIA_FOR(ArgCount) {
					if (pData[i] == nullptr)
						return false;
				}
				return true;
			}

			//! Runs a typed row callback directly on a chunk without constructing Iter.
			//! \tparam Func Callback type.
			//! \tparam T Typed query argument list.
			//! \param chunkRun Chunk, row range, and optional prepared term mapping.
			//! \param func Callback invoked for each matching row.
			//! \param state Typed callback metadata, including component ids for direct chunk access.
			//! \note This fast path intentionally bypasses Iter construction and therefore does not expose Iter::ctx().
			//! \note Single-argument callbacks are common in fragmented hierarchy queries. They avoid tuple/view
			//! construction and per-row index-sequence expansion here because many tiny chunks make that adapter cost
			//! visible.
			template <typename Func, typename... T>
			inline void run_typed_direct_chunk_rows(
					const TypedDirectChunkRun& chunkRun, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...>) {
				Chunk* pChunk = chunkRun.pChunk;
				const auto from = chunkRun.from;
				const auto to = chunkRun.to;
				if constexpr (sizeof...(T) == 1) {
					run_typed_direct_chunk_row_arg(chunkRun, func, state, core::func_type_list<T...>{});
				} else if constexpr (sizeof...(T) > 0) {
					if constexpr (typed_direct_chunk_data_cacheable(core::func_type_list<T...>{})) {
						if (typed_direct_chunk_cached_data_valid<(uint32_t)sizeof...(T)>(chunkRun.pData)) {
							for (uint32_t row = from; row < to; ++row)
								invoke_typed_direct_chunk_cached_row(
										func, chunkRun.pData, row, core::func_type_list<T...>{}, std::index_sequence_for<T...>{});
							return;
						}
					}

					const auto cnt = (uint32_t)(to - from);
					auto views = std::make_tuple(pChunk->template sview_auto<T>(from, to)...);
					GAIA_FOR(cnt)
					invoke_typed_direct_chunk_row(
							func, views, (uint32_t)i, from, core::func_type_list<T...>{}, std::index_sequence_for<T...>{});
				} else {
					const auto cnt = (uint32_t)(to - from);
					GAIA_FOR(cnt)
					func();
				}
			}

			template <typename T>
			struct TypedSparseQueryView {
				using U = typename actual_type_t<T>::Type;
				using UOriginal = typename actual_type_t<T>::TypeOriginal;
				const Entity* pEntities = nullptr;
				void* pStore = nullptr;

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					if constexpr (core::is_mut_v<UOriginal>)
						return world_typed_sparse_store_mut<U>(pStore, pEntities[idx]);
					else
						return world_typed_sparse_store_get<U>(pStore, pEntities[idx]);
				}
			};

			template <typename T>
			GAIA_NODISCARD inline auto typed_sparse_chunk_view(
					Chunk* pChunk, uint16_t from, uint16_t to, const TypedQueryExecState& state, uint32_t argIdx) {
				if constexpr (uses_ct_sparse_storage_v<T>)
					return TypedSparseQueryView<T>{pChunk->entity_view().data() + from, state.sparseStores[argIdx]};
				else
					return pChunk->template sview_auto<T>(from, to);
			}

			template <typename T, typename View>
			GAIA_NODISCARD inline decltype(auto) typed_sparse_chunk_arg_at(View& view, uint32_t row, uint16_t from) {
				if constexpr (uses_ct_sparse_storage_v<T>)
					return view[row];
				else
					return typed_direct_chunk_arg_at<T>(view, row, from);
			}

			template <typename Func, typename... T, size_t... I>
			inline void run_typed_sparse_chunk_rows_impl(
					Chunk* pChunk, uint16_t from, uint16_t to, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...>, std::index_sequence<I...>) {
				auto views = std::make_tuple(typed_sparse_chunk_view<T>(pChunk, from, to, state, (uint32_t)I)...);
				const auto cnt = (uint32_t)(to - from);
				GAIA_FOR(cnt)
				func(typed_sparse_chunk_arg_at<T>(std::get<I>(views), (uint32_t)i, from)...);
			}

			template <typename Func, typename... T>
			inline void run_typed_sparse_chunk_rows(
					Chunk* pChunk, uint16_t from, uint16_t to, Func& func, const TypedQueryExecState& state,
					core::func_type_list<T...> types) {
				run_typed_sparse_chunk_rows_impl(pChunk, from, to, func, state, types, std::index_sequence_for<T...>{});
			}

			template <typename T>
			GAIA_NODISCARD inline decltype(auto)
			typed_sparse_entity_arg(World& world, Entity entity, const TypedQueryExecState& state, uint32_t argIdx) {
				using U = typename actual_type_t<T>::Type;
				using UOriginal = typename actual_type_t<T>::TypeOriginal;
				if constexpr (std::is_same_v<U, Entity>)
					return entity;
				else {
					const auto target = state.srcEntities[argIdx] != EntityBad ? state.srcEntities[argIdx] : entity;
					if constexpr (uses_ct_sparse_storage_v<T>) {
						if constexpr (core::is_mut_v<UOriginal>) {
							if (auto* pValue = world_typed_sparse_store_try_mut<U>(state.sparseStores[argIdx], target);
									pValue != nullptr)
								return *pValue;
						} else {
							if (const auto* pValue = world_typed_sparse_store_try_get<U>(state.sparseStores[argIdx], target);
									pValue != nullptr)
								return *pValue;
						}
					}
					if constexpr (core::is_mut_v<UOriginal>)
						return world_query_entity_arg_by_id_raw<T>(world, target, state.argIds[argIdx]);
					else
						return world_query_entity_arg_by_id<T>(world, target, state.argIds[argIdx]);
				}
			}

			template <typename Func, typename... T, size_t... I>
			inline void invoke_typed_sparse_entity(
					World& world, Entity entity, const TypedQueryExecState& state, Func& func, core::func_type_list<T...>,
					std::index_sequence<I...>) {
				func(typed_sparse_entity_arg<T>(world, entity, state, (uint32_t)I)...);
			}

			//! Selects the prepared execution plan for typed callbacks.
			//! \param queryInfo Prepared query cache and execution metadata.
			//! \param state Typed callback execution metadata derived from callback arguments.
			//! \return Query execution plan shared by typed and public iterator adapters.
			inline QueryImpl::QueryPlan
			QueryImpl::prepare_query_plan(const QueryInfo& queryInfo, const TypedQueryExecState& state) const {
				QueryPlan plan{};
				plan.payloadKind = exec_payload_kind(queryInfo, Constraints::EnabledOnly);

				const bool hasFilters = queryInfo.has_filters();
				const bool hasSortedPayload = queryInfo.has_sorted_payload();
				const bool hasDepthOrderBarrier = has_depth_order_hierarchy_enabled_barrier(queryInfo);
				const bool depthOrderBarrierPrunes = hasDepthOrderBarrier && depth_order_hierarchy_barrier_prunes(queryInfo);
				if (hasFilters)
					plan.flags |= QueryPlanFlag_Filtered;
				if (queryInfo.has_entity_filter_terms())
					plan.flags |= QueryPlanFlag_EntityFilter;
				if (queryInfo.has_inherited_data_payload())
					plan.flags |= QueryPlanFlag_InheritedPayload;
				if (queryInfo.has_grouped_payload())
					plan.flags |= QueryPlanFlag_Grouped;
				if (hasSortedPayload || hasDepthOrderBarrier)
					plan.flags |= QueryPlanFlag_Sorted;
				if (hasDepthOrderBarrier && !depthOrderBarrierPrunes)
					plan.payloadKind = ExecPayloadKind::Grouped;
				if (depthOrderBarrierPrunes)
					plan.flags |= QueryPlanFlag_BarrierCache;

				const auto cacheRange = selected_query_cache_range(queryInfo);
				plan.idxFrom = cacheRange.idxFrom;
				plan.idxTo = cacheRange.idxTo;
				if (cacheRange.hasSelectedGroup) {
					plan.flags |= QueryPlanFlag_Grouped;
					plan.payloadKind = ExecPayloadKind::Grouped;
					if (!cacheRange.valid) {
						plan.mode = QueryPlanMode::Empty;
						plan.idxFrom = 0;
						plan.idxTo = 0;
						return plan;
					}
				}

				const bool canDirectEntitySeed =
						!cacheRange.hasSelectedGroup && !hasFilters && can_use_direct_entity_seed_eval(queryInfo);
				const bool canDirectChunks = !hasSortedPayload && (!hasDepthOrderBarrier || !depthOrderBarrierPrunes);

				if (canDirectEntitySeed) {
					plan.mode = QueryPlanMode::EntitySeed;
					return plan;
				}

				if (plan.idxFrom >= plan.idxTo) {
					plan.mode = QueryPlanMode::Empty;
					plan.idxFrom = 0;
					plan.idxTo = 0;
					return plan;
				}

				if ((state.canUseDirectChunkEval || state.canUseSparseChunkEval) && canDirectChunks) {
					plan.mode = state.canUseSparseChunkEval ? QueryPlanMode::SparseDense : QueryPlanMode::DirectDense;
					return plan;
				}

				if (hasSortedPayload) {
					plan.mode = QueryPlanMode::Sorted;
					plan.payloadKind = ExecPayloadKind::NonTrivial;
					return plan;
				}

				if (hasDepthOrderBarrier && depthOrderBarrierPrunes) {
					plan.mode = QueryPlanMode::Traversal;
					plan.payloadKind = ExecPayloadKind::NonTrivial;
					return plan;
				}

				if ((plan.flags & QueryPlanFlag_InheritedPayload) != 0) {
					plan.mode = QueryPlanMode::Traversal;
					plan.payloadKind = ExecPayloadKind::NonTrivial;
					return plan;
				}

				if (hasDepthOrderBarrier) {
					plan.payloadKind = ExecPayloadKind::Grouped;
					return plan;
				}

				if (!canDirectChunks) {
					plan.mode = QueryPlanMode::Sorted;
					return plan;
				}

				if (!state.canUseDirectChunkEval) {
					plan.mode = QueryPlanMode::MappedDense;
					return plan;
				}

				return plan;
			}

			template <bool HasFilters, typename Func, typename... T>
			inline void QueryImpl::run_query_on_chunks_sparse_typed(
					QueryInfo& queryInfo, const QueryPlan& plan, const TypedQueryExecState& state, Func& func,
					core::func_type_list<T...> types) {
				GAIA_ASSERT(plan.mode == QueryPlanMode::SparseDense);
				auto& world = *queryInfo.world();
				auto boundState = state;
				bind_typed_sparse_stores(boundState, world, types);
				const auto cacheView = queryInfo.cache_archetype_view();
				if (plan.idxFrom >= plan.idxTo)
					return;

				if (boundState.hasWriteArgs)
					if (!frozen(*m_storage.world()))
						::gaia::ecs::update_version(*m_worldVersion);

				const bool canSkipProcessCheck =
						!queryInfo.result_cache_may_need_prefab_filter() && (plan.flags & QueryPlanFlag_BarrierCache) == 0;
				lock(*m_storage.world());
				for (uint32_t i = plan.idxFrom; i < plan.idxTo; ++i) {
					const auto* pArchetype = cacheView[i];
					if (canSkipProcessCheck) {
						if GAIA_UNLIKELY (pArchetype->is_req_del())
							continue;
					} else if GAIA_UNLIKELY (!can_process_archetype_inter(queryInfo, *pArchetype, Constraints::EnabledOnly))
						continue;

					std::span<const uint8_t> indicesView;
					if constexpr (HasFilters)
						indicesView = queryInfo.indices_mapping_view(i);

					for (auto* pChunk: pArchetype->chunks()) {
						const auto from = Iter::start_index(pChunk);
						const auto to = Iter::end_index(pChunk);
						if GAIA_UNLIKELY (from == to)
							continue;
						if constexpr (HasFilters) {
							if GAIA_UNLIKELY (!match_filters(*pChunk, queryInfo, m_changedWorldVersion, indicesView))
								continue;
						}

						GAIA_PROF_SCOPE(query_func);
						run_typed_sparse_chunk_rows(pChunk, from, to, func, boundState, types);
						if (boundState.hasWriteArgs)
							finish_typed_chunk_state(world, pChunk, from, to, boundState);
					}
				}

				unlock(*m_storage.world());
				commit_cmd_buffer_st(*m_storage.world());
				commit_cmd_buffer_mt(*m_storage.world());
				m_changedWorldVersion = *m_worldVersion;
			}

			template <typename Func, typename... T>
			inline void QueryImpl::run_query_on_sparse_entities_typed(
					QueryInfo& queryInfo, const TypedQueryExecState& state, Func& func, core::func_type_list<T...> types) {
				auto& world = *queryInfo.world();
				auto boundState = state;
				bind_typed_sparse_stores(boundState, world, types);
				if (boundState.hasWriteArgs)
					if (!frozen(*m_storage.world()))
						::gaia::ecs::update_version(*m_worldVersion);

				auto execEntity = [&](Entity entity) {
					invoke_typed_sparse_entity(world, entity, boundState, func, types, std::index_sequence_for<T...>{});
					if (boundState.hasWriteArgs)
						finish_typed_query_args_by_id(world, entity, boundState);
				};

				if (boundState.hasWriteArgs) {
					DirectQueryScratchScope scratchScope;
					auto& scratch = scratchScope.scratch;
					const auto seedInfo = build_direct_entity_seed(world, queryInfo, scratch);
					for (const auto entity: scratch.entities) {
						if (!match_direct_entity_constraints(world, queryInfo, entity, Constraints::EnabledOnly) ||
								!match_direct_entity_terms(world, entity, queryInfo, seedInfo))
							continue;
						execEntity(entity);
					}
				} else {
					const auto seedPlan = direct_entity_seed_plan(world, queryInfo);
					if (seedPlan.preferOrSeed) {
						each_direct_or_union(world, queryInfo, Constraints::EnabledOnly, [&](Entity entity) {
							execEntity(entity);
							return true;
						});
					} else {
						(void)each_direct_all_seed(world, queryInfo, seedPlan, Constraints::EnabledOnly, [&](Entity entity) {
							execEntity(entity);
							return true;
						});
					}
				}

				finish_unlocked_each();
			}

			//! Runs the prepared direct typed row path for simple cached queries.
			//! \tparam HasFilters True when changed/per-chunk filters must be evaluated.
			//! \tparam Func Callback type.
			//! \tparam T Typed query argument list.
			//! \param queryInfo Prepared query cache and execution metadata.
			//! \param plan Prepared query execution plan.
			//! \param state Typed callback execution metadata.
			//! \param func Callback invoked for each matching row.
			//! \param types Type-list tag identifying callback arguments.
			//! \see prepare_query_plan(const QueryInfo&, const TypedQueryExecState&) const
			template <bool HasFilters, typename Func, typename... T>
			inline void QueryImpl::run_query_on_chunks_direct_typed(
					QueryInfo& queryInfo, const QueryPlan& plan, const TypedQueryExecState& state, Func& func,
					core::func_type_list<T...> types) {
				auto& world = *queryInfo.world();
				if constexpr (HasFilters) {
					GAIA_ASSERT(plan.mode == QueryPlanMode::DirectDense);
					GAIA_ASSERT((plan.flags & QueryPlanFlag_Filtered) != 0);
				} else {
					GAIA_ASSERT(plan.mode == QueryPlanMode::DirectDense);
				}

				auto cacheView = queryInfo.cache_archetype_view();
				if (plan.idxFrom >= plan.idxTo)
					return;

				if (state.hasWriteArgs)
					if (!frozen(*m_storage.world()))
						::gaia::ecs::update_version(*m_worldVersion);

				const bool canSkipProcessCheck =
						!queryInfo.result_cache_may_need_prefab_filter() && (plan.flags & QueryPlanFlag_BarrierCache) == 0;
				lock(*m_storage.world());
				if constexpr (!HasFilters) {
					if (!state.hasWriteArgs && canSkipProcessCheck && plan.idxTo - plan.idxFrom >= 1024) {
						const auto terms = queryInfo.ctx().data.terms_view();
						uint32_t dataFields[MAX_ITEMS_IN_QUERY]{};
						uint32_t dataFieldCount = 0;
						if constexpr (typed_direct_chunk_data_cacheable(types)) {
							dataFieldCount = state.argCount;
							GAIA_FOR(state.argCount) {
								const auto argId = state.argIds[i];
								uint32_t fieldIdx = UINT32_MAX;
								for (uint32_t j = 0; j < terms.size(); ++j) {
									if (terms[j].id == argId && query_term_maps_to_current_archetype(terms[j]) &&
											terms[j].op != QueryOpKind::Not) {
										fieldIdx = (uint32_t)terms[j].fieldIndex;
										break;
									}
								}
								if (fieldIdx == UINT32_MAX) {
									dataFieldCount = 0;
									break;
								}
								dataFields[i] = fieldIdx;
							}
						}
						const auto chunkView = queryInfo.direct_chunk_view(plan.idxFrom, plan.idxTo, dataFields, dataFieldCount);
						const auto dataView = queryInfo.direct_chunk_data_view();
						uint32_t chunkIdx = 0;
						for (const auto& entry: chunkView) {
							if constexpr (sizeof...(T) > 1 && typed_direct_chunk_data_cacheable(types)) {
								//! Multi-field fragmented scans touch independent component arrays in many tiny chunks.
								//! Prefetch far enough ahead to overlap those cache misses with the intervening callbacks.
								constexpr uint32_t PrefetchDistance = 8;
								const auto prefetchIdx = chunkIdx + PrefetchDistance;
								if (prefetchIdx < chunkView.size()) {
									const auto& prefetchEntry = chunkView[prefetchIdx];
									if (prefetchEntry.dataOffset != UINT32_MAX) {
										const auto* pPrefetchData = &dataView[prefetchEntry.dataOffset];
										GAIA_FOR_(sizeof...(T), dataIdx) {
											if (pPrefetchData[dataIdx] != nullptr)
												gaia::prefetch(pPrefetchData[dataIdx], PrefetchHint::PREFETCH_HINT_T1);
										}
									}
								}
								++chunkIdx;
							}
							const void* pSingleData[1]{};
							const void* const* pData = nullptr;
							if (entry.pData != nullptr) {
								//! Single-arg flattened chunks store the selected field directly on the entry.
								//! Adapt it to the pointer-block shape consumed by TypedDirectChunkRun without
								//! allocating or touching the sidecar directChunkData array.
								pSingleData[0] = entry.pData;
								pData = pSingleData;
							} else if (entry.dataOffset != UINT32_MAX)
								pData = &dataView[entry.dataOffset];
							const TypedDirectChunkRun chunkRun{entry.pChunk, entry.pCompIndices, pData, entry.rowFrom, entry.rowTo};

							GAIA_PROF_SCOPE(query_func);
							run_typed_direct_chunk_rows(chunkRun, func, state, types);
						}

						unlock(*m_storage.world());
						commit_cmd_buffer_st(*m_storage.world());
						commit_cmd_buffer_mt(*m_storage.world());
						m_changedWorldVersion = *m_worldVersion;
						return;
					}
				}

				for (uint32_t i = plan.idxFrom; i < plan.idxTo; ++i) {
					const auto* pArchetype = cacheView[i];
					if (canSkipProcessCheck) {
						if GAIA_UNLIKELY (pArchetype->is_req_del())
							continue;
					} else if GAIA_UNLIKELY (!can_process_archetype_inter(queryInfo, *pArchetype, Constraints::EnabledOnly))
						continue;

					std::span<const uint8_t> indicesView;
					if constexpr (HasFilters)
						indicesView = queryInfo.indices_mapping_view(i);

					const auto& chunks = pArchetype->chunks();
					for (auto* pChunk: chunks) {
						const auto from = Iter::start_index(pChunk);
						const auto to = Iter::end_index(pChunk);
						if GAIA_UNLIKELY (from == to)
							continue;

						if constexpr (HasFilters) {
							if GAIA_UNLIKELY (!match_filters(*pChunk, queryInfo, m_changedWorldVersion, indicesView))
								continue;
						}

						GAIA_PROF_SCOPE(query_func);
						run_typed_direct_chunk_rows({pChunk, nullptr, nullptr, from, to}, func, state, types);
						if (state.hasWriteArgs)
							finish_typed_chunk_state(world, pChunk, from, to, state);
					}
				}

				unlock(*m_storage.world());
				commit_cmd_buffer_st(*m_storage.world());
				commit_cmd_buffer_mt(*m_storage.world());
				m_changedWorldVersion = *m_worldVersion;
			}

			inline void QueryImpl::run_query_on_chunks_direct_iter(
					QueryInfo& queryInfo, const QueryPlan& plan, const TypedQueryExecState& state, void* pFunc,
					void (*runChunk)(QueryImpl&, Iter& it, void*, const TypedQueryExecState&)) {
				auto& world = *queryInfo.world();
				GAIA_ASSERT(plan.mode == QueryPlanMode::DirectDense);
				GAIA_ASSERT(!queryInfo.has_filters());
				auto cacheView = queryInfo.cache_archetype_view();
				if (plan.idxFrom >= plan.idxTo)
					return;

				if (state.hasWriteArgs)
					if (!frozen(*m_storage.world()))
						::gaia::ecs::update_version(*m_worldVersion);

				lock(*m_storage.world());
				Iter it;
				it.init_query_state(queryInfo.world(), Constraints::EnabledOnly, false);
				it.set_query_access(&queryInfo.ctx().data);
				const Archetype* pLastArchetype = nullptr;
				for (uint32_t i = plan.idxFrom; i < plan.idxTo; ++i) {
					const auto* pArchetype = cacheView[i];
					if GAIA_UNLIKELY (!can_process_archetype_inter(queryInfo, *pArchetype, Constraints::EnabledOnly))
						continue;

					const auto& chunks = pArchetype->chunks();
					for (auto* pChunk: chunks) {
						const auto from = Iter::start_index(pChunk);
						const auto to = Iter::end_index(pChunk);
						if GAIA_UNLIKELY (from == to)
							continue;

						GAIA_PROF_SCOPE(query_func);
						if (pArchetype != pLastArchetype) {
							it.set_archetype(pArchetype);
							pLastArchetype = pArchetype;
						}
						it.set_chunk(pChunk, from, to);
						it.set_group_id(0);
						it.ctx(m_ctx);
						runChunk(*this, it, pFunc, state);
						finish_typed_chunk_state(world, pChunk, from, to, state);
					}
				}

				unlock(*m_storage.world());
				commit_cmd_buffer_st(*m_storage.world());
				commit_cmd_buffer_mt(*m_storage.world());
				m_changedWorldVersion = *m_worldVersion;
			}

			inline void QueryImpl::run_query_on_chunks_direct(
					QueryInfo& queryInfo, const QueryPlan& plan, const TypedQueryExecState& state, void* pFunc,
					void (*runChunk)(QueryImpl&, Iter& it, void*, const TypedQueryExecState&)) {
				auto& world = *queryInfo.world();
				auto cacheView = queryInfo.cache_archetype_view();
				if (plan.idxFrom >= plan.idxTo)
					return;

				if (state.hasWriteArgs)
					if (!frozen(*m_storage.world()))
						::gaia::ecs::update_version(*m_worldVersion);

				GAIA_ASSERT(plan.mode == QueryPlanMode::DirectDense);
				const bool hasFilters = (plan.flags & QueryPlanFlag_Filtered) != 0;

				lock(*m_storage.world());
				Iter it;
				it.init_query_state(queryInfo.world(), Constraints::EnabledOnly, false);
				it.set_query_access(&queryInfo.ctx().data);
				const Archetype* pLastArchetype = nullptr;

				for (uint32_t i = plan.idxFrom; i < plan.idxTo; ++i) {
					const auto* pArchetype = cacheView[i];
					if GAIA_UNLIKELY (!can_process_archetype_inter(queryInfo, *pArchetype, Constraints::EnabledOnly))
						continue;

					std::span<const uint8_t> indicesView;
					if (hasFilters)
						indicesView = queryInfo.indices_mapping_view(i);

					const auto& chunks = pArchetype->chunks();
					for (auto* pChunk: chunks) {
						const auto from = Iter::start_index(pChunk);
						const auto to = Iter::end_index(pChunk);
						if GAIA_UNLIKELY (from == to)
							continue;

						if (hasFilters) {
							if GAIA_UNLIKELY (!match_filters(*pChunk, queryInfo, m_changedWorldVersion, indicesView))
								continue;
						}

						GAIA_PROF_SCOPE(query_func);
						if (pArchetype != pLastArchetype) {
							it.set_archetype(pArchetype);
							pLastArchetype = pArchetype;
						}
						it.set_chunk(pChunk, from, to);
						it.set_group_id(0);
						it.ctx(m_ctx);
						runChunk(*this, it, pFunc, state);
						finish_typed_chunk_state(world, pChunk, from, to, state);
					}
				}

				unlock(*m_storage.world());
				commit_cmd_buffer_st(*m_storage.world());
				commit_cmd_buffer_mt(*m_storage.world());
				m_changedWorldVersion = *m_worldVersion;
			}

			template <QueryExecType ExecType>
			inline void QueryImpl::each_inter(
					QueryInfo& queryInfo, const QueryPlan& plan, void* pFunc, const TypedQueryExecState& state,
					const TypedQueryErasedOps& ops) {
				if (plan.mode == QueryPlanMode::Empty)
					return;

				if (plan.mode == QueryPlanMode::EntitySeed) {
					GAIA_PROF_SCOPE(query_func);
					each_direct_inter(queryInfo, Constraints::EnabledOnly, pFunc, state, ops);
					return;
				}

				if (state.canUseDirectChunkEval) {
					if constexpr (ExecType == QueryExecType::Default) {
						if (plan.mode == QueryPlanMode::DirectDense) {
							run_query_on_chunks_direct(queryInfo, plan, state, pFunc, ops.runDirectFastChunk);
							return;
						}
					}
					TypedDirectChunkCallback cb{this, pFunc, &state, ops.runDirectChunk};
					run_query_on_chunks<ExecType, IterModeEnabled>(queryInfo, cb);
				} else {
					TypedMappedChunkCallback cb{this, &queryInfo, pFunc, &state, ops.runMappedChunk};
					run_query_on_chunks<ExecType, IterModeEnabled>(queryInfo, cb);
				}
			}

			template <QueryExecType ExecType, typename Func>
			inline void QueryImpl::each_typed_inter(QueryInfo& queryInfo, Func func) {
				using InputArgs = decltype(core::func_args(&Func::operator()));

#if GAIA_ASSERT_ENABLED
				GAIA_ASSERT(typed_query_args_match_query(queryInfo, InputArgs{}));
#endif
				auto& world = *const_cast<World*>(queryInfo.world());
				TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
				const auto argCount = init_typed_query_arg_metas(metas, world, InputArgs{});
				const auto state = build_typed_query_exec_state(world, queryInfo, metas, argCount);
				const auto plan = prepare_query_plan(queryInfo, state);
				if constexpr (ExecType == QueryExecType::Default) {
					if constexpr (typed_query_arg_list_uses_sparse_storage_v<InputArgs>) {
						if (plan.mode == QueryPlanMode::EntitySeed) {
							run_query_on_sparse_entities_typed(queryInfo, state, func, InputArgs{});
							return;
						}
						if (plan.mode == QueryPlanMode::SparseDense) {
							if ((plan.flags & QueryPlanFlag_Filtered) != 0)
								run_query_on_chunks_sparse_typed<true>(queryInfo, plan, state, func, InputArgs{});
							else
								run_query_on_chunks_sparse_typed<false>(queryInfo, plan, state, func, InputArgs{});
							return;
						}
					}
					if (plan.mode == QueryPlanMode::DirectDense) {
						if ((plan.flags & QueryPlanFlag_Filtered) != 0)
							run_query_on_chunks_direct_typed<true>(queryInfo, plan, state, func, InputArgs{});
						else
							run_query_on_chunks_direct_typed<false>(queryInfo, plan, state, func, InputArgs{});
						return;
					}
				}

				TypedQueryErasedOps ops;
				ops.runDirectFastChunk = typed_run_direct_fast_chunk_ptr<Func>(InputArgs{});
				ops.runDirectChunk = typed_run_direct_chunk_ptr<Func>(InputArgs{});
				ops.runMappedChunk = typed_run_mapped_chunk_ptr<Func>(InputArgs{});
				ops.invokeInherited = typed_invoke_inherited_ptr<Func>(InputArgs{});
				ops.needsInheritedArgIds = state.needsInheritedArgIds;
				each_inter<ExecType>(queryInfo, plan, &func, state, ops);
			}

			inline void QueryImpl::each_typed_erased(
					QueryExecType execType, void* pFunc, const TypedQueryExecState& state, const TypedQueryErasedOps& ops) {
#if GAIA_ASSERT_ENABLED
				const QueryExecScope execScope(m_execTracker);
#endif
				auto& queryInfo = fetch();
				match_all(queryInfo);
				const auto plan = prepare_query_plan(queryInfo, state);
				if (execType == QueryExecType::Default && ops.runSparsePlan != nullptr &&
						(plan.mode == QueryPlanMode::SparseDense || plan.mode == QueryPlanMode::EntitySeed)) {
					ops.runSparsePlan(*this, queryInfo, plan, pFunc, state);
					return;
				}

				switch (execType) {
					case QueryExecType::Parallel:
						each_inter<QueryExecType::Parallel>(queryInfo, plan, pFunc, state, ops);
						break;
					case QueryExecType::ParallelPerf:
						each_inter<QueryExecType::ParallelPerf>(queryInfo, plan, pFunc, state, ops);
						break;
					case QueryExecType::ParallelEff:
						each_inter<QueryExecType::ParallelEff>(queryInfo, plan, pFunc, state, ops);
						break;
					default:
						each_inter<QueryExecType::Default>(queryInfo, plan, pFunc, state, ops);
						break;
				}
			}

			template <typename Func, std::enable_if_t<!detail::is_query_iter_callback_v<Func>, int>>
			inline void QueryImpl::each(Func func) {
				each(func, QueryExecType::Default);
			}

			template <typename Func, std::enable_if_t<!detail::is_query_iter_callback_v<Func>, int>>
			inline void QueryImpl::each(Func func, QueryExecType execType) {
#if GAIA_ASSERT_ENABLED
				const QueryExecScope execScope(m_execTracker);
#endif
				auto& queryInfo = fetch();
				match_all(queryInfo);

				switch (execType) {
					case QueryExecType::Parallel:
						each_typed_inter<QueryExecType::Parallel>(queryInfo, func);
						break;
					case QueryExecType::ParallelPerf:
						each_typed_inter<QueryExecType::ParallelPerf>(queryInfo, func);
						break;
					case QueryExecType::ParallelEff:
						each_typed_inter<QueryExecType::ParallelEff>(queryInfo, func);
						break;
					default:
						each_typed_inter<QueryExecType::Default>(queryInfo, func);
						break;
				}
			}

			template <QueryExecType ExecType>
			inline void QueryImpl::each_iter_inter_erased(
					QueryInfo& queryInfo, const QueryPlan& plan, void* pFunc, const TypedQueryExecState& state,
					void (*runDirectFastChunk)(QueryImpl&, Iter&, void*, const TypedQueryExecState&),
					void (*runMappedChunk)(QueryImpl&, const QueryInfo&, Iter&, void*, const TypedQueryExecState&)) {
				TypedIterErasedCallback cb{this, pFunc, &state, runDirectFastChunk, runMappedChunk};

				if (plan.mode == QueryPlanMode::Empty)
					return;

				if (plan.mode == QueryPlanMode::EntitySeed) {
					each_direct_iter_inter(queryInfo, Constraints::EnabledOnly, cb);
					return;
				}

				if constexpr (ExecType == QueryExecType::Default) {
					if (plan.mode == QueryPlanMode::DirectDense) {
						run_query_on_chunks_direct_iter(queryInfo, plan, state, pFunc, runDirectFastChunk);
						return;
					}
				}

				run_query_on_chunks<ExecType, IterModeEnabled>(queryInfo, cb);
			}

			inline void QueryImpl::each_iter_erased(
					QueryExecType execType, void* pFunc, const TypedQueryExecState& state,
					void (*runDirectFastChunk)(QueryImpl&, Iter&, void*, const TypedQueryExecState&),
					void (*runMappedChunk)(QueryImpl&, const QueryInfo&, Iter&, void*, const TypedQueryExecState&)) {
#if GAIA_ASSERT_ENABLED
				const QueryExecScope execScope(m_execTracker);
#endif
				auto& queryInfo = fetch();
				match_all(queryInfo);
				const auto plan = prepare_query_plan(queryInfo, state);

				switch (execType) {
					case QueryExecType::Parallel:
						each_iter_inter_erased<QueryExecType::Parallel>(
								queryInfo, plan, pFunc, state, runDirectFastChunk, runMappedChunk);
						break;
					case QueryExecType::ParallelPerf:
						each_iter_inter_erased<QueryExecType::ParallelPerf>(
								queryInfo, plan, pFunc, state, runDirectFastChunk, runMappedChunk);
						break;
					case QueryExecType::ParallelEff:
						each_iter_inter_erased<QueryExecType::ParallelEff>(
								queryInfo, plan, pFunc, state, runDirectFastChunk, runMappedChunk);
						break;
					default:
						each_iter_inter_erased<QueryExecType::Default>(
								queryInfo, plan, pFunc, state, runDirectFastChunk, runMappedChunk);
						break;
				}
			}

			//! Runs typed arguments over a coordinator-filtered row range without query matching.
			//! \tparam Func Typed callback.
			//! \tparam T Callback argument types.
			//! \param it Prepared iterator.
			//! \param func Callback copy local to this scheduler invocation.
			//! \param state Coordinator-prepared argument metadata and sparse store bindings.
			//! \param types Callback type list.
			template <typename Func, typename... T>
			inline void run_prepared_typed_chunk(
					Iter& it, Func& func, const TypedQueryExecState& state, core::func_type_list<T...> types) {
				if constexpr (typed_query_args_use_sparse_storage_v<T...>) {
					if (state.canUseSparseChunkEval) {
						run_typed_sparse_chunk_rows(
								const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), func, state, types);
						finish_typed_chunk_state(*it.world(), const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), state);
						return;
					}
				}

				if (state.canUseDirectChunkEval) {
					TypedDirectChunkRun chunkRun{};
					chunkRun.pChunk = const_cast<Chunk*>(it.chunk());
					chunkRun.from = it.row_begin();
					chunkRun.to = it.row_end();
					run_typed_direct_chunk_rows(chunkRun, func, state, types);
					finish_typed_chunk_state(*it.world(), chunkRun.pChunk, chunkRun.from, chunkRun.to, state);
					return;
				}

				run_typed_chunk_views(
						nullptr, it, &func, false, noop_row_done,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template sview_auto<T>())...>, T...>,
						&invoke_typed_query_row_erased<
								Func, std::tuple<decltype(std::declval<Iter&>().template view_auto_any<T>())...>, T...>,
						types);
				finish_typed_chunk_state(*it.world(), const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), state);
				it.clear_touched_writes();
			}

			//! Resolves one payload owner on the coordinator, never on a worker.
			//! \tparam T Callback argument type.
			//! \tparam W World type.
			//! \param world Owning world.
			//! \param entity Matched entity.
			//! \param state Bound argument metadata.
			//! \param index Argument index.
			//! \return Resolved source, with relative rows for direct table payloads.
			template <typename T, typename W>
			inline QueryImpl::QueryJobArgData
			prepare_job_typed_arg(W& world, Entity entity, const TypedQueryExecState& state, uint32_t index) {
				QueryImpl::QueryJobArgData out{};
				using U = typename actual_type_t<T>::Type;
				if constexpr (!std::is_same_v<U, Entity>) {
					const bool isFixedSrc = state.srcEntities[index] != EntityBad;
					auto owner = isFixedSrc ? state.srcEntities[index] : entity;
					if (!world.has_direct(owner, state.argIds[index])) {
						const auto inherited = detail::world_inherited_id_owner(world, owner, state.argIds[index]);
						if (inherited != EntityBad)
							owner = inherited;
					}

					const auto& ec = world.fetch(owner);
					out.chunk = ec.pChunk;
					out.row = ec.row;
					if constexpr (uses_ct_sparse_storage_v<T>)
						out.sparseData = world_typed_sparse_store_try_get<U>(state.sparseStores[index], owner);
					else if (state.sparseFlags[index]) {
						if constexpr (!std::is_empty_v<U> && !mem::is_soa_layout_v<U>)
							out.sparseData = &world_query_entity_arg_by_id_raw<const U&>(world, owner, state.argIds[index]);
					} else
						out.rowRelative = !isFixedSrc && owner == entity;
				}

				return out;
			}

			//! Appends one binding per argument, expanding only row-varying sparse sources.
			//! Fragmenting inherited sources share an owner throughout the chunk. Non-fragmenting
			//! sparse overrides can differ per entity and must be resolved before workers start.
			//! \tparam W World type.
			//! \tparam T Callback argument types.
			//! \tparam I Argument indices.
			//! \param world Owning world.
			//! \param batch Prepared chunk range.
			//! \param state Bound argument metadata.
			//! \param out Owned binding buffer. Offsets survive reallocation.
			template <typename W, typename Batch, typename... T, size_t... I>
			inline void prepare_job_typed_args(
					W& world, const Batch& batch, const TypedQueryExecState& state, cnt::darray<QueryImpl::QueryJobArgData>& out,
					core::func_type_list<T...>, std::index_sequence<I...>) {
				const auto start = (uint32_t)out.size();
				out.resize(start + sizeof...(T));
				const auto entities = batch.pChunk->entity_view();
				(([&]() {
					 out[start + I] = prepare_job_typed_arg<T>(world, entities[batch.from], state, I);
					 if (state.srcEntities[I] == EntityBad && (uses_ct_sparse_storage_v<T> || state.sparseFlags[I])) {
						 const bool perRow =
								 world.has(state.argIds[I], DontFragment) || world.has_direct(entities[batch.from], state.argIds[I]);
						 if (perRow && batch.to - batch.from > 1) {
							 const auto first = (uint32_t)out.size();
							 out.resize(first + batch.to - batch.from);
							 out[first] = out[start + I];
							 out[start + I].rowBindingOffset = first - (start + I);
							 for (uint32_t row = batch.from + 1; row < batch.to; ++row)
								 out[first + row - batch.from] = prepare_job_typed_arg<T>(world, entities[row], state, I);
						 }
					 }
				 }()),
				 ...);
			}

			//! Returns true when every non-Entity typed argument in \a state is stored directly as a dense,
			//! fragmenting column in every matched batch's chunk (no prefab inheritance, sparse, or non-fragmenting lookup).
			//! Runs in O(archetypes * argCount) instead of O(entities * argCount).
			template <typename Batch>
			GAIA_NODISCARD inline bool batches_have_all_typed_args_direct(
					const World& world, const TypedQueryExecState& state, std::span<const Batch> batches) {
				if (state.hasFixedSrcTerms)
					return false;

				for (uint32_t i = 0; i < state.argCount; ++i) {
					const auto argId = state.argIds[i];
					if (argId == EntityBad)
						continue;
					if (argId.pair() || world_component_uses_sparse_storage(world, argId) ||
							world_component_is_non_fragmenting(world, argId))
						return false;
				}

				const Archetype* pLastArch = nullptr;
				for (const auto& batch: batches) {
					if (batch.pArchetype == pLastArch)
						continue;
					pLastArch = batch.pArchetype;
					for (uint32_t i = 0; i < state.argCount; ++i) {
						const auto argId = state.argIds[i];
						if (argId == EntityBad)
							continue;
						if (batch.pChunk->find_comp_idx(argId) == BadIndex)
							return false;
					}
				}
				return true;
			}

			//! Reads an already-resolved payload without world/cache access or structural writes.
			//! \tparam T Callback argument type.
			//! \param entity Matched entity for Entity arguments.
			//! \param binding Coordinator-resolved payload source.
			//! \param rowOffset Row relative to the prepared range start.
			//! \return Typed callback argument.
			template <typename T>
			inline decltype(auto)
			job_typed_arg(Entity entity, const QueryImpl::QueryJobArgData& binding, uint32_t rowOffset) {
				const auto& arg = binding.rowBindingOffset != 0 ? (&binding)[binding.rowBindingOffset + rowOffset] : binding;
				using U = typename actual_type_t<T>::Type;
				using Original = typename actual_type_t<T>::TypeOriginal;
				if constexpr (std::is_same_v<U, Entity>) {
					return entity;
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					GAIA_ASSERT(arg.sparseData != nullptr);
					if constexpr (core::is_mut_v<Original>)
						return *static_cast<U*>(const_cast<void*>(arg.sparseData));
					else
						return *static_cast<const U*>(arg.sparseData);
				} else if constexpr (!mem::is_soa_layout_v<U>) {
					if (arg.sparseData != nullptr) {
						if constexpr (core::is_mut_v<Original>)
							return *static_cast<U*>(const_cast<void*>(arg.sparseData));
						else
							return *static_cast<const U*>(arg.sparseData);
					}
					const auto row = (uint16_t)(arg.row + (arg.rowRelative ? rowOffset : 0));
					auto view = arg.chunk->template sview_auto<T>(row, (uint16_t)(row + 1));
					return typed_direct_chunk_arg_at<T>(view, 0, row);
				} else {
					const auto row = (uint16_t)(arg.row + (arg.rowRelative ? rowOffset : 0));
					auto view = arg.chunk->template sview_auto<T>(row, (uint16_t)(row + 1));
					return typed_direct_chunk_arg_at<T>(view, 0, row);
				}
			}

			//! Invokes typed rows using immutable coordinator bindings.
			//! \tparam Func Callback type.
			//! \tparam T Callback arguments.
			//! \tparam I Argument indices.
			//! \param it Prepared range.
			//! \param func Worker-local callback copy.
			//! \param args Per-argument payload bindings and optional sparse row arrays.
			template <typename Func, typename... T, size_t... I>
			inline void run_job_typed_args(
					Iter& it, Func& func, const QueryImpl::QueryJobArgData* args, core::func_type_list<T...>,
					std::index_sequence<I...>) {
				const auto entities = it.chunk()->entity_view();
				for (uint32_t row = it.row_begin(); row < it.row_end(); ++row) {
					func(job_typed_arg<T>(entities[row], args[I], row - it.row_begin())...);
				}
			}

			//! Deduces argument indices for coordinator preparation.
			template <typename W, typename Batch, typename... T>
			inline void prepare_job_typed_args(
					W& world, const Batch& batch, const TypedQueryExecState& state, cnt::darray<QueryImpl::QueryJobArgData>& out,
					core::func_type_list<T...> types) {
				prepare_job_typed_args(world, batch, state, out, types, std::index_sequence_for<T...>{});
			}

			//! Deduces argument indices for prepared worker dispatch.
			template <typename Func, typename... T>
			inline void run_job_typed_args(
					Iter& it, Func& func, const QueryImpl::QueryJobArgData* args, core::func_type_list<T...> types) {
				run_job_typed_args(it, func, args, types, std::index_sequence_for<T...>{});
			}

			template <typename Func>
			inline SchedJob QueryImpl::job(Func func, QueryExecType execType, QueryJobStatus* status) {
#if GAIA_ASSERT_ENABLED
				const QueryExecScope execScope(m_execTracker);
#endif
				if (status != nullptr)
					*status = QueryJobStatus::InvalidMode;
				if (execType != QueryExecType::Default && execType != QueryExecType::Parallel &&
						execType != QueryExecType::ParallelPerf && execType != QueryExecType::ParallelEff)
					return {};

				// Prepared execution must never use the scheduler's eager fallback.
				if (status != nullptr)
					*status = QueryJobStatus::UnsupportedScheduler;
				const auto& scheduler = sched_resolve(world_sched(*m_storage.world()));
				if (scheduler.submit == nullptr || scheduler.wait == nullptr || scheduler.del == nullptr)
					return {};

				if (execType == QueryExecType::Default ? scheduler.add == nullptr : scheduler.add_par == nullptr)
					return {};

				auto& queryInfo = fetch();
				match_all(queryInfo);
				sync_uncached_caches(queryInfo);
				const auto plan = prepare_query_plan(queryInfo, Constraints::EnabledOnly);

				const auto addPrepared = [&](auto callback, const TypedQueryExecState* typedState = nullptr,
																		 void (*prepareArgs)(
																				 World&, const ChunkBatch&, const TypedQueryExecState&,
																				 cnt::darray<QueryJobArgData>&) = nullptr) -> SchedJob {
					if (plan.mode == QueryPlanMode::Empty) {
						if (status != nullptr)
							*status = QueryJobStatus::Empty;
						m_changedWorldVersion = *m_worldVersion;
						return {};
					}

					if (!frozen(*m_storage.world()))
						::gaia::ecs::update_version(*m_worldVersion);
					m_batches.clear();

					if (plan.mode == QueryPlanMode::EntitySeed) {
						DirectQueryScratchScope scratchScope;
						auto& world = *m_storage.world();
						const auto seedInfo = build_direct_entity_seed(world, queryInfo, scratchScope.scratch);
						for (auto entity: scratchScope.scratch.entities) {
							if (!match_direct_entity_constraints(world, queryInfo, entity, Constraints::EnabledOnly))
								continue;
							if (!match_direct_entity_terms(world, entity, queryInfo, seedInfo))
								continue;

							const auto& ec = ::gaia::ecs::fetch(world, entity);
							// Preserve seed order while joining adjacent typed rows from the same chunk.
							if (typedState != nullptr && !m_batches.empty()) {
								auto& previous = m_batches.back();
								if (previous.pChunk == ec.pChunk && previous.to == ec.row) {
									previous.to = (uint16_t)(ec.row + 1);
									continue;
								}
							}
							m_batches.push_back(
									{ec.pArchetype, ec.pChunk, nullptr, queryInfo.inherited_data_view(ec.pArchetype), 0, ec.row,
									 (uint16_t)(ec.row + 1)});
						}
					} else if ((plan.flags & QueryPlanFlag_Filtered) != 0)
						collect_runtime_parallel_batches<true>(queryInfo, plan, Constraints::EnabledOnly);
					else
						collect_runtime_parallel_batches<false>(queryInfo, plan, Constraints::EnabledOnly);

					// Fast path: when all typed arguments live directly as dense chunk columns on every matched archetype,
					// skip the O(entities) override scan and per-batch inherited arg bindings completely.
					const bool allTypedDirect =
							typedState != nullptr && !m_batches.empty() &&
							batches_have_all_typed_args_direct(
									*m_storage.world(), *typedState, std::span<const ChunkBatch>{m_batches.data(), m_batches.size()});
					auto* effectivePrepareArgs = allTypedDirect ? nullptr : prepareArgs;

					// Missing inherited overrides are rejected for both table and sparse storage.
					// Preparation may run while sibling jobs already pin chunks, so materializing
					// overrides here would invalidate their bindings (or reallocate sparse stores).
					if (!allTypedDirect && typedState != nullptr && typedState->hasInheritedTerms && typedState->hasWriteArgs) {
						for (const auto& batch: m_batches) {
							for (uint32_t row = batch.from; row < batch.to; ++row) {
								const auto entity = batch.pChunk->entity_view()[row];
								for (uint32_t i = 0; i < typedState->argCount; ++i) {
									if (typedState->writeFlags[i]) {
										const Entity ownerCheck =
												typedState->srcEntities[i] != EntityBad ? typedState->srcEntities[i] : entity;
										if (!world_has_entity_term_direct(*m_storage.world(), ownerCheck, typedState->argIds[i])) {
											m_batches.clear();
											if (status != nullptr)
												*status = QueryJobStatus::MissingOverride;
											return {};
										}
									}
								}
							}
						}
					}

					const bool empty = m_batches.empty();
					SchedJob out;
					using Callback = decltype(callback);
					switch (execType) {
						case QueryExecType::Default:
							out = add_parallel_query_job<Callback, IterModeEnabled, QueryExecType::Default>(
									GAIA_MOV(callback), queryInfo, typedState != nullptr ? typedState->argCount : 0, typedState,
									effectivePrepareArgs);
							break;
						case QueryExecType::Parallel:
							out = add_parallel_query_job<Callback, IterModeEnabled, QueryExecType::Parallel>(
									GAIA_MOV(callback), queryInfo, typedState != nullptr ? typedState->argCount : 0, typedState,
									effectivePrepareArgs);
							break;
						case QueryExecType::ParallelPerf:
							out = add_parallel_query_job<Callback, IterModeEnabled, QueryExecType::ParallelPerf>(
									GAIA_MOV(callback), queryInfo, typedState != nullptr ? typedState->argCount : 0, typedState,
									effectivePrepareArgs);
							break;
						case QueryExecType::ParallelEff:
							out = add_parallel_query_job<Callback, IterModeEnabled, QueryExecType::ParallelEff>(
									GAIA_MOV(callback), queryInfo, typedState != nullptr ? typedState->argCount : 0, typedState,
									effectivePrepareArgs);
							break;
					}
					if (status != nullptr)
						*status = empty ? QueryJobStatus::Empty : QueryJobStatus::Ready;
					return out;
				};

				if constexpr (detail::is_query_iter_callback_v<Func>) {
					return addPrepared(
							[func = GAIA_MOV(func), pInfo = &queryInfo, ctx = m_ctx](Iter& it, const QueryJobArgData*) mutable {
								it.ctx(ctx);
								it.set_query_access(&pInfo->ctx().data);
								func(it);
							});
				} else {
					using InputArgs = decltype(core::func_args(&Func::operator()));
#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT(typed_query_args_match_query(queryInfo, InputArgs{}));
#endif
					TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
					const auto argCount = init_typed_query_arg_metas(metas, *m_storage.world(), InputArgs{});
					auto state = build_typed_query_exec_state(*m_storage.world(), queryInfo, metas, argCount);

					if (state.hasSparseArgs)
						bind_typed_sparse_stores(state, *m_storage.world(), InputArgs{});

					const bool needsPreparedArgs = state.hasInheritedTerms || state.hasFixedSrcTerms || state.hasSparseArgs;
					return addPrepared(
							[func = GAIA_MOV(func), pInfo = &queryInfo, ctx = m_ctx, state](Iter& it, const QueryJobArgData* args) mutable {
								it.ctx(ctx);
								it.set_query_access(&pInfo->ctx().data);
								if (args != nullptr) {
									run_job_typed_args(it, func, args, InputArgs{});
									finish_typed_chunk_state(*it.world(), const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), state);
								} else run_prepared_typed_chunk(it, func, state, InputArgs{});
							},
							&state,
							needsPreparedArgs
									? +[](World& world, const ChunkBatch& batch, const TypedQueryExecState& bound,
												cnt::darray<QueryJobArgData>& out) {
											prepare_job_typed_args(world, batch, bound, out, InputArgs{});
										}
									: nullptr);
				}
			}

			template <typename Func>
			inline void QueryImpl::each_iter(Iter& it, Func func) {
				using InputArgs = decltype(core::func_args(&Func::operator()));
				auto& queryInfo = fetch();

#if GAIA_ASSERT_ENABLED
				GAIA_ASSERT(typed_query_args_match_query(queryInfo, InputArgs{}));
#endif
				TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
				const auto argCount = init_typed_query_arg_metas(metas, *it.world(), InputArgs{});
				const auto state = build_typed_query_exec_state(*it.world(), queryInfo, metas, argCount);
				it.ctx(m_ctx);
				each_iter_dispatch(queryInfo, it, func, state, InputArgs{});
			}

			inline void QueryImpl::each_iter_erased(
					Iter& it, void* pFunc, const TypedQueryExecState& state,
					void (*runDirectFastChunk)(QueryImpl&, Iter&, void*, const TypedQueryExecState&),
					void (*runMappedChunk)(QueryImpl&, const QueryInfo&, Iter&, void*, const TypedQueryExecState&)) {
				auto& queryInfo = fetch();
				it.ctx(m_ctx);
				it.set_query_access(&queryInfo.ctx().data);
				if (state.canUseDirectChunkEval) {
					runDirectFastChunk(*this, it, pFunc, state);
					finish_typed_chunk_state(*it.world(), const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), state);
				} else
					runMappedChunk(*this, queryInfo, it, pFunc, state);
			}

			inline void QueryImpl::each_direct_inter(
					QueryInfo& queryInfo, Constraints constraints, void* pFunc, const TypedQueryExecState& state,
					const TypedQueryErasedOps& ops) {
				auto& world = *queryInfo.world();
				const auto plan = direct_entity_seed_plan(world, queryInfo);
				const bool hasWriteTerms = queryInfo.ctx().data.readWriteMask != 0;
				if ((hasWriteTerms || state.hasWriteArgs) && !frozen(world))
					::gaia::ecs::update_version(*m_worldVersion);

				auto exec_direct_entity = [&](Entity entity) {
					uint8_t indices[ChunkHeader::MAX_COMPONENTS];
					Entity termIds[ChunkHeader::MAX_COMPONENTS];
					Iter it;
					it.set_constraints(constraints);
					init_direct_entity_iter(queryInfo, world, entity, it, indices, termIds);
					it.ctx(m_ctx);
					if (state.canUseDirectChunkEval)
						ops.runDirectChunk(*this, it, pFunc, state);
					else
						ops.runMappedChunk(*this, queryInfo, it, pFunc, state);
				};

				auto exec_entity = [&](Entity entity) {
					if (ops.needsInheritedArgIds && state.hasInheritedTerms) {
						ops.invokeInherited(world, entity, state, pFunc);
						finish_typed_query_args_by_id(world, entity, state);
						return;
					}

					exec_direct_entity(entity);
				};

				if (!hasWriteTerms && !plan.preferOrSeed) {
					const auto* pSeedTerm = find_direct_all_seed_term(queryInfo, plan);
					if (pSeedTerm != nullptr && can_use_direct_seed_run_cache(world, queryInfo, *pSeedTerm)) {
						DirectEntitySeedInfo seedInfo{};
						seedInfo.seededAllTerm = pSeedTerm->id;
						seedInfo.seededAllMatchKind = pSeedTerm->matchKind;
						seedInfo.seededFromAll = true;
						if (!state.hasInheritedTerms) {
							const auto runs = cached_direct_seed_runs(queryInfo, *pSeedTerm, seedInfo, constraints);
							if (state.canUseDirectChunkEval) {
								Iter it;
								it.init_query_state(&world, constraints, false);
								it.set_query_access(&queryInfo.ctx().data);
								const Archetype* pLastArchetype = nullptr;
								for (const auto& run: runs) {
									if (run.pArchetype != pLastArchetype) {
										it.set_archetype(run.pArchetype);
										pLastArchetype = run.pArchetype;
									}
									it.set_chunk(run.pChunk, run.from, run.to);
									it.set_group_id(0);
									it.ctx(m_ctx);
									ops.runDirectChunk(*this, it, pFunc, state);
								}
							} else {
								Iter it;
								it.init_query_state(&world, constraints, false);
								it.set_query_access(&queryInfo.ctx().data);
								const Archetype* pLastArchetype = nullptr;
								uint8_t indices[ChunkHeader::MAX_COMPONENTS];
								Entity termIds[ChunkHeader::MAX_COMPONENTS];
								for (const auto& run: runs) {
									const auto& ec = ::gaia::ecs::fetch(world, run.pChunk->entity_view()[run.from]);
									init_direct_entity_iter(queryInfo, world, ec, it, indices, termIds, pLastArchetype);
									it.set_chunk(run.pChunk, run.from, run.to);
									it.set_group_id(0);
									it.ctx(m_ctx);
									ops.runMappedChunk(*this, queryInfo, it, pFunc, state);
								}
							}
						} else {
							const auto entities = cached_direct_seed_chunk_entities(queryInfo, *pSeedTerm, seedInfo, constraints);
							for (const auto entity: entities)
								exec_entity(entity);
						}
						finish_unlocked_each();
						return;
					}
				}

				auto walk_entities = [&](auto&& execEntity) {
					if (hasWriteTerms) {
						DirectQueryScratchScope scratchScope;
						auto& scratch = scratchScope.scratch;
						const auto seedInfo = build_direct_entity_seed(world, queryInfo, scratch);
						for (const auto entity: scratch.entities) {
							if (!match_direct_entity_constraints(world, queryInfo, entity, constraints))
								continue;
							if (!match_direct_entity_terms(world, entity, queryInfo, seedInfo))
								continue;
							execEntity(entity);
						}
						return;
					}

					if (plan.preferOrSeed) {
						each_direct_or_union(world, queryInfo, constraints, [&](Entity entity) {
							execEntity(entity);
							return true;
						});
						return;
					}

					(void)each_direct_all_seed(world, queryInfo, plan, constraints, [&](Entity entity) {
						execEntity(entity);
						return true;
					});
				};

				walk_entities(exec_entity);
				finish_unlocked_each();
			}

			template <typename Func, std::enable_if_t<!detail::is_query_walk_core_callback_v<Func>, int>>
			inline void QueryImpl::each_walk(Func func, Entity relation, TravOrder order, Constraints constraints) {
#if GAIA_ASSERT_ENABLED
				const QueryExecScope execScope(m_execTracker);
#endif
				auto& queryInfo = fetch();
				match_all(queryInfo);
				const auto ordered = ordered_entities_walk(queryInfo, relation, order, constraints);

				using InputArgs = decltype(core::func_args(&Func::operator()));
				GAIA_ASSERT(typed_query_args_match_query(queryInfo, InputArgs{}));
				const bool canWalkTyped =
						can_use_direct_target_eval(queryInfo) ||
						((queryInfo.ctx().data.flags & QueryCtx::QueryFlags::HasVariableTerms) == 0 &&
						 !queryInfo.ctx().data.deps.has_dep_flag(QueryCtx::DependencyHasTraversalTerms));
				GAIA_ASSERT(canWalkTyped);
				if (!canWalkTyped)
					return;

				auto& world = *queryInfo.world();
				TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
				const auto argCount = init_typed_query_arg_metas(metas, world, InputArgs{});
				const auto state = build_typed_query_exec_state(world, queryInfo, metas, argCount);
				if (state.hasWriteArgs && !frozen(world))
					::gaia::ecs::update_version(*m_worldVersion);
				if (state.canUseDirectChunkEval) {
					each_walk_dispatch_direct(*this, queryInfo, ordered, constraints, func, state, InputArgs{});
				} else {
					each_walk_dispatch_mapped(*this, queryInfo, ordered, constraints, func, state, InputArgs{});
				}
				m_changedWorldVersion = *m_worldVersion;
			}

			template <bool UseFilters, typename ContainerOut>
			inline void QueryImpl::arr_inter(QueryInfo& queryInfo, ContainerOut& outArray, Constraints constraints) {
				using ContainerItemType = typename ContainerOut::value_type;
				auto& world = *queryInfo.world();
				const auto meta = typed_query_arg_meta<ContainerItemType>(world);
				const auto srcEntity = meta.isEntity ? EntityBad : ChunkIterImpl::resolve_fixed_term_src(queryInfo.ctx().data, meta.termId);

				if constexpr (!UseFilters) {
					if (m_groupIdSet == 0 && can_use_direct_entity_seed_eval(queryInfo)) {
						const auto plan = direct_entity_seed_plan(world, queryInfo);
						if (plan.preferOrSeed) {
							each_direct_or_union(world, queryInfo, constraints, [&](Entity entity) {
								typed_arr_push(world, srcEntity != EntityBad ? srcEntity : entity, outArray);
							});
							return;
						}

						(void)each_direct_all_seed(world, queryInfo, plan, constraints, [&](Entity entity) {
							typed_arr_push(world, srcEntity != EntityBad ? srcEntity : entity, outArray);
							return true;
						});

						return;
					}
				}

				const DirectChunkArgEvalDesc desc{meta.termId, meta.isEntity, meta.isPair, meta.usesSparseStorage};
				Iter it;
				it.init_query_state(queryInfo.world(), constraints, false);
				it.set_query_access(&queryInfo.ctx().data);
				const bool canUseDirectChunkEval =
						!UseFilters && srcEntity == EntityBad && !queryInfo.has_entity_filter_terms() &&
						can_use_direct_chunk_term_eval_descs(world, queryInfo, &desc, 1) &&
						can_use_direct_chunk_iteration_fastpath(queryInfo);
				const auto cacheView = queryInfo.cache_archetype_view();
				const bool needsBarrierCache = needs_depth_order_hierarchy_barrier_cache(queryInfo, constraints);
				const bool hasSortedArrayPayload = queryInfo.has_sorted_payload() || needsBarrierCache;
				const auto sortView =
						hasSortedArrayPayload ? queryInfo.cache_sort_view() : decltype(queryInfo.cache_sort_view()){};
				if (needsBarrierCache)
					queryInfo.ensure_depth_order_hierarchy_barrier_cache();
				const auto cacheRange = selected_query_cache_range(queryInfo);
				if (!cacheRange.valid)
					return;
				const auto idxFrom = cacheRange.idxFrom;
				const auto idxTo = cacheRange.idxTo;

				if constexpr (!UseFilters) {
					if (!queryInfo.has_entity_filter_terms()) {
						uint32_t addCnt = 0;
						if (!sortView.empty()) {
							for (const auto& view: sortView) {
								if (view.archetypeIdx < idxFrom || view.archetypeIdx >= idxTo)
									continue;

								const bool barrierPasses = !needsBarrierCache || queryInfo.barrier_passes(view.archetypeIdx);
								if GAIA_UNLIKELY (!can_process_archetype_inter(
																			queryInfo, *cacheView[view.archetypeIdx], constraints, barrierPasses))
									continue;

								SortSliceRangeDesc sliceDesc{};
								sliceDesc.pChunk = view.pChunk;
								sliceDesc.startRow = view.startRow;
								sliceDesc.count = view.count;
								sliceDesc.constraints = constraints;
								sliceDesc.needsBarrierCache = needsBarrierCache;
								sliceDesc.barrierPasses = barrierPasses;
								const auto sliceRange = sort_slice_effective_range(sliceDesc);
								if (sliceRange.valid)
									addCnt += (uint32_t)(sliceRange.to - sliceRange.from);
							}
						} else {
							for (uint32_t i = idxFrom; i < idxTo; ++i) {
								auto* pArchetype = cacheView[i];
								const bool barrierPasses = !needsBarrierCache || queryInfo.barrier_passes(i);
								if GAIA_UNLIKELY (!can_process_archetype_inter(queryInfo, *pArchetype, constraints, barrierPasses))
									continue;

								for (auto* pChunk: pArchetype->chunks()) {
									uint16_t from = 0;
									uint16_t to = 0;
									chunk_effective_range(pChunk, constraints, needsBarrierCache, barrierPasses, from, to);
									addCnt += (uint32_t)(to - from);
								}
							}
						}

						if (addCnt == 0)
							return;
						outArray.reserve(outArray.size() + addCnt);
					}
				}

				if (!sortView.empty()) {
					for (const auto& view: sortView) {
						if (view.archetypeIdx < idxFrom || view.archetypeIdx >= idxTo)
							continue;

						const bool barrierPasses = !needsBarrierCache || queryInfo.barrier_passes(view.archetypeIdx);
						if GAIA_UNLIKELY (!can_process_archetype_inter(
																	queryInfo, *cacheView[view.archetypeIdx], constraints, barrierPasses))
							continue;

						SortSliceRangeDesc sliceDesc{};
						sliceDesc.pChunk = view.pChunk;
						sliceDesc.startRow = view.startRow;
						sliceDesc.count = view.count;
						sliceDesc.constraints = constraints;
						sliceDesc.needsBarrierCache = needsBarrierCache;
						sliceDesc.barrierPasses = barrierPasses;
						const auto sliceRange = sort_slice_effective_range(sliceDesc);
						if (!sliceRange.valid)
							continue;

						run_typed_arr_rows<UseFilters>(
								*this, queryInfo, it, outArray, m_changedWorldVersion, view.archetypeIdx, cacheView[view.archetypeIdx],
								view.pChunk, sliceRange.from, sliceRange.to, needsBarrierCache, canUseDirectChunkEval);
					}
					return;
				}

				for (uint32_t i = idxFrom; i < idxTo; ++i) {
					auto* pArchetype = cacheView[i];
					const bool barrierPasses = !needsBarrierCache || queryInfo.barrier_passes(i);
					if GAIA_UNLIKELY (!can_process_archetype_inter(queryInfo, *pArchetype, constraints, barrierPasses))
						continue;

					const auto& chunks = pArchetype->chunks();
					for (auto* pChunk: chunks) {
						uint16_t from = 0;
						uint16_t to = 0;
						chunk_effective_range(pChunk, constraints, needsBarrierCache, barrierPasses, from, to);
						run_typed_arr_rows<UseFilters>(
								*this, queryInfo, it, outArray, m_changedWorldVersion, i, pArchetype, pChunk, from, to,
								needsBarrierCache, canUseDirectChunkEval);
					}
				}
			}

			template <typename Container>
			inline void QueryImpl::arr(Container& outArray, Constraints constraints) {
#if GAIA_ASSERT_ENABLED
				const QueryExecScope execScope(m_execTracker);
#endif
				auto& queryInfo = fetch();
#if GAIA_ASSERT_ENABLED
				GAIA_ASSERT(
						ChunkIterImpl::allows_term_access(
								queryInfo.ctx().data, typed_query_arg_meta<typename Container::value_type>(*queryInfo.world()).termId,
								false));
#endif
				match_all(queryInfo);

				const bool hasFilters = queryInfo.has_filters();
				if (hasFilters) {
					arr_inter<true>(queryInfo, outArray, constraints);
					m_changedWorldVersion = *m_worldVersion;
				} else {
					arr_inter<false>(queryInfo, outArray, constraints);
				}
			}
			//! \endcond
		} // namespace detail
	} // namespace ecs
} // namespace gaia
