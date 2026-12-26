#pragma once

namespace gaia {
	namespace ecs {
		//! \cond INTERNAL
		namespace detail {
			template <typename T>
			IterTermDesc ChunkIterTypedOps::term_desc(const ChunkIterImpl& self) {
				using Arg = core::rem_cvref_t<T>;
				IterTermDesc desc;
				if constexpr (std::is_same_v<Arg, Entity>) {
					desc.termId = EntityBad;
					desc.isEntity = true;
				} else {
					desc.termId = world_query_arg_id<Arg>(*const_cast<World*>(self.world()));
					desc.isEntity = false;
					desc.usesSparseStorage = uses_ct_sparse_storage_v<Arg>;
					desc.storageKnown = desc.usesSparseStorage;
				}
				return desc;
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any_mapped_impl(
					const ChunkIterImpl& self, uint32_t termIdx, const IterTermDesc& desc) {
				using U = typename actual_type_t<T>::Type;

				if constexpr (mem::is_soa_layout_v<U>) {
					const auto compIdx = self.m_pCompIndices[termIdx];
					if (compIdx == 0xFF) {
						const auto* pEntities = self.m_pChunk->entity_view().data() + self.from();
						GAIA_ASSERT(desc.termId != EntityBad);
						return SoATermViewGet<U>{nullptr, 0, pEntities, const_cast<World*>(self.world()), desc.termId, 0, self.size()};
					}

					GAIA_ASSERT(compIdx < self.m_pChunk->ids_view().size());
					return SoATermViewGet<U>{
							self.m_pChunk->comp_ptr(compIdx),
							self.m_pChunk->capacity(),
							nullptr,
							const_cast<World*>(self.world()),
							EntityBad,
							self.from(),
							self.size()};
				} else {
					const auto compIdx = self.m_pCompIndices[termIdx];
					if (desc.usesSparseStorage)
						return EntityTermViewGet<U>::entity(
								self.m_pChunk->entity_view().data() + self.from(), const_cast<World*>(self.world()), desc.termId,
								self.size());

					if (compIdx == 0xFF) {
						GAIA_ASSERT(desc.termId != EntityBad);
						if (!self.m_inheritedData.empty()) {
							const auto* pInheritedValue = reinterpret_cast<const U*>(self.m_inheritedData[termIdx]);
							if (pInheritedValue != nullptr)
								return EntityTermViewGet<U>::inherited(pInheritedValue, self.size());
						}
						if (world_term_uses_inherit_policy(*self.world(), desc.termId)) {
							return EntityTermViewGet<U>::entity_chunk_stable(
									self.m_pChunk->entity_view().data() + self.from(), self.m_pChunk, const_cast<World*>(self.world()),
									desc.termId, self.from(), self.size());
						}
						return EntityTermViewGet<U>::entity(
								self.m_pChunk->entity_view().data() + self.from(), const_cast<World*>(self.world()), desc.termId,
								self.size());
					}
					GAIA_ASSERT(compIdx < self.m_pChunk->ids_view().size());

					auto* pData = reinterpret_cast<const U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
					auto view = EntityTermViewGet<U>::pointer(pData, self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride(compIdx);
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any(const ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				if constexpr (std::is_same_v<U, Entity>) {
					if GAIA_UNLIKELY (self.has_entity_snapshot())
						return mem::auto_view_policy_get<U>{self.entity_rows()};
					return self.m_pChunk->template view<T>(self.from(), self.to());
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					const auto srcEntity = self.resolve_fixed_term_src(desc.termId);
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewGetSparse<U>{
							self.m_pChunk->entity_view().data() + self.from(),
							pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, desc.termId),
							desc.termId,
							self.size(),
							srcEntity};
				} else if constexpr (mem::is_soa_layout_v<U>) {
					const auto desc = self.resolved_term_desc(ChunkIterTypedOps::template term_desc<T>(self));
					auto* pWorld = const_cast<World*>(self.world());
					const auto srcEntity = self.resolve_fixed_term_src(desc.termId);
					if (srcEntity != EntityBad)
						return SoATermViewGet<U>{nullptr, 0, nullptr, pWorld, desc.termId, 0, self.size(), srcEntity};

					const auto termIdx = self.find_term_idx(desc.termId);
					if (termIdx != BadIndex && self.m_pCompIndices != nullptr)
						return view_any_mapped_impl<T>(self, termIdx, desc);

					const auto compIdx = self.m_pChunk->find_comp_idx(desc.termId);
					if (compIdx != BadIndex)
						return SoATermViewGet<U>{
								self.m_pChunk->comp_ptr(compIdx), self.m_pChunk->capacity(), nullptr, pWorld, EntityBad, self.from(),
								self.size()};

					return SoATermViewGet<U>{
							nullptr, 0, self.m_pChunk->entity_view().data() + self.from(), pWorld, desc.termId, 0, self.size()};
				} else {
					const auto desc = self.resolved_term_desc(ChunkIterTypedOps::template term_desc<T>(self));
					auto* pWorld = const_cast<World*>(self.world());
					const auto srcEntity = self.resolve_fixed_term_src(desc.termId);
					if (srcEntity != EntityBad)
						return EntityTermViewGet<U>::inherited(
								world_query_inherited_arg_data_const<U>(*pWorld, srcEntity, desc.termId), self.size());

					const auto termIdx = self.find_term_idx(desc.termId);
					if (termIdx != BadIndex && self.m_pCompIndices != nullptr)
						return view_any_mapped_impl<T>(self, termIdx, desc);

					if (desc.usesSparseStorage)
						return EntityTermViewGet<U>::entity(
								self.m_pChunk->entity_view().data() + self.from(), pWorld, desc.termId, self.size());

					const auto compIdx = self.m_pChunk->find_comp_idx(desc.termId);
					if (compIdx != BadIndex) {
						auto* pData = reinterpret_cast<const U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
						auto view = EntityTermViewGet<U>::pointer(pData, self.size());
						if constexpr (mem::is_strided_aos_v<U>)
							view.stride = self.m_pChunk->comp_stride((uint8_t)compIdx);
						return view;
					}

					if (world_term_uses_inherit_policy(*pWorld, desc.termId)) {
						return EntityTermViewGet<U>::entity_chunk_stable(
								self.m_pChunk->entity_view().data() + self.from(), self.m_pChunk, pWorld, desc.termId, self.from(),
								self.size());
					}
					return EntityTermViewGet<U>::entity(
							self.m_pChunk->entity_view().data() + self.from(), pWorld, desc.termId, self.size());
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any(ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;

				if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					const auto termId = fixedSrc.src != EntityBad ? ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId)
																												: desc.termId;
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewGetSparse<U>{
							self.m_pChunk->entity_view().data() + self.from(),
							pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, termId),
							termId,
							self.size(),
							fixedSrc.src};
				} else {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					if (fixedSrc.src != EntityBad) {
						const auto termId = ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId);
						auto* pWorld = const_cast<World*>(self.world());
						if constexpr (mem::is_soa_layout_v<U>)
							return SoATermViewGet<U>{nullptr, 0, nullptr, pWorld, termId, 0, self.size(), fixedSrc.src};
						else
							return EntityTermViewGet<U>::inherited(
									world_query_inherited_arg_data_const<U>(*pWorld, fixedSrc.src, termId), self.size());
					}
					return view_any_mapped_impl<T>(self, termIdx, desc);
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view(const ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				if constexpr (std::is_same_v<U, Entity>) {
					if GAIA_UNLIKELY (self.has_entity_snapshot())
						return mem::auto_view_policy_get<U>{self.entity_rows()};
					return self.m_pChunk->template view<T>(self.from(), self.to());
				} else if constexpr (mem::is_soa_layout_v<U>) {
					const auto view = self.m_pChunk->template view<T>(self.from(), self.to());
					return SoATermViewGetPointer<U>{(const uint8_t*)view.data(), (uint32_t)view.size(), self.from(), self.size()};
				} else {
					const auto chunkView = self.m_pChunk->template view<T>(self.from(), self.to());
					EntityTermViewGetPointer<U> view{reinterpret_cast<const U*>(chunkView.data()), self.size()};
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = (uint16_t)chunkView.stride();
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view(const ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				const auto compIdx = self.m_pCompIndices[termIdx];
				GAIA_ASSERT(compIdx != 0xFF);

				if constexpr (mem::is_soa_layout_v<U>)
					return SoATermViewGetPointer<U>{
							self.m_pChunk->comp_ptr(compIdx), self.m_pChunk->capacity(), self.from(), self.size()};
				else {
					auto* pData = reinterpret_cast<const U*>(self.m_pChunk->comp_ptr(compIdx, self.from()));
					EntityTermViewGetPointer<U> view{pData, self.size()};
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride(compIdx);
					return view;
				}
			}

			template <typename T, bool TrackWrite>
			auto ChunkIterTypedOps::view_any_mut_impl(ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via view_mut is forbidden");
				const bool writeIm = TrackWrite ? self.m_writeIm : false;

				if constexpr (mem::is_soa_layout_v<U>) {
					const auto desc = self.resolved_term_desc(ChunkIterTypedOps::template term_desc<T>(self));
					auto* pWorld = const_cast<World*>(self.world());
					const auto srcEntity = self.resolve_fixed_term_src(desc.termId);
					if (srcEntity != EntityBad) {
						if constexpr (TrackWrite) {
							if (!self.touch_term(desc.termId))
								return self.template entity_soa_view_set_empty<U>(writeIm);
						}
						return SoATermViewSet<U>{nullptr, 0, nullptr, pWorld, desc.termId, 0, self.size(), writeIm, srcEntity};
					}

					const auto termIdx = self.find_term_idx(desc.termId);
					if (termIdx != BadIndex && self.m_pCompIndices != nullptr) {
						const auto mappedCompIdx = self.m_pCompIndices[termIdx];
						if (mappedCompIdx == 0xFF) {
							if constexpr (TrackWrite) {
								if (!self.touch_term(desc.termId))
									return self.template entity_soa_view_set_empty<U>(writeIm);
							}
							return self.template entity_soa_view_set<U>(desc.termId, writeIm);
						}

						if constexpr (TrackWrite) {
							self.touch_comp_idx(mappedCompIdx);
							if (self.m_writeIm)
								self.m_pChunk->update_world_version(mappedCompIdx);
						}
						return SoATermViewSet<U>{
								self.m_pChunk->comp_ptr_mut(mappedCompIdx),
								self.m_pChunk->capacity(),
								nullptr,
								pWorld,
								EntityBad,
								self.from(),
								self.size(),
								writeIm};
					}

					const auto compIdx = self.m_pChunk->find_comp_idx(desc.termId);
					if (compIdx == BadIndex) {
						if constexpr (TrackWrite) {
							if (!self.touch_term(desc.termId))
								return self.template entity_soa_view_set_empty<U>(writeIm);
						}
						return self.template entity_soa_view_set<U>(desc.termId, writeIm);
					}

					if constexpr (TrackWrite) {
						self.touch_comp_idx((uint8_t)compIdx);
						if (self.m_writeIm)
							self.m_pChunk->update_world_version((uint16_t)compIdx);
					}
					return SoATermViewSet<U>{
							self.m_pChunk->comp_ptr_mut(compIdx),
							self.m_pChunk->capacity(),
							nullptr,
							pWorld,
							EntityBad,
							self.from(),
							self.size(),
							writeIm};
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					if constexpr (TrackWrite) {
						if (!self.touch_term(desc.termId))
							return EntityTermViewSetSparse<U>{};
					}
					const auto srcEntity = self.resolve_fixed_term_src(desc.termId);
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							srcEntity != EntityBad ? nullptr : self.entity_snapshot(),
							pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, desc.termId),
							desc.termId,
							self.size(),
							srcEntity};
				} else {
					const auto desc = self.resolved_term_desc(ChunkIterTypedOps::template term_desc<T>(self));
					auto* pWorld = const_cast<World*>(self.world());
					const auto srcEntity = self.resolve_fixed_term_src(desc.termId);
					if (srcEntity != EntityBad) {
						if constexpr (TrackWrite) {
							if (!self.touch_term(desc.termId))
								return self.template entity_view_set_empty<U>(writeIm);
						}
						auto* pData = writeIm ? &world_query_entity_arg_by_id<U&>(*pWorld, srcEntity, desc.termId)
																	: &world_query_entity_arg_by_id_raw<U&>(*pWorld, srcEntity, desc.termId);
						return EntityTermViewSet<U>::single(pData, self.size());
					}

					const auto termIdx = self.find_term_idx(desc.termId);
					if (termIdx != BadIndex && self.m_pCompIndices != nullptr) {
						const auto mappedCompIdx = self.m_pCompIndices[termIdx];
						if (desc.usesSparseStorage || mappedCompIdx == 0xFF) {
							if constexpr (TrackWrite) {
								if (!self.touch_term(desc.termId))
									return self.template entity_view_set_empty<U>(writeIm);
							}
							return self.template entity_view_set<U>(desc.termId, writeIm);
						}

						if constexpr (TrackWrite) {
							self.touch_comp_idx(mappedCompIdx);
							if (self.m_writeIm)
								self.m_pChunk->update_world_version(mappedCompIdx);
						}
						auto* pData = reinterpret_cast<U*>(self.m_pChunk->comp_ptr_mut(mappedCompIdx, self.from()));
						auto view = EntityTermViewSet<U>::pointer(pData, self.size());
						if constexpr (mem::is_strided_aos_v<U>)
							view.stride = self.m_pChunk->comp_stride(mappedCompIdx);
						return view;
					}

					if (desc.usesSparseStorage) {
						if constexpr (TrackWrite) {
							if (!self.touch_term(desc.termId))
								return self.template entity_view_set_empty<U>(writeIm);
						}
						return self.template entity_view_set<U>(desc.termId, writeIm);
					}

					const auto compIdx = self.m_pChunk->find_comp_idx(desc.termId);
					if (compIdx == BadIndex) {
						if constexpr (TrackWrite) {
							if (!self.touch_term(desc.termId))
								return self.template entity_view_set_empty<U>(writeIm);
						}
						return self.template entity_view_set<U>(desc.termId, writeIm);
					}

					if constexpr (TrackWrite) {
						self.touch_comp_idx((uint8_t)compIdx);
						if (self.m_writeIm)
							self.m_pChunk->update_world_version((uint16_t)compIdx);
					}
					auto* pData = reinterpret_cast<U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
					auto view = EntityTermViewSet<U>::pointer(pData, self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride((uint8_t)compIdx);
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any_mut(ChunkIterImpl& self) {
				return view_any_mut_impl<T, true>(self);
			}

			template <typename T>
			auto ChunkIterTypedOps::view_mut(ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via view_mut is forbidden");
				const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
				const bool tracked = self.touch_term_desc(desc);
				if constexpr (mem::is_soa_layout_v<U>) {
					if (!tracked)
						return SoATermViewSetPointer<U>{};
					auto view = self.m_writeIm ? self.m_pChunk->template view_mut<T>(self.from(), self.to())
																		 : self.m_pChunk->template sview_mut<T>(self.from(), self.to());
					return SoATermViewSetPointer<U>{(uint8_t*)view.data(), (uint32_t)view.size(), self.from(), self.size()};
				} else {
					if (!tracked)
						return EntityTermViewSetPointer<U>{};
					const auto chunkView = self.m_writeIm ? self.m_pChunk->template view_mut<T>(self.from(), self.to())
																								: self.m_pChunk->template sview_mut<T>(self.from(), self.to());
					EntityTermViewSetPointer<U> view{reinterpret_cast<U*>(chunkView.data()), self.size()};
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = (uint16_t)chunkView.stride();
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view_mut(ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via view_mut is forbidden");
				const auto compIdx = self.m_pCompIndices[termIdx];
				GAIA_ASSERT(compIdx != 0xFF);
				self.touch_comp_idx(compIdx);

				if constexpr (mem::is_soa_layout_v<U>) {
					if (self.m_writeIm)
						self.m_pChunk->update_world_version(compIdx);
					return SoATermViewSetPointer<U>{
							self.m_pChunk->comp_ptr_mut(compIdx), self.m_pChunk->capacity(), self.from(), self.size()};
				} else {
					if (self.m_writeIm)
						self.m_pChunk->update_world_version(compIdx);
					auto* pData = reinterpret_cast<U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
					EntityTermViewSetPointer<U> view{pData, self.size()};
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride(compIdx);
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any_mut(ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;

				if constexpr (mem::is_soa_layout_v<U>) {
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					if (fixedSrc.src != EntityBad) {
						const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
						const auto termId = ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId);
						GAIA_ASSERT(termId != EntityBad);
						if (!self.touch_term(termId))
							return self.template entity_soa_view_set_empty<U>(self.m_writeIm);
						return SoATermViewSet<U>{
								nullptr, 0, nullptr, self.world(), termId, 0, self.size(), self.m_writeIm, fixedSrc.src};
					}

					const auto compIdx = self.m_pCompIndices[termIdx];
					if (compIdx == 0xFF) {
						const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
						GAIA_ASSERT(desc.termId != EntityBad);
						if (!self.touch_term(desc.termId))
							return self.template entity_soa_view_set_empty<U>(self.m_writeIm);
						return self.template entity_soa_view_set<U>(desc.termId, self.m_writeIm);
					}

					GAIA_ASSERT(compIdx < self.m_pChunk->comp_rec_view().size());
					self.touch_comp_idx(compIdx);
					if (self.m_writeIm)
						self.m_pChunk->update_world_version(compIdx);
					return SoATermViewSet<U>{
							self.m_pChunk->comp_ptr_mut(compIdx),
							self.m_pChunk->capacity(),
							nullptr,
							self.world(),
							EntityBad,
							self.from(),
							self.size(),
							self.m_writeIm};
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					const auto termId = fixedSrc.src != EntityBad ? ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId)
																												: desc.termId;
					if (!self.touch_term(termId))
						return EntityTermViewSetSparse<U>{};
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							fixedSrc.src != EntityBad ? nullptr : self.entity_snapshot(),
							pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, termId),
							termId,
							self.size(),
							fixedSrc.src};
				} else {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					if (fixedSrc.src != EntityBad) {
						const auto termId = ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId);
						GAIA_ASSERT(termId != EntityBad);
						if (!self.touch_term(termId))
							return self.template entity_view_set_empty<U>(self.m_writeIm);
						auto* pWorld = const_cast<World*>(self.world());
						auto* pData = self.m_writeIm ? &world_query_entity_arg_by_id<U&>(*pWorld, fixedSrc.src, termId)
																				 : &world_query_entity_arg_by_id_raw<U&>(*pWorld, fixedSrc.src, termId);
						return EntityTermViewSet<U>::single(pData, self.size());
					}

					const auto compIdx = self.m_pCompIndices[termIdx];
					if (desc.usesSparseStorage || compIdx == 0xFF) {
						GAIA_ASSERT(desc.termId != EntityBad);
						if (!self.touch_term(desc.termId))
							return self.template entity_view_set_empty<U>(self.m_writeIm);
						return self.template entity_view_set<U>(desc.termId, self.m_writeIm);
					}
					GAIA_ASSERT(compIdx < self.m_pChunk->comp_rec_view().size());

					self.touch_comp_idx(compIdx);
					if (self.m_writeIm)
						self.m_pChunk->update_world_version(compIdx);

					auto* pData = reinterpret_cast<U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
					auto view = EntityTermViewSet<U>::pointer(pData, self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride(compIdx);
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::sview_any_mut(ChunkIterImpl& self) {
				return view_any_mut_impl<T, false>(self);
			}

			template <typename T>
			auto ChunkIterTypedOps::sview_mut(ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via sview_mut is forbidden");
				if constexpr (mem::is_soa_layout_v<U>) {
					auto view = self.m_pChunk->template sview_mut<T>(self.from(), self.to());
					return SoATermViewSetPointer<U>{(uint8_t*)view.data(), (uint32_t)view.size(), self.from(), self.size()};
				} else {
					const auto chunkView = self.m_pChunk->template sview_mut<T>(self.from(), self.to());
					EntityTermViewSetPointer<U> view{reinterpret_cast<U*>(chunkView.data()), self.size()};
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = (uint16_t)chunkView.stride();
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::sview_mut(ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via sview_mut is forbidden");
				const auto compIdx = self.m_pCompIndices[termIdx];
				GAIA_ASSERT(compIdx != 0xFF);

				if constexpr (mem::is_soa_layout_v<U>)
					return SoATermViewSetPointer<U>{
							self.m_pChunk->comp_ptr_mut(compIdx), self.m_pChunk->capacity(), self.from(), self.size()};
				else {
					auto* pData = reinterpret_cast<U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
					EntityTermViewSetPointer<U> view{pData, self.size()};
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride(compIdx);
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::sview_any_mut(ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;

				if constexpr (mem::is_soa_layout_v<U>) {
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					if (fixedSrc.src != EntityBad) {
						const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
						const auto termId = ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId);
						GAIA_ASSERT(termId != EntityBad);
						return SoATermViewSet<U>{nullptr, 0, nullptr, self.world(), termId, 0, self.size(), false, fixedSrc.src};
					}

					const auto compIdx = self.m_pCompIndices[termIdx];
					if (compIdx == 0xFF) {
						const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
						GAIA_ASSERT(desc.termId != EntityBad);
						return self.template entity_soa_view_set<U>(desc.termId, false);
					}

					GAIA_ASSERT(compIdx < self.m_pChunk->ids_view().size());
					return SoATermViewSet<U>{
							self.m_pChunk->comp_ptr_mut(compIdx),
							self.m_pChunk->capacity(),
							nullptr,
							self.world(),
							EntityBad,
							self.from(),
							self.size(),
							false};
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					const auto termId = fixedSrc.src != EntityBad ? ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId)
																												: desc.termId;
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							fixedSrc.src != EntityBad ? nullptr : self.entity_snapshot(),
							pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, termId),
							termId,
							self.size(),
							fixedSrc.src};
				} else {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					const auto fixedSrc = self.resolve_fixed_term_src_at(termIdx);
					if (fixedSrc.src != EntityBad) {
						const auto termId = ChunkIterImpl::resolve_fixed_term_id(fixedSrc, desc.termId);
						GAIA_ASSERT(termId != EntityBad);
						auto* pWorld = const_cast<World*>(self.world());
						auto* pData = &world_query_entity_arg_by_id_raw<U&>(*pWorld, fixedSrc.src, termId);
						return EntityTermViewSet<U>::single(pData, self.size());
					}

					const auto compIdx = self.m_pCompIndices[termIdx];
					if (desc.usesSparseStorage || compIdx == 0xFF) {
						GAIA_ASSERT(desc.termId != EntityBad);
						return self.template entity_view_set<U>(desc.termId, false);
					}
					GAIA_ASSERT(compIdx < self.m_pChunk->ids_view().size());

					auto* pData = reinterpret_cast<U*>(self.m_pChunk->comp_ptr_mut(compIdx, self.from()));
					auto view = EntityTermViewSet<U>::pointer(pData, self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = self.m_pChunk->comp_stride(compIdx);
					return view;
				}
			}

		} // namespace detail
		//! \endcond

	} // namespace ecs
} // namespace gaia
