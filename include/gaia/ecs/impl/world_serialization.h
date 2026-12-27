#pragma once
#include "gaia/config/config.h"

namespace gaia {
	namespace ecs {
		inline bool World::is_preserved_core_pair_for_load(const LoadWorldHeader& header, Entity pair) {
			if (!pair.pair())
				return false;
			if (pair.id() > header.currLastCoreComponentId || pair.gen() > header.currLastCoreComponentId)
				return false;
			return pair == Pair(OnDelete, Error) || pair == Pair(OnDeleteTarget, Delete) ||
						 pair.id() > header.savedLastCoreComponentId || pair.gen() > header.savedLastCoreComponentId;
		}

		template <uint32_t InlineCap>
		inline bool World::read_serialized_string(
				ser::serializer& s, uint32_t len, cnt::darray_ext<char, InlineCap>& dst, util::str_view& outView) {
			constexpr uint64_t MaxBytes = (uint64_t)uint32_t(-1);
			const auto pos = (uint64_t)s.tell();
			if (pos + len > MaxBytes) {
				s.fail();
				return false;
			}
			if (len > 0 && s.has_bytes()) {
				const auto totalBytes = (uint64_t)s.bytes();
				if (pos > totalBytes || (uint64_t)len > totalBytes - pos) {
					s.fail();
					return false;
				}
			}
			dst.resize(len + 1);
			if (len > 0) {
				s.load_raw(dst.data(), len, ser::serialization_type_id::c8);
				if (s.failed())
					return false;
			}
			dst[len] = '\0';
			outView = {dst.data(), len};
			return true;
		}

		inline void World::add_pair_lookup_from_record(Entity entity) {
			GAIA_ASSERT(entity.pair());
			GAIA_ASSERT(entity.id() < m_recs.entities.size());
			GAIA_ASSERT(entity.gen() < m_recs.entities.size());

			const auto rel = m_recs.entities.handle(entity.id());
			const auto tgt = m_recs.entities.handle(entity.gen());
			m_pairLookup.add_pair(rel, tgt);
		}

		inline void World::strip_non_core_rows_for_load(const LoadWorldHeader& header) {
			for (uint32_t archIdx = 0; archIdx < m_archetypes.size();) {
				auto* pArchetype = m_archetypes[archIdx];
				for (uint32_t chunkIdx = 0; chunkIdx < pArchetype->chunks().size();) {
					auto* pChunk = pArchetype->chunks()[chunkIdx];
					for (uint16_t row = 0; row < pChunk->size();) {
						const auto e = pChunk->entity_view()[row];
						const bool keep = (!e.pair() && e.id() <= header.currLastCoreComponentId) ||
															(e.pair() && is_preserved_core_pair_for_load(header, e));
						if (keep) {
							++row;
							continue;
						}
						pArchetype->remove_entity_raw(*pChunk, row, m_recs);
						if (auto* pEc = try_fetch_record(e); pEc != nullptr) {
							pEc->pArchetype = nullptr;
							pEc->pChunk = nullptr;
							pEc->pEntity = nullptr;
						}
					}

					if (pChunk->empty()) {
						pArchetype->del(pChunk);
						continue;
					}
					++chunkIdx;
				}

				const bool keepArchetype = pArchetype == m_pRootArchetype || pArchetype == m_pEntityArchetype ||
																	 pArchetype == m_pCompArchetype || !pArchetype->empty();
				if (keepArchetype) {
					++archIdx;
					continue;
				}

				m_queryCache.remove_archetype_from_queries(pArchetype);
				del_empty_archetype(pArchetype);
			}
		}

		inline void World::reset_state_for_load(const LoadWorldHeader& header) {
			cmd_buffer_clear(*m_pCmdBufferST);
			cmd_buffer_clear(*m_pCmdBufferMT);

			// Revive any queued chunks/archetypes so dying flags do not survive across load.
			for (const auto& chunkItem: m_chunksToDel) {
				if (chunkItem.pChunk != nullptr && !chunkItem.pChunk->dead())
					chunkItem.pChunk->revive();
			}
			m_chunksToDel.clear();
			for (auto* pArchetype: m_archetypesToDel) {
				if (pArchetype != nullptr && !pArchetype->dead())
					pArchetype->revive();
			}
			m_archetypesToDel.clear();
			for (const auto& reqItem: m_reqArchetypesToDel) {
				if (auto* pArchetype = reqItem.archetype(); pArchetype != nullptr && !pArchetype->dead())
					pArchetype->revive();
			}
			m_reqArchetypesToDel.clear();
			m_reqEntitiesToDel.clear();
			m_archetypeRowsToDel.clear();
			m_entitiesDeleting.clear();
			m_entitiesDeletingSet.clear();

			// Clear external per-component / non-fragmenting stores before stripping rows.
			m_nonFragmentingRelationsByRel.clear();
			for (auto& [compKey, store]: m_sparseComponentsByComp) {
				(void)compKey;
				store.clear_store();
				store.del_store();
			}
			m_sparseComponentsByComp.clear();

			// Release all owned alias strings and keep only untouched default symbol names for core components.
			for (auto& aliasPair: m_aliasToEntity) {
				if (aliasPair.first.owned())
					mem::mem_free((void*)aliasPair.first.str());
			}
			m_aliasToEntity.clear();

			cnt::map<EntityNameLookupKey, Entity> keptNames;
			for (auto& namePair: m_nameToEntity) {
				const auto& key = namePair.first;
				const auto entity = namePair.second;
				const bool isCoreEntity = !entity.pair() && entity.id() <= header.currLastCoreComponentId;
				if (!key.owned() && isCoreEntity) {
					if (const auto* pItem = comp_cache().find(entity); pItem != nullptr) {
						const auto sym = pItem->symbol_name();
						if (key.str() == sym.data() && key.len() == sym.size()) {
							keptNames.try_emplace(EntityNameLookupKey(key.str(), key.len(), 0), entity);
							continue;
						}
					}
				}
				if (key.owned())
					mem::mem_free((void*)key.str());
			}
			m_nameToEntity = GAIA_MOV(keptNames);
			m_componentScope = EntityBad;
			m_componentLookupPath.clear();
			invalidate_scope_path_cache();

			// Restore surviving core entities and preserved core pairs to their clean initialization-defined
			// archetypes while all entity and pair records are still intact. Runs under LoadSafeRefScope.
			auto restoreCoreRecordInitArchetype = [&](Entity entity, EntityContainer& ec) {
				if (ec.pArchetype == nullptr || ec.pChunk == nullptr)
					return;

				cnt::sarray_ext<Entity, ChunkHeader::MAX_COMPONENTS> expectedIds;
				if (!entity.pair())
					core_init_ids_for_load(entity, expectedIds);
				ec.flags = core_flags_from_archetype_ids(entity, EntitySpan{expectedIds.data(), expectedIds.size()});

				const auto srcIds = ec.pArchetype->ids_view();
				if (expectedIds.size() == srcIds.size()) {
					bool same = true;
					GAIA_FOR_(srcIds.size(), idx) {
						if (srcIds[idx] != expectedIds[idx]) {
							same = false;
							break;
						}
					}
					if (same)
						return;
				}

				Archetype* pDstArchetype = nullptr;
				if (expectedIds.empty()) {
					pDstArchetype = m_pEntityArchetype;
				} else {
					const EntitySpan dstSpan{expectedIds.data(), expectedIds.size()};
					const auto hashLookup = calc_lookup_hash(dstSpan).hash;
					pDstArchetype = find_archetype({hashLookup}, dstSpan);
					if (pDstArchetype == nullptr) {
						pDstArchetype = create_archetype(dstSpan);
						pDstArchetype->set_hashes({hashLookup});
						reg_archetype(pDstArchetype);
					}
				}

				auto* pSrcArchetype = ec.pArchetype;
				auto* pSrcChunk = ec.pChunk;
				const bool wasEnabled = !ec.data.dis;
				pSrcArchetype->enable_entity(pSrcChunk, ec.row, true, m_recs);
				const auto srcRow = ec.row;

				auto* pDstChunk = pDstArchetype->foc_free_chunk();
				const auto dstRow = pDstChunk->add_entity(entity);
				Chunk::move_foreign_entity_data(pSrcChunk, srcRow, pDstChunk, dstRow);

				pSrcArchetype->remove_entity_raw(*pSrcChunk, srcRow, m_recs);
				if (pSrcChunk->empty())
					pSrcArchetype->del(pSrcChunk);

				pDstArchetype->try_update_free_chunk_idx();
				ec.pArchetype = pDstArchetype;
				ec.pChunk = pDstChunk;
				ec.row = (uint16_t)dstRow;
				ec.pEntity = &pDstChunk->entity_view()[dstRow];
				pDstArchetype->enable_entity(pDstChunk, dstRow, wasEnabled, m_recs);
			};

			for (uint32_t coreId = 0; coreId <= header.currLastCoreComponentId; ++coreId) {
				auto& coreEc = m_recs.entities[coreId];
				restoreCoreRecordInitArchetype(EntityContainer::handle(coreEc), coreEc);
			}
			for (auto it = m_recs.pair_record_begin(); it != m_recs.pair_record_end(); ++it) {
				const Entity pairEntity = it->first.entity();
				if (is_preserved_core_pair_for_load(header, pairEntity))
					restoreCoreRecordInitArchetype(pairEntity, it->second);
			}

			// Strip non-surviving rows while all entity and pair records are still intact for Chunk::remove_entity.
			strip_non_core_rows_for_load(header);

			// Ensure surviving core entities have clean refcounts and EntityDesc pointers matching keptNames.
			for (uint32_t coreId = 0; coreId <= header.currLastCoreComponentId; ++coreId) {
				auto& coreEc = m_recs.entities[coreId];
				if (coreEc.pChunk == nullptr)
					continue;
#if GAIA_USE_SAFE_ENTITY
				coreEc.refCnt = 1;
				coreEc.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::RefDecreased);
#endif
				const auto compIdx = core::get_index(coreEc.pChunk->ids_view(), GAIA_ID(EntityDesc));
				if (compIdx == BadIndex)
					continue;
				auto* pDesc = reinterpret_cast<EntityDesc*>(coreEc.pChunk->comp_ptr_mut(compIdx, coreEc.row));
				pDesc->alias = nullptr;
				pDesc->alias_len = 0;
				if (const auto* pItem = comp_cache().find(EntityContainer::handle(coreEc)); pItem != nullptr) {
					const auto sym = pItem->symbol_name();
					pDesc->name = sym.data();
					pDesc->name_len = sym.size();
				}
			}

			// Erase non-preserved pair records and invalidate weak handles pointing to them.
			cnt::darray<Entity> pairsToErase;
			for (auto it = m_recs.pair_record_begin(); it != m_recs.pair_record_end(); ++it) {
				const Entity pairEntity = it->first.entity();
				if (is_preserved_core_pair_for_load(header, pairEntity)) {
#if GAIA_USE_SAFE_ENTITY
					it->second.refCnt = 1;
					it->second.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::RefDecreased);
#endif
					continue;
				}
				invalidate_weak_entities(it->second);
				pairsToErase.push_back(pairEntity);
			}
			for (const Entity pairEntity: pairsToErase)
				m_recs.pair_record_remove(pairEntity);
			m_pairLookup.clear();

			// Truncate stale user records while leaving core records 0..currLastCoreComponentId intact.
#if GAIA_USE_WEAK_ENTITY
			const auto prevEntityRecsSize = (uint32_t)m_recs.entities.size();
			for (uint32_t recIdx = header.currLastCoreComponentId + 1; recIdx < prevEntityRecsSize; ++recIdx) {
				if (m_recs.entities.has(recIdx))
					invalidate_weak_entities(m_recs.entities[recIdx]);
			}
#endif
			m_recs.entities.truncate(header.currLastCoreComponentId + 1);

			// Clear traversal/version caches, policy flags, and cached queries.
			m_entityToAsRelations.clear();
			m_entityToAsRelationsTravCache.clear();
			m_entityToAsTargets.clear();
			m_entityToAsTargetsTravCache.clear();
			m_componentBases.clear();
			++m_componentBaseVersion;
			m_inheritable.clear();
			m_targetsTravCache.clear();
			m_srcBfsTravCache.clear();
			m_depthOrderCache.clear();
			m_sourcesAllCache.clear();
			m_targetsAllCache.clear();
			m_relationCachesPopulated = false;
			m_relationVersions.clear();
			m_allRelationVersion = 1;
			m_lastRelationVersionRelation = EntityBad;
			m_pLastRelationVersion = nullptr;
			m_srcEntityVersions.clear();
			m_hasOnDeleteTargetPolicy = false;
			m_hasCantCombinePolicy = false;
			m_hasRequiresPolicy = false;
#if GAIA_OBSERVERS_ENABLED
			clear_observed_flags();
#endif
			m_queryCache.invalidate_all();
#if GAIA_USE_SAFE_ENTITY
			m_safeEntityDels.clear();
#endif
			cmd_buffer_clear(*m_pCmdBufferST);
			cmd_buffer_clear(*m_pCmdBufferMT);
#if GAIA_ASSERT_ENABLED
			++m_structuralEpoch;
#endif
		}

		inline bool World::load_archetype_preserving_core(
				Archetype& archetype, ser::serializer& s, const LoadWorldHeader& header, uint32_t& outSavedListIdx) {
			uint32_t savedFirstFreeChunkIdx = 0;
			outSavedListIdx = BadIndex;
			uint32_t chunkCnt = 0;
			s.load(savedFirstFreeChunkIdx);
			(void)savedFirstFreeChunkIdx;
			s.load(outSavedListIdx);
			s.load(chunkCnt);
			if (s.failed())
				return false;

			// Reject impossible chunk counts independently of serializer bytes() support.
			constexpr uint32_t MaxLoadChunks = 1U << 24;
			if (chunkCnt > MaxLoadChunks) {
				s.fail();
				return false;
			}

			if (s.has_bytes()) {
				const auto totalBytes = (uint64_t)s.bytes();
				const auto pos = (uint64_t)s.tell();
				const auto remaining = pos <= totalBytes ? totalBytes - pos : 0ULL;
				if ((uint64_t)chunkCnt > remaining / sizeof(uint32_t)) {
					s.fail();
					return false;
				}
			}

			const uint32_t seenWords = (uint32_t)(((uint64_t)chunkCnt + 63ULL) >> 6ULL);
			cnt::darray_ext<uint64_t, 4> seenChunks;
			seenChunks.resize(seenWords);
			for (auto& word: seenChunks)
				word = 0ULL;

			GAIA_FOR(chunkCnt) {
				uint32_t chunkIdx = 0;
				s.load(chunkIdx);
				if (s.failed() || chunkIdx >= chunkCnt) {
					s.fail();
					return false;
				}
				const uint64_t bit = 1ULL << (chunkIdx & 63U);
				if ((seenChunks[chunkIdx >> 6U] & bit) != 0ULL) {
					s.fail();
					return false;
				}
				seenChunks[chunkIdx >> 6U] |= bit;

				auto* pTempChunk = archetype.create_chunk(0);
				if (!pTempChunk->load(s)) {
					Chunk::free(pTempChunk);
					return false;
				}

				const uint16_t rowCnt = pTempChunk->size();
				for (uint16_t r = 0; r < rowCnt; ++r) {
					const Entity chunkEntity = pTempChunk->entity_view()[r];
					EntityContainer* pEc = nullptr;
					if (chunkEntity.pair()) {
						pEc = m_recs.pair_record_find(chunkEntity);
						if (pEc == nullptr)
							continue;
						if (chunkEntity.id() > header.savedLastCoreComponentId ||
								chunkEntity.gen() > header.savedLastCoreComponentId) {
							if (pEc->pChunk != nullptr && pEc->pArchetype != nullptr)
								continue;
						} else if (pEc->pChunk != nullptr && pEc->pArchetype != nullptr) {
#if GAIA_USE_SAFE_ENTITY
							LoadSafeRefScope safeRefScope(*this);
#endif
							auto* pOldArchetype = pEc->pArchetype;
							auto* pOldChunk = pEc->pChunk;
							pOldArchetype->remove_entity_raw(*pOldChunk, pEc->row, m_recs);
							if (pOldChunk->empty())
								pOldArchetype->del(pOldChunk);
						}
					} else {
						if (chunkEntity.id() > header.savedLastCoreComponentId &&
								chunkEntity.id() <= header.currLastCoreComponentId)
							continue;
						if (chunkEntity.id() >= m_recs.entities.size()) {
							Chunk::free(pTempChunk);
							s.fail();
							return false;
						}
						pEc = &m_recs.entities[chunkEntity.id()];
						if (chunkEntity.id() <= header.savedLastCoreComponentId && pEc->pChunk != nullptr &&
								pEc->pArchetype != nullptr) {
#if GAIA_USE_SAFE_ENTITY
							LoadSafeRefScope safeRefScope(*this);
#endif
							auto* pOldArchetype = pEc->pArchetype;
							auto* pOldChunk = pEc->pChunk;
							pOldArchetype->remove_entity_raw(*pOldChunk, pEc->row, m_recs);
							if (pOldChunk->empty())
								pOldArchetype->del(pOldChunk);
						}
					}

					auto* pDstChunk = archetype.foc_free_chunk();
					pEc->flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::Load);
					store_entity(*pEc, chunkEntity, &archetype, pDstChunk);
					pDstChunk->update_versions();
					archetype.try_update_free_chunk_idx();
					pDstChunk->move_row_from({pTempChunk, r}, pEc->row);
					if (!pTempChunk->enabled(r))
						archetype.enable_entity(pDstChunk, pEc->row, false, m_recs);
				}

				Chunk::free(pTempChunk);
			}

			return true;
		}

		inline void World::reset_stale_entity_descs(const LoadWorldHeader& header) {
			for (auto* pArchetype: m_archetypes) {
				for (auto* pChunk: pArchetype->chunks()) {
					const auto compIdx = core::get_index(pChunk->ids_view(), GAIA_ID(EntityDesc));
					if (compIdx == BadIndex)
						continue;
					const auto ev = pChunk->entity_view();
					const uint16_t rowCnt = (uint16_t)ev.size();
					GAIA_FOR_(rowCnt, rowIdx) {
						const auto chunkEntity = ev[rowIdx];
						if (!chunkEntity.pair() && chunkEntity.id() > header.savedLastCoreComponentId &&
								chunkEntity.id() <= header.currLastCoreComponentId)
							continue;
						auto* pDesc = reinterpret_cast<EntityDesc*>(pChunk->comp_ptr_mut(compIdx, rowIdx));
						pDesc->name = nullptr;
						pDesc->name_len = 0;
						pDesc->alias = nullptr;
						pDesc->alias_len = 0;
					}
				}
			}
		}

		inline void World::save_component_layout(ser::serializer& s, uint32_t lastCoreComponentId) const {
			cnt::darray<const ComponentCacheItem*> components;
			components.reserve((uint32_t)m_compCache.m_items.size());
			for (const auto* pItem: m_compCache.m_items) {
				GAIA_ASSERT(pItem != nullptr);
				if (pItem->entity.id() > lastCoreComponentId)
					components.push_back(pItem);
			}
			core::sort(components, [](const ComponentCacheItem* pLeft, const ComponentCacheItem* pRight) {
				return pLeft->entity.id() < pRight->entity.id();
			});

			s.save((uint32_t)components.size());
			for (const auto* pItem: components) {
				const auto symbol = pItem->symbol_name();
				s.save(pItem->entity.val);
				s.save(pItem->comp.val);
				s.save(symbol.size());
				s.save_raw(symbol.data(), symbol.size(), ser::serialization_type_id::c8);
			}
		}

		inline bool World::validate_component_layout(
				ser::serializer& s, uint32_t savedLastCoreComponentId, uint32_t currLastCoreComponentId) const {
			uint32_t savedComponentCnt = 0;
			s.load(savedComponentCnt);
			if (s.failed())
				return false;

			uint32_t currentComponentCnt = 0;
			for (const auto* pItem: m_compCache.m_items) {
				if (pItem->entity.id() > currLastCoreComponentId)
					++currentComponentCnt;
			}
			if (savedComponentCnt != currentComponentCnt) {
				GAIA_LOG_E(
						"World snapshot component count mismatch. Snapshot has %u, target world has %u.", savedComponentCnt,
						currentComponentCnt);
				return false;
			}

			cnt::darray_ext<char, ComponentCacheItem::MaxNameLength> symbolBuf;
			GAIA_FOR(savedComponentCnt) {
				Identifier savedEntityValue = IdentifierBad;
				Identifier savedComponentValue = IdentifierBad;
				uint32_t symbolLen = 0;
				s.load(savedEntityValue);
				s.load(savedComponentValue);
				s.load(symbolLen);
				if (s.failed())
					return false;

				util::str_view symbol;
				if (!read_serialized_string(s, symbolLen, symbolBuf, symbol))
					return false;
				const auto* pItem = comp_cache().symbol(symbol);
				if (pItem == nullptr) {
					GAIA_LOG_E("World snapshot component '%.*s' is not registered.", (int)symbolLen, symbol.data());
					return false;
				}

				const auto savedEntity = Entity(savedEntityValue);
				const auto expectedEntity =
						detail::remap_loaded_entity(savedEntity, savedLastCoreComponentId, currLastCoreComponentId);
				Component expectedComponent;
				expectedComponent.val = savedComponentValue;
				expectedComponent.data.id =
						detail::remap_loaded_entity_id(expectedComponent.id(), savedLastCoreComponentId, currLastCoreComponentId);
				if (pItem->entity != expectedEntity || pItem->comp != expectedComponent) {
					GAIA_LOG_E(
							"World snapshot component layout mismatch for '%.*s'. Register components in the same order and "
							"with the same storage layout before loading.",
							(int)symbolLen, symbol.data());
					return false;
				}
			}

			return true;
		}

		inline void World::save_sparse_component_stores(ser::serializer& s) const {
			if (m_sparseComponentsByComp.empty()) {
				s.save((uint32_t)0);
				return;
			}

			cnt::darray<Entity> components;
			components.reserve((uint32_t)m_sparseComponentsByComp.size());
			for (const auto& [compKey, store]: m_sparseComponentsByComp) {
				if (store.count() != 0)
					components.push_back(compKey.entity());
			}
			core::sort(components, core::is_smaller<Entity>{});

			s.save((uint32_t)components.size());
			for (auto component: components) {
				const auto storeIt = m_sparseComponentsByComp.find(EntityLookupKey(component));
				GAIA_ASSERT(storeIt != m_sparseComponentsByComp.end());
				const auto& store = storeIt->second;
				const auto* pItem =
						component.pair() ? comp_cache().find_pair_payload(component) : comp_cache().find(component);
				GAIA_ASSERT(pItem != nullptr);

				cnt::darray<Entity> owners;
				store.collect_entities(owners);
				core::sort(owners, core::is_smaller<Entity>{});

				s.save(component);
				s.save((uint32_t)owners.size());
				for (auto owner: owners) {
					GAIA_ASSERT(valid(owner));
					s.save(owner);
					if (pItem->comp.size() == 0)
						continue;

					const auto* pData = store.get(owner);
					GAIA_ASSERT(pData != nullptr);
					pItem->save(s, pData, 0, 1, 1);
				}
			}
		}

		inline bool World::load_sparse_component_stores(ser::serializer& s) {
			auto remainingBytes = [&]() -> uint64_t {
				if (!s.has_bytes())
					return (uint64_t)uint32_t(-1);
				const auto total = (uint64_t)s.bytes();
				const auto pos = (uint64_t)s.tell();
				return pos <= total ? total - pos : 0ULL;
			};

			uint32_t componentCnt = 0;
			s.load(componentCnt);
			if (s.failed() || (s.has_bytes() && (uint64_t)componentCnt > remainingBytes() / sizeof(uint32_t)))
				return false;

			GAIA_FOR(componentCnt) {
				Entity component;
				uint32_t ownerCnt = 0;
				s.load(component);
				s.load(ownerCnt);
				if (s.failed() || (s.has_bytes() && (uint64_t)ownerCnt > remainingBytes() / sizeof(Identifier)))
					return false;

				const auto* pItem =
						component.pair() ? comp_cache().find_pair_payload(component) : comp_cache().find(component);
				// Empty DontFragment tags keep a table-sized descriptor and still serialize through
				// the membership store. Non-empty payloads must be Sparse.
				if (pItem == nullptr || (pItem->comp.size() != 0 && pItem->comp.storage_type() != DataStorageType::Sparse)) {
					GAIA_LOG_E("Missing sparse component metadata for entity %u", component.id());
					return false;
				}
				auto& store = sparse_component_store_erased_mut(component, *pItem);
				GAIA_FOR_(ownerCnt, ownerIdx) {
					Entity owner;
					s.load(owner);
					if (s.failed() || owner == EntityBad ||
							(owner.pair() ? !m_recs.pair_record_contains(owner) : owner.id() >= m_recs.entities.size()))
						return false;

					auto* pData = store.add(owner);
					if (pItem->comp.size() == 0)
						continue;

					if (pData == nullptr)
						return false;
					pItem->load(s, pData, 0, 1, 1);
					if (s.failed())
						return false;
				}
			}
			return true;
		}

		inline bool World::apply_loaded_record_location(
				EntityContainer& ec, const LoadedRecordLocation& loc,
				const cnt::map<uint32_t, SavedArchetypeEntry>& savedArchetypes) {
			ec.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::Load);
			const Entity entity = loc.pairEntity != EntityBad ? loc.pairEntity : EntityContainer::handle(ec);
			if (loc.archetypeIdx == (uint32_t)BadIndex) {
				ec.pArchetype = nullptr;
				ec.pChunk = nullptr;
				ec.pEntity = nullptr;
				m_reqEntitiesToDel.insert(EntityLookupKey(entity));
				return true;
			}

			const auto it = savedArchetypes.find(loc.archetypeIdx);
			if (it == savedArchetypes.end())
				return false;
			const auto& entry = it->second;
			if (entry.preservedMerge)
				return true;

			auto* pArchetype = entry.pArchetype;
			if (pArchetype == nullptr || loc.chunkIdx >= (uint32_t)pArchetype->chunks().size())
				return false;
			auto* pChunk = pArchetype->chunks()[loc.chunkIdx];
			if (pChunk == nullptr || ec.row >= pChunk->size())
				return false;

			ec.pArchetype = pArchetype;
			ec.pChunk = pChunk;
			ec.pEntity = &pChunk->entity_view()[ec.row];
			return true;
		}

		inline void World::save_to(ser::serializer s) const {
			GAIA_ASSERT(s.valid());

			// Snapshot format version.
			s.save((uint32_t)WorldSerializerVersion);

			// Store the index of the last core component.
			// TODO: As this changes, we will have to modify entity ids accordingly.
			const auto lastCoreComponentId = GAIA_ID(LastCoreComponent).id();
			s.save(lastCoreComponentId);
			save_component_layout(s, lastCoreComponentId);

			// Entities
			{
				auto saveEntityContainer = [&](const EntityContainer& ec) {
					s.save(ec.idx);
					s.save(ec.dataRaw);
					s.save(ec.row);
					GAIA_ASSERT((ec.flags & EntityContainerFlags::Load) == 0);

					// A deleted entity whose record is not freed yet, because archetypes still use its id or a
					// SafeEntity references it, has no storage left. It is saved without a location and loads
					// as a pending deletion, which the next frame_cleanup() finishes.
					const bool deleted = (ec.flags & EntityContainerFlags::DeleteRequested) != 0;
					auto flags = ec.flags;
#if GAIA_USE_SAFE_ENTITY
					// SafeEntity handles do not survive a load, so only the world's own reference is saved.
					// A deletion that waited for handles is dropped along with them.
					if (!deleted)
						flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::RefDecreased);
					s.save(flags); // ignore Load
					s.save((uint32_t)(deleted ? 0 : 1));
#else
					s.save(flags); // ignore Load
					s.save((uint32_t)0);
#endif

					const uint32_t archetypeIdx = deleted ? (uint32_t)BadIndex : ec.pArchetype->list_idx();
					s.save(archetypeIdx);
					const uint32_t chunkIdx = deleted ? (uint32_t)BadIndex : ec.pChunk->idx();
					s.save(chunkIdx);
				};

				const auto recEntities = (uint32_t)m_recs.entities.size();
				const auto firstUserEntityId = lastCoreComponentId + 1;
				const auto newEntities = recEntities > firstUserEntityId ? recEntities - firstUserEntityId : 0;
				s.save(newEntities);
				GAIA_FOR2(firstUserEntityId, recEntities) {
					const bool isAlive = m_recs.entities.has(i);
					s.save(isAlive);
					if (isAlive)
						saveEntityContainer(m_recs.entities[i]);
					else {
						s.save(m_recs.entities.handle(i).val);
						s.save(m_recs.entities.next_free(i));
					}
				}

				auto isInitCorePair = [](Entity pairEntity) {
					return pairEntity == Pair(OnDelete, Error) || pairEntity == Pair(OnDeleteTarget, Delete);
				};
				{
					uint32_t pairsCnt = 0;
					for (auto it = m_recs.pair_record_begin(); it != m_recs.pair_record_end(); ++it) {
						// Skip only pairs created automatically by World::init().
						if (isInitCorePair(it->first.entity()))
							continue;

						++pairsCnt;
					}
					s.save(pairsCnt);
				}
				{
					for (auto it = m_recs.pair_record_begin(); it != m_recs.pair_record_end(); ++it) {
						// Skip only pairs created automatically by World::init().
						if (isInitCorePair(it->first.entity()))
							continue;

						saveEntityContainer(it->second);
					}
				}

				s.save(m_recs.entities.m_nextFreeIdx);
				s.save(m_recs.entities.m_freeItems);
			}

			// World
			{
				s.save((uint32_t)m_archetypes.size());
				for (auto* pArchetype: m_archetypes) {
					s.save((uint32_t)pArchetype->ids_view().size());
					for (auto e: pArchetype->ids_view())
						s.save(e);

					pArchetype->save(s);
					const bool reqDel = pArchetype->is_req_del();
					s.save(reqDel);
				}

				s.save(m_worldVersion);
			}

			// Sparse payloads live outside chunk columns and need their own snapshot section.
			save_sparse_component_stores(s);

			// Non-fragmenting exclusive relation edges.
			{
				uint32_t edgeCnt = 0;
				for (const auto& [relKey, store]: m_nonFragmentingRelationsByRel) {
					(void)relKey;
					edgeCnt += store.source_count();
				}
				s.save(edgeCnt);

				for (const auto& [relKey, store]: m_nonFragmentingRelationsByRel) {
					const auto relation = relKey.entity();
					cnt::darray<EntityId> sourceIds;
					cnt::darray<Entity> pairSources;
					store.collect_source_ids(sourceIds);
					store.collect_pair_sources(pairSources);
					for (auto sourceId: sourceIds) {
						const auto source = get(sourceId);
						GAIA_ASSERT(valid(source));
						const auto target = store.target(source);
						GAIA_ASSERT(target != EntityBad);
						s.save(source);
						s.save(relation);
						s.save(target);
					}
					for (auto source: pairSources) {
						GAIA_ASSERT(valid(source));
						const auto target = store.target(source);
						GAIA_ASSERT(target != EntityBad);
						s.save(source);
						s.save(relation);
						s.save(target);
					}
				}
			}

			// Entity names
			{
				s.save((uint32_t)m_nameToEntity.size());
				for (const auto& pair: m_nameToEntity) {
					s.save(pair.second);

					uint8_t nameStorageKind = 0; // non-owned user pointer (name_raw)
					if (pair.first.owned()) {
						nameStorageKind = 1;
					} else if (pair.second.comp()) {
						if (const auto* pItem = comp_cache().find(pair.second); pItem != nullptr) {
							const auto symbol = pItem->symbol_name();
							if (pair.first.str() == symbol.data() && pair.first.len() == symbol.size())
								nameStorageKind = 2;
						}
					}
					s.save(nameStorageKind);

					// Owned strings copy their raw bytes into the stream.
					if (nameStorageKind == 1) {
						const auto* str = pair.first.str();
						const uint32_t len = pair.first.len();
						s.save(len);
						if (len > 0)
							s.save_raw(str, len, ser::serialization_type_id::c8);
					}
					// User non-owned strings (name_raw), even on component entities, preserve pointer + length.
					else if (nameStorageKind == 0) {
						const auto* str = pair.first.str();
						const uint32_t len = pair.first.len();
						s.save(len);
						const auto ptr_val = (uint64_t)str;
						s.save_raw(&ptr_val, sizeof(ptr_val), ser::serialization_type_id::u64);
					}
				}
			}

			// Entity aliases
			{
				if (m_aliasToEntity.empty()) {
					s.save((uint32_t)0);
				} else {
					struct AliasEntry {
						Entity entity;
						const char* alias;
						uint32_t aliasLen;
					};
					cnt::darray<AliasEntry> aliases;
					aliases.reserve((uint32_t)m_aliasToEntity.size());
					for (const auto& pair: m_aliasToEntity) {
						const auto entity = pair.second;
						if (!valid(entity) || entity.pair())
							continue;
						aliases.push_back({entity, pair.first.str(), pair.first.len()});
					}

					core::sort(aliases.begin(), aliases.end(), [](const AliasEntry& lhs, const AliasEntry& rhs) {
						return lhs.entity.id() < rhs.entity.id();
					});

					s.save((uint32_t)aliases.size());
					for (const auto& entry: aliases) {
						s.save(entry.entity);
						s.save(entry.aliasLen);
						s.save_raw(entry.alias, entry.aliasLen, ser::serialization_type_id::c8);
					}
				}
			}
		}

		inline void World::save() {
			auto s = m_serializer;
			GAIA_ASSERT(s.valid());

			s.reset();
			save_to(s);
		}

		inline bool World::load(ser::serializer inputSerializer) {
			GAIA_ASSERT(!m_loading && "World::load cannot be called recursively");
			if (m_loading)
				return false;
			GAIA_ASSERT(!m_teardownActive && "World::load cannot be called after World::teardown without World::cleanup");
			if (m_teardownActive)
				return false;
			GAIA_ASSERT(!locked() && "World::load cannot be called while the world is locked");
			if (locked())
				return false;
			GAIA_ASSERT(m_execScope == nullptr && "World::load cannot be called inside ExecScope");
			if (m_execScope != nullptr)
				return false;
#if GAIA_OBSERVERS_ENABLED
			GAIA_ASSERT(!m_observers.is_dispatching() && "World::load cannot be called during observer dispatch");
			if (m_observers.is_dispatching())
				return false;
#endif
#if GAIA_SYSTEMS_ENABLED
			GAIA_ASSERT(
					!m_systems.is_executing() && !m_systems.has_submitted_jobs() &&
					"World::load cannot be called while systems are executing or submitted");
			if (m_systems.is_executing() || m_systems.has_submitted_jobs())
				return false;
#endif
			LoadScope loadScope(*this);

			auto s = inputSerializer.valid() ? inputSerializer : m_serializer;
			GAIA_ASSERT(s.valid());
			if (!s.valid())
				return false;

			// Move back to the beginning of the stream
			s.seek(0);

			// Snapshot format version.
			uint32_t version = 0;
			s.load(version);
			if (s.failed() || version < 2 || version > WorldSerializerVersion) {
				GAIA_LOG_E("Unsupported world version %u. Expected 2..%u.", version, WorldSerializerVersion);
				s.fail();
				return false;
			}

			// Store the index of the last core component. As they change, we will have to modify entity ids accordingly.
			uint32_t lastCoreComponentId = 0;
			s.load(lastCoreComponentId);
			if (s.failed())
				return false;

			// Append-only core ids are handled via load-time entity remapping.
			// Snapshots from a runtime with a larger core-id boundary are not supported.
			const auto currLastCoreComponentId = GAIA_ID(LastCoreComponent).id();
			if (lastCoreComponentId > currLastCoreComponentId) {
				GAIA_LOG_E(
						"Unsupported world core boundary %u. Current runtime supports up to %u.", lastCoreComponentId,
						currLastCoreComponentId);
				s.fail();
				return false;
			}
			LoadWorldHeader header;
			header.version = version;
			header.savedLastCoreComponentId = lastCoreComponentId;
			header.currLastCoreComponentId = currLastCoreComponentId;

			if (version >= 6 && !validate_component_layout(s, lastCoreComponentId, currLastCoreComponentId)) {
				s.fail();
				return false;
			}

			// Snapshot the validated component layout before tearing down observers and systems so a
			// callback capture destructor that registers a component or alters storage layout aborts
			// load cleanly before any entity records or archetypes are modified.
			cnt::darray<Component> preTeardownComps;
			preTeardownComps.reserve((uint32_t)m_compCache.m_items.size());
			for (const auto* pItem: m_compCache.m_items)
				preTeardownComps.push_back(pItem->comp);

			teardown_systems_and_observers(false);

			bool layoutChanged = m_compCache.m_items.size() != preTeardownComps.size();
			if (!layoutChanged) {
				GAIA_FOR_(preTeardownComps.size(), idx) {
					if (m_compCache.m_items[idx]->comp != preTeardownComps[idx]) {
						layoutChanged = true;
						break;
					}
				}
			}
			if (layoutChanged) {
				GAIA_LOG_E("World component layout changed during observer or system teardown in World::load().");
				s.fail();
				return false;
			}

			// Validation and runtime teardown succeeded. Clear stale user state before deserializing.
			{
#if GAIA_USE_SAFE_ENTITY
				LoadSafeRefScope safeRefScope(*this);
#endif
				reset_state_for_load(header);
			}

			auto remainingBytes = [&]() -> uint64_t {
				if (!s.has_bytes())
					return (uint64_t)uint32_t(-1);
				const auto total = (uint64_t)s.bytes();
				const auto pos = (uint64_t)s.tell();
				return pos <= total ? total - pos : 0ULL;
			};

			auto failLoad = [&]() {
				s.fail();
				for (auto& ec: m_recs.entities) {
					if ((ec.flags & EntityContainerFlags::Load) != 0) {
						ec.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::Load);
						ec.pArchetype = nullptr;
						ec.pChunk = nullptr;
						ec.pEntity = nullptr;
					}
				}
				for (auto it = m_recs.pair_record_begin(); it != m_recs.pair_record_end(); ++it) {
					auto& ec = it->second;
					if ((ec.flags & EntityContainerFlags::Load) != 0) {
						ec.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::Load);
						ec.pArchetype = nullptr;
						ec.pChunk = nullptr;
						ec.pEntity = nullptr;
					}
				}
				reset_stale_entity_descs(header);
				return false;
			};

			// Install the append-only core-id remap for nested Entity::load() calls.
			// This keeps the serializer API unchanged, at the cost of relying on
			// scoped thread-local state instead of explicit serializer-local context.
			const detail::EntityLoadRemapGuard entityLoadRemapGuard(
					lastCoreComponentId, currLastCoreComponentId, version >= 5);
			auto remapLoadedEntityId = [&](uint32_t id) {
				return detail::remap_loaded_entity_id(id, lastCoreComponentId, currLastCoreComponentId);
			};

			cnt::darray<LoadedRecordLocation> loadedLocations;

			// Entities
			{
				auto loadEntityPayload = [&](LoadedEntityRecordPayload& payload) -> bool {
					auto& ec = payload.ec;
					s.load(ec.idx);
					s.load(ec.dataRaw);
					s.load(ec.row);
					s.load(ec.flags);
					if (s.failed())
						return false;

#if GAIA_OBSERVERS_ENABLED
					ec.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::IsObserved);
#endif
					if ((ec.flags & EntityContainerFlags::HasCantCombine) != 0)
						m_hasCantCombinePolicy = true;
					if ((ec.flags & (EntityContainerFlags::OnDeleteTarget_Delete | EntityContainerFlags::OnDeleteTarget_Remove |
													 EntityContainerFlags::OnDeleteTarget_Error)) != 0) {
						m_hasOnDeleteTargetPolicy = true;
					}
					ec.flags |= EntityContainerFlags::Load;

					ec.idx = remapLoadedEntityId(ec.idx);
					if (ec.data.pair != 0)
						ec.data.gen = remapLoadedEntityId(ec.data.gen);

#if GAIA_USE_SAFE_ENTITY
					s.load(ec.refCnt);
#else
					s.load(ec.unused);
					if (!s.failed() && ec.unused != 0)
						return false;
#endif
					s.load(payload.archetypeIdx);
					s.load(payload.chunkIdx);
					ec.pArchetype = nullptr;
					ec.pChunk = nullptr;
					ec.pEntity = nullptr;
					return !s.failed();
				};

				uint32_t newEntities = 0;
				s.load(newEntities);
				if (s.failed() || (s.has_bytes() && (uint64_t)newEntities > remainingBytes()))
					return failLoad();

				loadedLocations.reserve(newEntities);
				const uint32_t baseSavedEntityId = version >= 7 ? (lastCoreComponentId + 1) : lastCoreComponentId;
				GAIA_FOR(newEntities) {
					bool isAlive = false;
					s.load(isAlive);
					if (s.failed())
						return failLoad();

					if (isAlive) {
						LoadedEntityRecordPayload payload{};
						if (!loadEntityPayload(payload))
							return failLoad();
						if (version < 7 && payload.ec.idx <= lastCoreComponentId) {
							auto& coreEc = m_recs.entities[payload.ec.idx];
							coreEc.flags = (EntityContainerFlagsType)(payload.ec.flags &
																												(~(EntityContainerFlagsType)EntityContainerFlags::Load));
							continue;
						}
						const uint32_t slot = payload.ec.idx;
						m_recs.entities.add_live(GAIA_MOV(payload.ec));
						LoadedRecordLocation loc;
						loc.archetypeIdx = payload.archetypeIdx;
						loc.chunkIdx = payload.chunkIdx;
						loc.recordSlot = slot;
						loadedLocations.push_back(loc);
					} else {
						Identifier id = IdentifierBad;
						uint32_t nextFreeIdx = Entity::IdMask;
						s.load(id);
						s.load(nextFreeIdx);
						if (s.failed())
							return failLoad();

						auto entity = Entity(id);
						entity = detail::remap_loaded_entity(entity, lastCoreComponentId, currLastCoreComponentId);
						nextFreeIdx = remapLoadedEntityId(nextFreeIdx);
						if (entity.id() != remapLoadedEntityId(baseSavedEntityId + i))
							return failLoad();
						if (entity.id() > currLastCoreComponentId)
							m_recs.entities.add_free(entity, nextFreeIdx);
					}
				}

				uint32_t pairsCnt = 0;
				s.load(pairsCnt);
				if (s.failed() || (s.has_bytes() && (uint64_t)pairsCnt > remainingBytes() / sizeof(uint32_t)))
					return failLoad();

				GAIA_FOR(pairsCnt) {
					LoadedEntityRecordPayload payload{};
					if (!loadEntityPayload(payload))
						return failLoad();
					auto& ec = payload.ec;
					if (ec.idx >= m_recs.entities.size() || ec.data.gen >= m_recs.entities.size())
						return failLoad();

					// Pair record containers identify their chunk row as an entity. Rebuild the canonical
					// pair key from its live endpoints so the lookup key keeps the entity bit clear.
					const Entity pair = Pair(m_recs.entities.handle(ec.idx), m_recs.entities.handle(ec.data.gen));
					const bool added = m_recs.pair_record_try_add(pair, GAIA_MOV(ec));
					if (!added)
						return failLoad();
					LoadedRecordLocation loc;
					loc.archetypeIdx = payload.archetypeIdx;
					loc.chunkIdx = payload.chunkIdx;
					loc.pairEntity = pair;
					loadedLocations.push_back(loc);
				}

				s.load(m_recs.entities.m_nextFreeIdx);
				m_recs.entities.m_nextFreeIdx = remapLoadedEntityId(m_recs.entities.m_nextFreeIdx);
				s.load(m_recs.entities.m_freeItems);
				if (s.failed())
					return failLoad();
			}

			cnt::map<uint32_t, SavedArchetypeEntry> savedArchetypes;

			// World
			{
				uint32_t archetypesSize = 0;
				s.load(archetypesSize);
				if (s.failed() || (s.has_bytes() && (uint64_t)archetypesSize > remainingBytes() / sizeof(uint32_t)))
					return failLoad();

				m_archetypes.reserve(m_archetypes.size() + archetypesSize);
				GAIA_FOR(archetypesSize) {
					uint32_t idsSize = 0;
					s.load(idsSize);
					if (s.failed() || idsSize > ChunkHeader::MAX_COMPONENTS)
						return failLoad();

					Entity ids[ChunkHeader::MAX_COMPONENTS];
					GAIA_FOR_(idsSize, j) {
						s.load(ids[j]);
						if (s.failed() || ids[j] == EntityBad)
							return failLoad();
						if (ids[j].pair()) {
							if (!m_recs.pair_record_contains(ids[j]))
								return failLoad();
						} else if (ids[j].id() >= m_recs.entities.size()) {
							return failLoad();
						}
					}

					// Calculate the lookup hash
					const auto hashLookup = calc_lookup_hash({&ids[0], idsSize}).hash;

					auto* pArchetype = find_archetype({hashLookup}, {&ids[0], idsSize});
					if (pArchetype == nullptr) {
						// Create the archetype
						pArchetype = create_archetype({&ids[0], idsSize});
						pArchetype->set_hashes({hashLookup});

						// Register the archetype in the world
						reg_archetype(pArchetype);
					}

					const bool preserveMerge = currLastCoreComponentId > lastCoreComponentId && !pArchetype->empty();
					if (!preserveMerge && !pArchetype->empty()) {
						// Destroy any surviving pre-load rows in this archetype under LoadSafeRefScope before
						// deserialization so custom component loaders observe symmetric SafeEntity refcounting.
#if GAIA_USE_SAFE_ENTITY
						LoadSafeRefScope safeRefScope(*this);
#endif
						while (!pArchetype->chunks().empty()) {
							auto* pOldChunk = pArchetype->chunks().back();
							const auto ev = pOldChunk->entity_view();
							GAIA_FOR_(ev.size(), rowIdx) {
								if (auto* pEc = try_fetch_record(ev[rowIdx]); pEc != nullptr && pEc->pChunk == pOldChunk) {
									pEc->flags |= (EntityContainerFlagsType)EntityContainerFlags::Load;
									pEc->pArchetype = nullptr;
									pEc->pChunk = nullptr;
									pEc->pEntity = nullptr;
								}
							}
							pArchetype->del(pOldChunk);
						}
					}
					uint32_t savedListIdx = BadIndex;
					const bool archLoaded = preserveMerge
																			? load_archetype_preserving_core(*pArchetype, s, header, savedListIdx)
																			: pArchetype->load(s, savedListIdx);
					if (!archLoaded)
						return failLoad();

					SavedArchetypeEntry mapEntry;
					mapEntry.pArchetype = pArchetype;
					mapEntry.preservedMerge = preserveMerge;
					savedArchetypes[savedListIdx] = mapEntry;

					if (!preserveMerge) {
						for (auto* pChunk: pArchetype->chunks()) {
							const auto ev = pChunk->entity_view();
							const uint16_t rowCnt = (uint16_t)ev.size();
							GAIA_FOR_(rowCnt, rowIdx) {
								const Entity chunkEntity = ev[rowIdx];
								EntityContainer* pCoreEc = nullptr;
								if (chunkEntity.pair()) {
									if (chunkEntity.id() > lastCoreComponentId || chunkEntity.gen() > lastCoreComponentId)
										continue;
									pCoreEc = m_recs.pair_record_find(chunkEntity);
									if (pCoreEc == nullptr)
										continue;
								} else {
									if (chunkEntity.id() > lastCoreComponentId)
										continue;
									pCoreEc = &m_recs.entities[chunkEntity.id()];
								}
								if (pCoreEc->pArchetype != nullptr && pCoreEc->pArchetype != pArchetype &&
										pCoreEc->pChunk != nullptr) {
#if GAIA_USE_SAFE_ENTITY
									LoadSafeRefScope safeRefScope(*this);
#endif
									auto* pOldArchetype = pCoreEc->pArchetype;
									auto* pOldChunk = pCoreEc->pChunk;
									pOldArchetype->remove_entity_raw(*pOldChunk, pCoreEc->row, m_recs);
									if (pOldChunk->empty())
										pOldArchetype->del(pOldChunk);
								}
								pCoreEc->flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::Load);
								pCoreEc->pArchetype = pArchetype;
								pCoreEc->pChunk = pChunk;
								pCoreEc->row = (uint16_t)rowIdx;
								pCoreEc->pEntity = &ev[rowIdx];
								pCoreEc->data.dis = pChunk->enabled((uint16_t)rowIdx) ? 0 : 1;
							}
						}
					}

					if (version >= 7) {
						bool reqDel = false;
						s.load(reqDel);
						if (s.failed())
							return failLoad();
						if (reqDel) {
							pArchetype->req_del();
							update_version(m_archetypeDeleteVersion);
							m_reqArchetypesToDel.insert(ArchetypeLookupKey(pArchetype->lookup_hash(), pArchetype));
							if (pArchetype->max_lifespan() == 0) {
								pArchetype->set_max_lifespan(1);
								try_enqueue_archetype_for_deletion(*pArchetype);
							} else if (pArchetype->empty()) {
								try_enqueue_archetype_for_deletion(*pArchetype);
							}
						}
					}

					if (!m_hasRequiresPolicy) {
						for (const auto archEntity: pArchetype->ids_view()) {
							if (archEntity.pair() && archEntity.id() == Requires.id()) {
								m_hasRequiresPolicy = true;
								break;
							}
						}
					}
				}

				s.load(m_worldVersion);
				if (s.failed())
					return failLoad();
				update_version(m_structuralVersion);
			}

			// Resolve entity and pair record locations before loading sparse stores so any failure
			// never leaves integer-cast indices or Load flags inside m_recs.
			for (const auto& loc: loadedLocations) {
				if (loc.pairEntity != EntityBad) {
					auto* pEc = m_recs.pair_record_find(loc.pairEntity);
					if (pEc == nullptr || !apply_loaded_record_location(*pEc, loc, savedArchetypes))
						return failLoad();
				} else {
					if (loc.recordSlot >= m_recs.entities.size() ||
							!apply_loaded_record_location(m_recs.entities[loc.recordSlot], loc, savedArchetypes))
						return failLoad();
				}
			}

			// Core entities and init core pairs are not serialized in the EntityContainer table.
			// Recompute their archetype-derived flags before scanning policy flags and loading edges.
			for (uint32_t coreId = 0; coreId <= currLastCoreComponentId; ++coreId) {
				auto& coreEc = m_recs.entities[coreId];
				if (coreEc.pArchetype != nullptr)
					coreEc.flags = core_flags_from_archetype_ids(EntityContainer::handle(coreEc), coreEc.pArchetype->ids_view());
			}
			const Entity initCorePairs[] = {Pair(OnDelete, Error), Pair(OnDeleteTarget, Delete)};
			for (const auto pairEntity: initCorePairs) {
				if (auto* pPairEc = m_recs.pair_record_find(pairEntity); pPairEc != nullptr && pPairEc->pArchetype != nullptr)
					pPairEc->flags = core_flags_from_archetype_ids(pairEntity, pPairEc->pArchetype->ids_view());
			}

			// Rebuild pair lookup and global policy flags across all stored entities and pairs.
			m_pairLookup.clear();
			for (auto it = m_recs.pair_record_begin(); it != m_recs.pair_record_end(); ++it) {
				const Entity pairEntity = it->first.entity();
				add_pair_lookup_from_record(pairEntity);
				if (pairEntity.id() == Requires.id())
					m_hasRequiresPolicy = true;
				if ((it->second.flags & EntityContainerFlags::HasCantCombine) != 0)
					m_hasCantCombinePolicy = true;
				if ((it->second.flags & (EntityContainerFlags::OnDeleteTarget_Delete | EntityContainerFlags::OnDeleteTarget_Remove |
																 EntityContainerFlags::OnDeleteTarget_Error)) != 0) {
					m_hasOnDeleteTargetPolicy = true;
				}
			}

			for (const auto& ec: m_recs.entities) {
				if ((ec.flags & EntityContainerFlags::HasCantCombine) != 0)
					m_hasCantCombinePolicy = true;
				if ((ec.flags & (EntityContainerFlags::OnDeleteTarget_Delete | EntityContainerFlags::OnDeleteTarget_Remove |
												 EntityContainerFlags::OnDeleteTarget_Error)) != 0) {
					m_hasOnDeleteTargetPolicy = true;
				}
				if (ec.idx >= m_recs.entities.size() || m_recs.entities.handle(ec.idx) != EntityContainer::handle(ec))
					return failLoad();
				// Deleted entities waiting for their record to be freed have no storage
				if ((ec.flags & EntityContainerFlags::DeleteRequested) != 0)
					continue;
				if (ec.pArchetype == nullptr || ec.pChunk == nullptr || ec.pEntity == nullptr)
					return failLoad();
			}

			if (version < WorldSerializerVersion) {
				for (const auto* pItem: m_compCache.m_items) {
					GAIA_ASSERT(pItem != nullptr);
					auto comp = pItem->comp;
					comp.data.id = pItem->entity.id();
					sync_component_record(pItem->entity, comp);
				}
			}

			if (version >= 5 && !load_sparse_component_stores(s))
				return failLoad();
			for (const auto& sparseEntry: m_sparseComponentsByComp) {
				const auto compEntity = sparseEntry.first.entity();
				if (compEntity.pair() && compEntity.id() == Requires.id()) {
					m_hasRequiresPolicy = true;
					break;
				}
			}

			if (version >= 4) {
				uint32_t edgeCnt = 0;
				s.load(edgeCnt);
				if (s.failed() || (s.has_bytes() && (uint64_t)edgeCnt > remainingBytes() / sizeof(Identifier)))
					return failLoad();

				GAIA_FOR(edgeCnt) {
					Entity source;
					Entity relation;
					Entity target;
					s.load(source);
					s.load(relation);
					s.load(target);
					if (s.failed())
						return failLoad();

					if (!valid(source) || !valid(relation) || !valid(target) ||
							!relation_uses_non_fragmenting_storage(relation))
						continue;

					const Entity edgePair = Pair(relation, target);
					assign_pair(edgePair, *m_pEntityArchetype);
					nonfragmenting_relation_set(source, relation, target);
					if (relation == Requires) {
						m_hasRequiresPolicy = true;
					} else if (relation == CantCombine) {
						fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::HasCantCombine;
						m_hasCantCombinePolicy = true;
					} else if (relation == Is) {
						fetch(edgePair).flags |= (EntityContainerFlagsType)EntityContainerFlags::HasAliasOf;
					} else if (relation == OnDelete) {
						if (target == Delete)
							fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::OnDelete_Delete;
						else if (target == Remove)
							fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::OnDelete_Remove;
						else if (target == Error)
							fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::OnDelete_Error;
					} else if (relation == OnDeleteTarget) {
						if (target == Delete) {
							fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::OnDeleteTarget_Delete;
							m_hasOnDeleteTargetPolicy = true;
						} else if (target == Remove) {
							fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::OnDeleteTarget_Remove;
							m_hasOnDeleteTargetPolicy = true;
						} else if (target == Error) {
							fetch(source).flags |= (EntityContainerFlagsType)EntityContainerFlags::OnDeleteTarget_Error;
							m_hasOnDeleteTargetPolicy = true;
						}
					}
				}
			}

			// Complete sparse-singleton and propagated target OnDeleteTarget flags on core entities.
			auto completeCorePostLoadFlags = [&](Entity entity, EntityContainer& ec) {
				if (const auto itSparse = m_sparseComponentsByComp.find(EntityLookupKey(entity));
						itSparse != m_sparseComponentsByComp.end() && itSparse->second.has(entity)) {
					ec.flags |= (EntityContainerFlagsType)EntityContainerFlags::IsSingleton;
				}

				struct TargetPolicySpec {
					EntityContainerFlags flag;
					Entity policyTarget;
				};
				const TargetPolicySpec specs[] = {
					{EntityContainerFlags::OnDeleteTarget_Delete, Delete},
					{EntityContainerFlags::OnDeleteTarget_Remove, Remove},
					{EntityContainerFlags::OnDeleteTarget_Error, Error},
				};
				for (const auto& spec: specs) {
					if ((ec.flags & spec.flag) != 0)
						continue;
					OnDeleteTargetRefQuery q{};
					q.target = entity;
					q.policyFlag = spec.flag;
					q.policyTarget = spec.policyTarget;
					if (has_on_delete_target_reference(q)) {
						ec.flags |= (EntityContainerFlagsType)spec.flag;
						m_hasOnDeleteTargetPolicy = true;
					}
				}
			};
			for (uint32_t coreId = 0; coreId <= currLastCoreComponentId; ++coreId) {
				auto& coreEc = m_recs.entities[coreId];
				if (coreEc.pArchetype != nullptr)
					completeCorePostLoadFlags(EntityContainer::handle(coreEc), coreEc);
			}

			relink_loaded_is_relations();
			rebuild_loaded_component_bases();

			// Entity names
			{
				bool seenEntityDescName = false;
				bool seenComponentName = false;
				cnt::darray_ext<char, ComponentCacheItem::MaxNameLength> nameBuf;
				uint32_t cnt = 0;
				s.load(cnt);
				if (s.failed() || (s.has_bytes() && (uint64_t)cnt > remainingBytes() / sizeof(Identifier)))
					return failLoad();

				GAIA_FOR(cnt) {
					Entity entity;
					s.load(entity);
					if (s.failed() || entity.pair() || entity.id() >= m_recs.entities.size())
						return failLoad();
					if (entity == GAIA_ID(EntityDesc))
						seenEntityDescName = true;
					else if (entity == GAIA_ID(Component))
						seenComponentName = true;

					const auto& ec = m_recs.entities[entity.id()];
					if (ec.pChunk == nullptr || ec.row >= ec.pChunk->size())
						return failLoad();
					const auto compIdx = core::get_index(ec.pChunk->ids_view(), GAIA_ID(EntityDesc));
					if (compIdx == BadIndex)
						return failLoad();
					auto* pDesc = reinterpret_cast<EntityDesc*>(ec.pChunk->comp_ptr_mut(compIdx, ec.row));
					GAIA_ASSERT(core::check_alignment(pDesc));

					uint8_t nameStorageKind = 0;
					if (version >= 7) {
						s.load(nameStorageKind);
						if (s.failed() || nameStorageKind > 2)
							return failLoad();
					} else {
						bool isOwned = false;
						s.load(isOwned);
						if (s.failed())
							return failLoad();
						nameStorageKind = isOwned ? 1 : (entity.comp() ? 2 : 0);
					}

					auto eraseDefaultCoreName = [&](Entity namedEntity) {
						if (namedEntity.pair() || namedEntity.id() > currLastCoreComponentId)
							return;
						if (const auto* pItem = comp_cache().find(namedEntity); pItem != nullptr) {
							const auto sym = pItem->symbol_name();
							const auto itDef = m_nameToEntity.find(EntityNameLookupKey(sym.data(), sym.size(), 0));
							if (itDef != m_nameToEntity.end() && itDef->second == namedEntity && !itDef->first.owned())
								m_nameToEntity.erase(itDef);
						}
					};

					auto isValidLoadedName = [](util::str_view str) -> bool {
						if (str.size() >= ComponentCacheItem::MaxNameLength)
							return false;
						GAIA_FOR_(str.size(), charIdx) {
							const char ch = str.data()[charIdx];
							if (ch == '.' || ch == '\0')
								return false;
						}
						return true;
					};

					if (nameStorageKind == 2) {
						const auto* pCi = comp_cache().find(entity);
						if (pCi == nullptr)
							return failLoad();
						const auto symbol = pCi->symbol_name();
						pDesc->name = symbol.data();
						if (version >= 7 && pDesc->name_len != symbol.size())
							return failLoad();
						pDesc->name_len = symbol.size();
						m_nameToEntity.try_emplace(EntityNameLookupKey(pDesc->name, pDesc->name_len, 0), entity);
					} else if (nameStorageKind == 0) {
						uint32_t len = 0;
						s.load(len);
						uint64_t ptr_val = 0;
						s.load_raw(&ptr_val, sizeof(ptr_val), ser::serialization_type_id::u64);
						if (s.failed())
							return failLoad();

						eraseDefaultCoreName(entity);
						pDesc->name = (const char*)ptr_val;
						pDesc->name_len = len;
						m_nameToEntity.try_emplace(EntityNameLookupKey(pDesc->name, pDesc->name_len, 0), entity);
					} else {
						uint32_t len = 0;
						s.load(len);
						if (s.failed() || len >= ComponentCacheItem::MaxNameLength)
							return failLoad();

						eraseDefaultCoreName(entity);
						util::str_view entityStr;
						if (!read_serialized_string(s, len, nameBuf, entityStr))
							return failLoad();

						pDesc->name = nullptr;
						pDesc->name_len = 0;
						if (len > 0) {
							if (!isValidLoadedName(entityStr))
								return failLoad();
							name(entity, entityStr.data(), entityStr.size());
						}
					}
				}

				auto refreshCoreSymDesc = [&](Entity coreCompEntity) {
					const auto& coreEc = m_recs.entities[coreCompEntity.id()];
					if (coreEc.pChunk == nullptr || coreEc.row >= coreEc.pChunk->size())
						return;
					const auto compIdx = core::get_index(coreEc.pChunk->ids_view(), GAIA_ID(EntityDesc));
					if (compIdx == BadIndex)
						return;
					auto* pDesc = reinterpret_cast<EntityDesc*>(coreEc.pChunk->comp_ptr_mut(compIdx, coreEc.row));
					if (pDesc->name == nullptr)
						return;
					const auto sym = comp_cache().get(coreCompEntity).symbol_name();
					pDesc->name = sym.data();
					pDesc->name_len = sym.size();
				};
				if (!seenEntityDescName)
					refreshCoreSymDesc(GAIA_ID(EntityDesc));
				if (!seenComponentName)
					refreshCoreSymDesc(GAIA_ID(Component));
			}

			// Entity aliases
			{
				for (auto& ec: m_recs.entities) {
					const auto entity = EntityContainer::handle(ec);
					// Deleted entities waiting for their record to be freed have no storage
					if (entity.pair() || ec.pChunk == nullptr)
						continue;

					const auto compIdx = core::get_index(ec.pChunk->ids_view(), GAIA_ID(EntityDesc));
					if (compIdx == BadIndex)
						continue;

					auto* pDesc = reinterpret_cast<EntityDesc*>(ec.pChunk->comp_ptr_mut(compIdx, ec.row));
					GAIA_ASSERT(core::check_alignment(pDesc));
					pDesc->alias = nullptr;
					pDesc->alias_len = 0;
				}

				cnt::darray_ext<char, ComponentCacheItem::MaxNameLength> aliasBuf;
				uint32_t cnt = 0;
				s.load(cnt);
				if (s.failed() || (s.has_bytes() && (uint64_t)cnt > remainingBytes() / sizeof(Identifier)))
					return failLoad();

				GAIA_FOR(cnt) {
					Entity entity;
					s.load(entity);
					if (s.failed() || entity.pair() || entity.id() >= m_recs.entities.size())
						return failLoad();

					const auto& ec = m_recs.entities[entity.id()];
					if (ec.pChunk == nullptr || ec.row >= ec.pChunk->size())
						return failLoad();
					const auto compIdx = core::get_index(ec.pChunk->ids_view(), GAIA_ID(EntityDesc));
					if (compIdx == BadIndex)
						return failLoad();
					auto* pDesc = reinterpret_cast<EntityDesc*>(ec.pChunk->comp_ptr_mut(compIdx, ec.row));
					GAIA_ASSERT(core::check_alignment(pDesc));

					uint32_t len = 0;
					s.load(len);
					if (s.failed() || len >= ComponentCacheItem::MaxNameLength)
						return failLoad();

					util::str_view aliasStr;
					if (!read_serialized_string(s, len, aliasBuf, aliasStr))
						return failLoad();

					pDesc->alias = nullptr;
					pDesc->alias_len = 0;
					if (len > 0) {
						GAIA_FOR_(aliasStr.size(), charIdx) {
							const char ch = aliasStr.data()[charIdx];
							if (ch == '.' || ch == '\0')
								return failLoad();
						}
						alias(entity, aliasStr.data(), aliasStr.size());
					}
				}
			}

			return !s.failed();
		}
	} // namespace ecs
} // namespace gaia
