#include "Simulation/PhysicsWorld.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <stdexcept>

namespace Strata
{
	namespace rp = reactphysics3d;

	namespace
	{
		rp::Vector3 ToPhysics(const glm::vec3& vector)
		{
			return { vector.x, vector.y, vector.z };
		}

		glm::vec3 FromPhysics(const rp::Vector3& vector)
		{
			return { vector.x, vector.y, vector.z };
		}

		rp::Transform ToPhysics(const TransformComponent& transform)
		{
			glm::quat q(glm::radians(transform.Rotation));
			return { ToPhysics(transform.Position), rp::Quaternion(q.x, q.y, q.z, q.w) };
		}

		bool RequiresRebuild(const RigidBodyComponent& a, const RigidBodyComponent& b)
		{
			return a.Dynamic != b.Dynamic || a.Sphere != b.Sphere || a.Mass != b.Mass
				|| a.Friction != b.Friction || a.Restitution != b.Restitution || a.Trigger != b.Trigger
				|| a.LockRotation != b.LockRotation || a.Gravity != b.Gravity;
		}

		EntityID BodyID(const rp::Body* body)
		{
			// Stable storage belongs to m_Bodies, independent of Lua entity deletion.
			return *static_cast<const EntityID*>(body->getUserData());
		}

		struct ClosestHit final : rp::RaycastCallback
		{
			const Scene& World;
			EntityID Ignore;
			bool IncludeTriggers;
			std::optional<RayHit> Result;

			ClosestHit(const Scene& scene, EntityID ignore, bool includeTriggers)
				: World(scene), Ignore(ignore), IncludeTriggers(includeTriggers) {}

			rp::decimal notifyRaycastHit(const rp::RaycastInfo& hit) override
			{
				EntityID id = BodyID(hit.body);
				const auto* entity = World.Find(id);
				if (id == Ignore || !entity || !entity->RigidBody || (!IncludeTriggers && hit.collider->getIsTrigger()))
					return -1;
				if (!Result || hit.hitFraction < Result->Fraction ||
					(hit.hitFraction == Result->Fraction && id < Result->ID))
					Result = RayHit{ id, FromPhysics(hit.worldPoint), FromPhysics(hit.worldNormal), hit.hitFraction };
				return Result->Fraction;
			}
		};
	}

	PhysicsWorld::PhysicsWorld()
	{
		m_World->setEventListener(this);
	}

	std::optional<RayHit> PhysicsWorld::Raycast(const Scene& scene, glm::vec3 start, glm::vec3 end,
		EntityID ignore, bool includeTriggers) const
	{
		float distance = glm::distance(start, end);
		if (!std::isfinite(distance) || distance < 1e-5f)
			throw std::runtime_error("Ray endpoints must be distinct and finite");
		ClosestHit hit(scene, ignore, includeTriggers);
		m_World->raycast(rp::Ray(ToPhysics(start), ToPhysics(end)), &hit);
		return hit.Result;
	}

	// Contact and trigger notifications arrive during the solver. Store IDs only.
	// Lua polls them on the next tick, when it may safely mutate the scene again.
	void PhysicsWorld::onContact(const rp::CollisionCallback::CallbackData& data)
	{
		for (uint32_t i = 0; i < data.getNbContactPairs(); ++i)
		{
			auto pair = data.getContactPair(i);
			bool touching = pair.getEventType() != rp::CollisionCallback::ContactPair::EventType::ContactExit;
			SetContact(BodyID(pair.getBody1()), BodyID(pair.getBody2()), touching);
		}
	}

	void PhysicsWorld::onTrigger(const rp::OverlapCallback::CallbackData& data)
	{
		for (uint32_t i = 0; i < data.getNbOverlappingPairs(); ++i)
		{
			auto pair = data.getOverlappingPair(i);
			bool touching = pair.getEventType() != rp::OverlapCallback::OverlapPair::EventType::OverlapExit;
			SetContact(BodyID(pair.getBody1()), BodyID(pair.getBody2()), touching);
		}
	}

	void PhysicsWorld::SetContact(EntityID a, EntityID b, bool touching)
	{
		// Track both directions for sorted per-body queries. Collapse exit and
		// re-entry within one solver step when a collider is rebuilt in place.
		if (touching)
		{
			if (!m_Contacts.emplace(a, b).second)
				return;
			m_Contacts.emplace(b, a);
			if (!m_Exited.erase(std::minmax(a, b)))
				m_Entered.insert(std::minmax(a, b));
		}
		else if (m_Contacts.erase({ a, b }))
		{
			m_Contacts.erase({ b, a });
			if (!m_Entered.erase(std::minmax(a, b)))
				m_Exited.insert(std::minmax(a, b));
		}
	}

	bool PhysicsWorld::Entered(EntityID a, EntityID b) const
	{
		return m_Entered.contains(std::minmax(a, b));
	}

	bool PhysicsWorld::Exited(EntityID a, EntityID b) const
	{
		return m_Exited.contains(std::minmax(a, b));
	}

	std::vector<EntityID> PhysicsWorld::Contacts(const Scene& scene, EntityID id) const
	{
		std::vector<EntityID> ids;
		for (auto it = m_Contacts.lower_bound({ id, 0 }); it != m_Contacts.end() && it->first == id; ++it)
		{
			const auto* entity = scene.Find(it->second);
			if (entity && entity->RigidBody)
				ids.push_back(it->second);
		}
		return ids;
	}

	PhysicsWorld::Body PhysicsWorld::Create(const Entity& entity)
	{
		ValidateEntity(entity);
		const auto& properties = *entity.RigidBody;
		glm::vec3 half = entity.Transform.Scale * 0.5f;
		float radius = std::max({ half.x, half.y, half.z });
		if (std::min({ half.x, half.y, half.z }) < 0.00005f || radius > 5.0e5f)
			throw std::runtime_error("Collider dimensions out of range on " + entity.Name);

		rp::CollisionShape* shape;
		if (properties.Sphere)
			shape = m_Common.createSphereShape(radius);
		else
			shape = m_Common.createBoxShape(ToPhysics(half));

		auto* body = m_World->createRigidBody(ToPhysics(entity.Transform));
		auto* collider = body->addCollider(shape, rp::Transform::identity());
		collider->setIsTrigger(properties.Trigger);
		auto& material = collider->getMaterial();
		material.setFrictionCoefficient(properties.Friction);
		material.setBounciness(properties.Restitution);
		if (properties.Dynamic)
		{
			// Density gives the requested mass and the matching inertia tensor.
			material.setMassDensity(properties.Mass / shape->getVolume());
			body->updateMassPropertiesFromColliders();
			body->enableGravity(properties.Gravity);
			if (properties.LockRotation)
				body->setAngularLockAxisFactor({ 0, 0, 0 });
			body->setLinearVelocity(ToPhysics(properties.Velocity));
			body->setAngularVelocity(ToPhysics(properties.AngularVelocity));
		}
		else
			body->setType(rp::BodyType::STATIC);

		return { entity.ID, body, shape, properties, entity.Transform };
	}

	void PhysicsWorld::Remove(const Body& body)
	{
		// Removing a contact also erases its reverse entry, which can be the
		// next iterator after this body's final contact. Re-query after erasure.
		for (;;)
		{
			auto it = m_Contacts.lower_bound({ body.ID, 0 });
			if (it == m_Contacts.end() || it->first != body.ID)
				break;
			SetContact(body.ID, it->second, false);
		}
		m_World->destroyRigidBody(body.Handle);
		if (body.Properties.Sphere)
			m_Common.destroySphereShape(static_cast<rp::SphereShape*>(body.Shape));
		else
			m_Common.destroyBoxShape(static_cast<rp::BoxShape*>(body.Shape));
	}

	bool PhysicsWorld::Overlaps(EntityID a, EntityID b) const
	{
		if (a == b || !m_Bodies.contains(a) || !m_Bodies.contains(b))
			return false;
		return m_World->testOverlap(m_Bodies.at(a).Handle, m_Bodies.at(b).Handle);
	}

	void PhysicsWorld::SyncBodies(Scene& scene)
	{
		std::erase_if(m_Bodies, [&](const auto& pair)
		{
			const auto& [id, body] = pair;
			auto* entity = scene.Find(id);
			if (entity && entity->RigidBody && body.Transform.Scale == entity->Transform.Scale
				&& !RequiresRebuild(body.Properties, *entity->RigidBody))
				return false;

			Remove(body);
			return true;
		});

		for (auto& [id, entity] : scene.Entities)
		{
			if (!entity.RigidBody)
				continue;
			auto it = m_Bodies.find(id);
			if (it == m_Bodies.end())
			{
				auto& body = m_Bodies.emplace(id, Create(entity)).first->second;
				body.Handle->setUserData(&body.ID);
				continue;
			}

			// Avoid touching transforms that the solver wrote. Setting them every
			// tick would wake sleeping bodies and discard orientation precision.
			auto& body = it->second;
			if (entity.Transform.Position != body.Transform.Position || entity.Transform.Rotation != body.Transform.Rotation)
			{
				ValidateEntity(entity);
				body.Handle->setTransform(ToPhysics(entity.Transform));
				body.Transform = entity.Transform;
			}
			if (entity.RigidBody->Velocity != body.Properties.Velocity ||
				entity.RigidBody->AngularVelocity != body.Properties.AngularVelocity)
			{
				ValidateEntity(entity);
				body.Handle->setLinearVelocity(ToPhysics(entity.RigidBody->Velocity));
				body.Handle->setAngularVelocity(ToPhysics(entity.RigidBody->AngularVelocity));
				body.Properties = *entity.RigidBody;
			}
		}
	}

	void PhysicsWorld::Step(Scene& scene, float timestep)
	{
		m_Entered.clear();
		m_Exited.clear();
		SyncBodies(scene);
		m_World->update(timestep);
		for (auto& [id, body] : m_Bodies)
		{
			if (!body.Properties.Dynamic)
				continue;
			auto& entity = scene.Entities.at(id);
			const auto& transform = body.Handle->getTransform();
			auto q = transform.getOrientation();
			entity.Transform.Position = FromPhysics(transform.getPosition());
			entity.Transform.Rotation = glm::degrees(glm::eulerAngles(glm::quat(q.w, q.x, q.y, q.z)));
			entity.RigidBody->Velocity = FromPhysics(body.Handle->getLinearVelocity());
			entity.RigidBody->AngularVelocity = FromPhysics(body.Handle->getAngularVelocity());
			body.Transform = entity.Transform;
			body.Properties = *entity.RigidBody;
		}
	}
}
