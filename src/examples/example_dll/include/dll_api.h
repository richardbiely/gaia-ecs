#pragma once
#include <gaia.h>

#ifdef BUILDING_DLL
	#define ENGINE_API GAIA_EXPORT
#else
	#define ENGINE_API GAIA_IMPORT
#endif

class WorldTest {
public:
	//! Construct and destroy the World in the same module that owns its allocators.
	ENGINE_API WorldTest();
	ENGINE_API virtual ~WorldTest();

	ENGINE_API void cleanup();

private:
	gaia::ecs::World m_world;
};
