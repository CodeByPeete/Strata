#pragma once

#include "Scene/Scene.h"
#include <reactphysics3d/reactphysics3d.h>

namespace Strata
{
	class PhysicsWorld
	{
	public:
		void Step(Scene& scene, float timestep);
		bool Overlaps(EntityID a, EntityID b) const;

	private:
		struct Body
		{
			reactphysics3d::RigidBody* Handle;
			reactphysics3d::CollisionShape* Shape;
			RigidBodyComponent Properties;
			TransformComponent Transform;
		};

		Body Create(const Entity& entity);
		void Remove(const Body& body);

		reactphysics3d::PhysicsCommon m_Common;
		reactphysics3d::PhysicsWorld* m_World = m_Common.createPhysicsWorld();
		std::map<EntityID, Body> m_Bodies;
	};
}
