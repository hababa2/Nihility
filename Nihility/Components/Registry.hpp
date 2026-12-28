#pragma once

#include "Defines.hpp"
#include "Components.hpp"
#include "Reflection.hpp"

#include "Containers/SparseSet.hpp"

#include <tuple>

struct NH_API Entity
{
public:
	Entity() = default;

	template<class Component, typename... Args>
	Component& AddComponent(Args&&... args);

	template<class Component>
	Component& GetComponent();

	template<class Component>
	void RemoveComponent();

	template<class Component>
	bool HasComponent();

	Transform2D& Transform();
	Transform2D WorldTransform() const;

	bool SetParent(Entity parent, bool keepWorldTransform = true);
	void RemoveParent(bool keepWorldTransform = true);
	Entity Parent() const;
	const Vector<U32>& Children() const;

	U32 Id() const { return id; }
	bool Valid() const { return id != U32_MAX; }

private:
	Entity(U32 id) : id(id) {}

	U32 id = U32_MAX;

	friend class Registry;
	friend struct EntityRemapper;
};

struct NH_API EntityRemapper
{
	const Hashmap<U32, U32>& idMap;

	U32 Remap(U32 oldId) const;
	Entity Remap(Entity oldEntity) const;
};

template<typename Lead, typename... Others>
class ComponentView
{
private:
	SparseSet<Lead>& leadSet;
	std::tuple<SparseSet<Others>&...> otherSets;

public:
	ComponentView(SparseSet<Lead>& lead, SparseSet<Others>&... others)
		: leadSet(lead), otherSets(others...)
	{}

	U32 Size() const
	{
		return (U32)leadSet.GetDenseEntities().size();
	}

	U32 GetEntity(U32 denseIndex) const
	{
		return leadSet.GetDenseEntities()[denseIndex];
	}

	bool Matches(U32 id) const
	{
		if constexpr (sizeof...(Others) == 0)
		{
			return true;
		}
		else
		{
			return std::apply([id](auto&... sets) {
				return (sets.Has(id) && ...);
			}, otherSets);
		}
	}

	std::tuple<Lead&, Others&...> Get(U32 id)
	{
		return std::apply([id, this](auto&... sets) {
			return std::forward_as_tuple(leadSet.Get(id), sets.Get(id)...);
		}, otherSets);
	}
};

using ComponentUpdateFn = void(*)();

struct ComponentNode
{
	String name;
	ComponentUpdateFn updateFunc;
	Vector<String> dependencies;
	bool isProjectScoped = false;
	bool allowParallel = false;
};

struct ComponentWaveEntry
{
	String name;
	ComponentUpdateFn updateFunc = nullptr;
	bool allowParallel = false;
};

struct ComponentExecutionWave
{
	Vector<ComponentWaveEntry> mainThread;
	Vector<ComponentWaveEntry> parallel;
};

class NH_API Registry
{
public:
	static Entity CreateEntity(const Transform2D& transform);
	static Entity CreateEntity(Vector2 position = { 0.0f, 0.0f }, Vector2 scale = { 1.0f, 1.0f }, F32 rotation = { 0.0f });

	static void DestroyEntity(Entity& entity);
	static Entity GetEntity(U32 id);

	static Transform2D& GetTransform(U32 id);
	static Transform2D GetWorldTransform(U32 id);
	static void SetWorldPosition(U32 id, const Vector2& worldPos);
	static void SetWorldRotation(U32 id, F32 worldRot);
	static Transform2D GetInterpolatedTransform(U32 id);
	static void SnapshotPreviousTransforms();
	static void SyncPreviousTransform(U32 id);

	// Entity Hierarchy (world entities)
	static bool SetParent(U32 childId, U32 parentId, bool keepWorldTransform = true);
	static void RemoveParent(U32 childId, bool keepWorldTransform = true);
	static bool ReorderEntity(U32 entityId, U32 newParentId, I32 insertIndex = -1, bool keepWorldTransform = true);
	static I32 GetSortOrder(U32 entityId);
	static void SetSortOrder(U32 entityId, I32 order);
	static U32 GetParent(U32 entityId);
	static const Vector<U32>& GetChildren(U32 entityId);
	static bool IsDescendantOf(U32 entityId, U32 potentialAncestorId);
	static U32 GetHierarchyDepth(U32 entityId);

	template<class Component, typename... Args>
	static Component& AddComponent(U32 id, Args&&... args);

	template<typename Component>
	static Component& GetComponent(U32 id);

	template<typename Component>
	static bool HasComponent(U32 id);

	template<typename Component>
	static void RemoveComponent(U32 id);

	template<typename Component>
	static SparseSet<Component>& GetSet();

	template<typename Lead, typename... Others>
	static ComponentView<Lead, Others...> View();

	template<typename T>
	static void RegisterComponent();

	template<typename T>
	static ComponentReflector<T> ReflectComponent(StringView name, StringView displayName = {}, StringView category = "Custom");

	static void RegisterComponentUpdate(const String& name, ComponentUpdateFn func, const Vector<String>& dependencies = {}, bool allowParallel = false);
	static void RegisterFixedComponentUpdate(const String& name, ComponentUpdateFn func, const Vector<String>& dependencies = {}, bool allowParallel = false);

	static Vector<U32> GetGameEntities();
	static void ClearGameEntities();

	static bool IsAlive(U32 id);

	static bool SaveState(StringView virtualPath);
	static Vector<Entity> LoadState(StringView virtualPath);
	static void SaveStateToMemory(Vector<U8>& outBytes);
	static Vector<Entity> LoadStateFromMemory(const void* data, U64 size, Hashmap<U32, U32>* outIdRemap = nullptr);

private:
	static bool Initialize();
	static void Shutdown();
	static void Update();
	static void FixedUpdate();

	static bool CompileComponentGraph();

	static Entity CreateEntityWithId(const Transform2D& transform, U32 id);
	static void* InternalGetOrCreateSet(U64 typeHash, void* (*Allocator)());

	static void LockEngineComponents();
	static void UnloadProjectComponents();

	static bool engineLocked;
	static Vector<U64> projectComponentHashes;

	static Vector<Transform2D> transforms;
	static Vector<Transform2D> previousTransforms;
	static Vector<U32> activeEntities;
	static Vector<U32> freeEntities;
	static Vector<U8> aliveFlags;

	static Vector<ISparseSet*> componentPools;
	static Hashmap<U64, void*> componentSetMap;

	static Vector<ComponentNode> registeredComponentUpdates;
	static Vector<ComponentExecutionWave> executionWaves;
	static Vector<ComponentNode> registeredFixedUpdates;
	static Vector<ComponentExecutionWave> fixedExecutionWaves;

	friend struct Entity;
	friend class Nihility;
	friend class ProjectManager;

	STATIC_CLASS(Registry);
};

template<class Component, typename... Args>
inline Component& Entity::AddComponent(Args&&... args)
{
	return Registry::AddComponent<Component>(id, Forward<Args>(args)...);
}

template<class Component>
inline Component& Entity::GetComponent()
{
	return Registry::GetComponent<Component>(id);
}

template<class Component>
inline void Entity::RemoveComponent()
{
	Registry::RemoveComponent<Component>(id);
}

template<class Component>
inline bool Entity::HasComponent()
{
	return Registry::HasComponent<Component>(id);
}

template<class Component, typename... Args>
inline Component& Registry::AddComponent(U32 id, Args&&... args)
{
	Component& comp = GetSet<Component>().Add(id, Forward<Args>(args)...);
	ComponentReflection::EnsureRequirements(id, GetComponentHash<Component>());
	return comp;
}

template<typename Component>
inline Component& Registry::GetComponent(U32 id)
{
	return GetSet<Component>().Get(id);
}

template<typename Component>
inline bool Registry::HasComponent(U32 id)
{
	return GetSet<Component>().Has(id);
}

template<typename Component>
inline void Registry::RemoveComponent(U32 id)
{
	if (!ComponentReflection::CanRemove(id, GetComponentHash<Component>()))
	{
		return;
	}
	GetSet<Component>().Remove(id);
}

template<typename Component>
inline SparseSet<Component>& Registry::GetSet()
{
	constexpr U64 hash = GetComponentHash<Component>();

	auto Allocator = +[]() -> void* {
		return new SparseSet<Component>();
	};

	void* setPtr = InternalGetOrCreateSet(hash, Allocator);

	return *static_cast<SparseSet<Component>*>(setPtr);
}

template<typename Lead, typename... Others>
inline ComponentView<Lead, Others...> Registry::View()
{
	return ComponentView<Lead, Others...>(GetSet<Lead>(), GetSet<Others>()...);
}

template<typename T>
inline void Registry::RegisterComponent()
{
	GetSet<T>();
}

template<typename T>
inline ComponentReflector<T> Registry::ReflectComponent(StringView name, StringView displayName, StringView category)
{
	RegisterComponent<T>();

	ComponentMeta meta{};
	meta.typeHash = GetComponentHash<T>();
	meta.name = String(name);
	meta.displayName = displayName.Empty() ? String(name) : String(displayName);
	meta.category = String(category);
	meta.isProjectScoped = engineLocked;

	meta.has = [](U32 id) -> bool { return Registry::HasComponent<T>(id); };
	meta.addDefault = [](U32 id) { Registry::AddComponent<T>(id); };
	meta.remove = [](U32 id) { Registry::RemoveComponent<T>(id); };
	meta.getRaw = [](U32 id) -> void* { return Registry::HasComponent<T>(id) ? static_cast<void*>(&Registry::GetComponent<T>(id)) : nullptr; };
	meta.serializeEntity = [](U32 id, DataWriter& w) { Registry::GetComponent<T>(id).Serialize(w); };
	meta.deserializeEntity = [](U32 id, DataReader& r) { T val{}; val.Deserialize(r); Registry::AddComponent<T>(id, Move(val)); };

	meta.createDefault = []() -> void* { return new T{}; };
	meta.destroyInstance = [](void* ptr) { delete static_cast<T*>(ptr); };
	meta.serializeInstance = [](const void* ptr, DataWriter& w) { static_cast<const T*>(ptr)->Serialize(w); };
	meta.deserializeInstance = [](void* ptr, DataReader& r) { static_cast<T*>(ptr)->Deserialize(r); };

	ComponentMeta* stored = ComponentReflection::RegisterMeta(Move(meta));
	return ComponentReflector<T>(stored);
}