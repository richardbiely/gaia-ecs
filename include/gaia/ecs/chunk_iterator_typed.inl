#pragma once

namespace gaia {
	namespace ecs {
		//! \cond INTERNAL
		namespace detail {
			template <typename T>
			IterTermDesc ChunkIterTypedOps::term_desc(const ChunkIterImpl& self) {
				using Arg = std::remove_cv_t<std::remove_reference_t<T>>;
				IterTermDesc desc;
				if constexpr (std::is_same_v<Arg, Entity>) {
					desc.termId = EntityBad;
					desc.isEntity = true;
				} else {
					desc.termId = world_query_arg_id<Arg>(*const_cast<World*>(self.world()));
					desc.isEntity = false;
					desc.usesSparseStorage = uses_ct_sparse_storage_v<Arg>;
					desc.storageKnown = true;
				}
				return desc;
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any(const ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				if constexpr (std::is_same_v<U, Entity> || mem::is_soa_layout_v<U>)
					return self.m_pChunk->template view<T>(self.from(), self.to());
				else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewGetSparse<U>{
							self.m_pChunk->entity_view().data() + self.from(), pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, desc.termId), desc.termId, self.size()};
				} else {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					const auto id = desc.usesSparseStorage ? desc.termId : EntityBad;

					if (id != EntityBad)
						return EntityTermViewGet<U>::entity(
								self.m_pChunk->entity_view().data() + self.from(), const_cast<World*>(self.world()), id, self.size());

					const auto chunkView = self.m_pChunk->template view<T>(self.from(), self.to());
					auto view = EntityTermViewGet<U>::pointer(reinterpret_cast<const U*>(chunkView.data()), self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = (uint16_t)chunkView.stride();
					return view;
				}
			}

			template <typename T>
			auto ChunkIterTypedOps::view_any(ChunkIterImpl& self, uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(termIdx, ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;

				if constexpr (mem::is_soa_layout_v<U>) {
					const auto compIdx = self.m_pCompIndices[termIdx];
					if (compIdx == 0xFF) {
						const auto* pEntities = self.m_pChunk->entity_view().data() + self.from();
						const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
						GAIA_ASSERT(desc.termId != EntityBad);
						return SoATermViewGet<U>{nullptr,			0, pEntities,	 const_cast<World*>(self.world()),
																		 desc.termId, 0, self.size()};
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
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewGetSparse<U>{
							self.m_pChunk->entity_view().data() + self.from(), pWorld,
							world_typed_sparse_store_ptr<U>(*pWorld, desc.termId), desc.termId, self.size()};
				} else {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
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
			auto ChunkIterTypedOps::view(const ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				if constexpr (std::is_same_v<U, Entity>)
					return self.m_pChunk->template view<T>(self.from(), self.to());
				else if constexpr (mem::is_soa_layout_v<U>) {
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

			template <typename T>
			auto ChunkIterTypedOps::view_any_mut(ChunkIterImpl& self) {
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via view_mut is forbidden");
				if constexpr (mem::is_soa_layout_v<U>) {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					const bool tracked = self.touch_term_desc(desc);
					GAIA_ASSERT(tracked);
					(void)tracked;
					if (self.m_writeIm)
						return self.m_pChunk->template view_mut<T>(self.from(), self.to());
					return self.m_pChunk->template sview_mut<T>(self.from(), self.to());
				} else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					if (!self.touch_term(desc.termId))
						return EntityTermViewSetSparse<U>{};
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							self.entity_snapshot(), pWorld, world_typed_sparse_store_ptr<U>(*pWorld, desc.termId), desc.termId,
							self.size()};
				} else {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					const auto id = desc.usesSparseStorage ? desc.termId : EntityBad;

					if (id != EntityBad) {
						if (!self.touch_term(id))
							return self.template entity_view_set_empty<U>(self.m_writeIm);
						return self.template entity_view_set<U>(id, self.m_writeIm);
					}

					if (!self.touch_term_desc(desc))
						return self.template entity_view_set_empty<U>(self.m_writeIm);
					const auto chunkView = self.m_writeIm ? self.m_pChunk->template view_mut<T>(self.from(), self.to())
																								: self.m_pChunk->template sview_mut<T>(self.from(), self.to());
					auto view = EntityTermViewSet<U>::pointer(reinterpret_cast<U*>(chunkView.data()), self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = (uint16_t)chunkView.stride();
					return view;
				}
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
					if (!self.touch_term(desc.termId))
						return EntityTermViewSetSparse<U>{};
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							self.entity_snapshot(), pWorld, world_typed_sparse_store_ptr<U>(*pWorld, desc.termId), desc.termId,
							self.size()};
				} else {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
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
#if GAIA_ASSERT_ENABLED
				self.assert_term_access(ChunkIterTypedOps::template term_desc<T>(self).termId);
#endif
				using U = typename actual_type_t<T>::Type;
				static_assert(!std::is_same_v<U, Entity>, "Modifying chunk entities via sview_mut is forbidden");
				if constexpr (mem::is_soa_layout_v<U>)
					return self.m_pChunk->template sview_mut<T>(self.from(), self.to());
				else if constexpr (uses_ct_sparse_storage_v<T>) {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							self.entity_snapshot(), pWorld, world_typed_sparse_store_ptr<U>(*pWorld, desc.termId), desc.termId,
							self.size()};
				} else {
					const auto desc = ChunkIterTypedOps::template term_desc<T>(self);
					const auto id = desc.usesSparseStorage ? desc.termId : EntityBad;

					if (id != EntityBad)
						return self.template entity_view_set<U>(id, false);

					const auto chunkView = self.m_pChunk->template sview_mut<T>(self.from(), self.to());
					auto view = EntityTermViewSet<U>::pointer(reinterpret_cast<U*>(chunkView.data()), self.size());
					if constexpr (mem::is_strided_aos_v<U>)
						view.stride = (uint16_t)chunkView.stride();
					return view;
				}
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
					auto* pWorld = const_cast<World*>(self.world());
					return EntityTermViewSetSparse<U>{
							self.entity_snapshot(), pWorld, world_typed_sparse_store_ptr<U>(*pWorld, desc.termId), desc.termId,
							self.size()};
				} else {
					const auto desc = self.resolved_term_desc(termIdx, ChunkIterTypedOps::template term_desc<T>(self));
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
