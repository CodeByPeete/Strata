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
				|| a.Friction != b.Friction || a.Restitution != b.Restitution;
		}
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
		auto& material = collider->getMaterial();
		material.setFrictionCoefficient(properties.Friction);
		material.setBounciness(properties.Restitution);
		if (properties.Dynamic)
		{
			// Density gives the requested mass and the matching inertia tensor.
			material.setMassDensity(properties.Mass / shape->getVolume());
			body->updateMassPropertiesFromColliders();
			body->setLinearVelocity(ToPhysics(properties.Velocity));
		}
		else
			body->setType(rp::BodyType::STATIC);

		return { body, shape, properties, entity.Transform };
	}

	void PhysicsWorld::Remove(const Body& body)
	{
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

	void PhysicsWorld::Step(Scene& scene, float timestep)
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
				m_Bodies.emplace(id, Create(entity));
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
			if (entity.RigidBody->Velocity != body.Properties.Velocity)
			{
				ValidateEntity(entity);
				body.Handle->setLinearVelocity(ToPhysics(entity.RigidBody->Velocity));
				body.Properties.Velocity = entity.RigidBody->Velocity;
			}
		}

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
			body.Transform = entity.Transform;
			body.Properties.Velocity = entity.RigidBody->Velocity;
		}
	}
}
