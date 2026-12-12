#pragma once

#include "Scene/Scene.h"
#include <reactphysics3d/reactphysics3d.h>
#include <set>
#include <vector>

namespace Strata
{
	struct RayHit
	{
		EntityID ID;
		glm::vec3 Point;
		glm::vec3 Normal;
		float Fraction;
	};

	class PhysicsWorld final : private reactphysics3d::EventListener
	{
	public:
		PhysicsWorld();
		void Step(Scene& scene, float timestep);
		bool Overlaps(EntityID a, EntityID b) const;
		bool Entered(EntityID a, EntityID b) const;
		bool Exited(EntityID a, EntityID b) const;
		std::vector<EntityID> Contacts(const Scene& scene, EntityID id) const;
		std::optional<RayHit> Raycast(const Scene& scene, glm::vec3 start, glm::vec3 end,
			EntityID ignore, bool includeTriggers) const;

	private:
		struct Body
		{
			EntityID ID;
			reactphysics3d::RigidBody* Handle;
			reactphysics3d::CollisionShape* Shape;
			RigidBodyComponent Properties;
			TransformComponent Transform;
		};

		Body Create(const Entity& entity);
		void Remove(const Body& body);
		void SyncBodies(Scene& scene);
		void SetContact(EntityID a, EntityID b, bool touching);
		void onContact(const reactphysics3d::CollisionCallback::CallbackData& data) override;
		void onTrigger(const reactphysics3d::OverlapCallback::CallbackData& data) override;

		using ContactSet = std::set<std::pair<EntityID, EntityID>>;
		ContactSet m_Contacts, m_Entered, m_Exited;
		std::map<EntityID, Body> m_Bodies;
		reactphysics3d::PhysicsCommon m_Common;
		reactphysics3d::PhysicsWorld* m_World = m_Common.createPhysicsWorld();
	};
}
