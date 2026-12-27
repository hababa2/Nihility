#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"
#include "Core/DataReader.hpp"
#include "Core/DataWriter.hpp"

struct EntityRemapper;

template<typename T>
constexpr U64 GetComponentHash()
{
#if defined(_MSC_VER)
	return Hashing::FNV1a64CStr(__FUNCSIG__);
#else
	return Hashing::FNV1a64CStr(__PRETTY_FUNCTION__);
#endif
}

template<typename T>
concept HasRemapEntities = requires(T& component, const EntityRemapper& remapper)
{
	{ component.RemapEntities(remapper) } -> std::same_as<void>;
};

struct ISparseSet
{
public:
	virtual ~ISparseSet() = default;
	virtual void Remove(U32 entity) = 0;
	virtual bool Has(U32 entity) const = 0;

	virtual void Serialize(U32 entity, DataWriter& writer) = 0;
	virtual void Deserialize(U32 entity, DataReader& reader) = 0;
	virtual U64 GetTypeHash() const = 0;

	virtual void RemapEntities(U32 entityId, const EntityRemapper& remapper) = 0;
};

template<typename T>
struct SparseSet : public ISparseSet
{
public:
	template<typename... Args>
	T& Add(U32 entity, Args&&... args)
	{
		if (entity >= sparseIndices.Size())
		{
			sparseIndices.Resize(entity + 1, U32_MAX);
		}
		else if (Has(entity))
		{
			T& existing = Get(entity);
			existing = T(Forward<Args>(args)...);
			return existing;
		}

		sparseIndices[entity] = (U32)denseData.Size();
		denseEntities.Push(entity);
		denseData.Emplace(Forward<Args>(args)...);

		return denseData.Back();
	}

	T& Get(U32 entity)
	{
		return denseData[sparseIndices[entity]];
	}

	bool Has(U32 entity) const final
	{
		return entity < sparseIndices.Size() && sparseIndices[entity] != U32_MAX;
	}

	std::span<T> GetDenseData() { return std::span<T>(denseData.Data(), denseData.Size()); }
	std::span<const U32> GetDenseEntities() const { return std::span<const U32>(denseEntities.Data(), denseEntities.Size()); }

	void Remove(U32 entity) final
	{
		if (!Has(entity) || denseData.Empty()) { return; }

		U32 denseIndex = sparseIndices[entity];
		U32 lastDenseIndex = (U32)denseData.Size() - 1;

		if (denseIndex != lastDenseIndex)
		{
			denseData[denseIndex] = Move(denseData[lastDenseIndex]);

			U32 lastEntity = denseEntities[lastDenseIndex];
			denseEntities[denseIndex] = lastEntity;
			sparseIndices[lastEntity] = denseIndex;
		}

		denseData.Pop();
		denseEntities.Pop();

		sparseIndices[entity] = U32_MAX;
	}

	void Serialize(U32 entity, DataWriter& writer) override
	{
		T& t = Get(entity);
		t.Serialize(writer);
	}

	void Deserialize(U32 entity, DataReader& reader) override
	{
		T t{};
		t.Deserialize(reader);
		Add(entity, t);
	}

	U64 GetTypeHash() const override
	{
		return GetComponentHash<T>();
	}

	void RemapEntities(U32 entityId, const EntityRemapper& remapper) override
	{
		if constexpr (HasRemapEntities<T>)
		{
			Get(entityId).RemapEntities(remapper);
		}
	}

private:
	Vector<T> denseData;
	Vector<U32> denseEntities;
	Vector<U32> sparseIndices;
};