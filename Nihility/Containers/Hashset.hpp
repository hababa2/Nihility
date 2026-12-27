#pragma once

#include "Defines.hpp"
#include "Platform/Memory.hpp"
#include "Containers/Hash.hpp"

#include <initializer_list>
#include <new>

template <class Key, class HasherType = Hashing::DefaultHasher>
struct Hashset
{
	using KeyType = Key;
	using ValueType = Key;

private:
	static constexpr U64 MinCapacity = 8;

	struct Cell
	{
		U64 hash = 0;
		alignas(Key) U8 storage[sizeof(Key)];

		NH_NODISCARD bool Occupied() const noexcept { return hash != 0; }
		NH_NODISCARD Key* KeyPtr() noexcept { return std::launder(reinterpret_cast<Key*>(storage)); }
		NH_NODISCARD const Key* KeyPtr() const noexcept { return std::launder(reinterpret_cast<const Key*>(storage)); }
	};

public:
	struct ConstIterator
	{
		constexpr ConstIterator() noexcept = default;
		constexpr ConstIterator(const Cell* current, const Cell* end) noexcept : cell(current), endCell(end)
		{
			AdvanceToOccupied();
		}

		NH_NODISCARD constexpr bool Valid() const noexcept { return cell != endCell && cell->Occupied(); }
		NH_NODISCARD constexpr explicit operator bool() const noexcept { return Valid(); }

		NH_NODISCARD const Key& operator*() const noexcept { return *cell->KeyPtr(); }
		NH_NODISCARD const Key* operator->() const noexcept { return cell->KeyPtr(); }

		ConstIterator& operator++() noexcept
		{
			if (cell != endCell)
			{
				++cell;
				AdvanceToOccupied();
			}
			return *this;
		}

		ConstIterator operator++(int) noexcept
		{
			ConstIterator copy = *this;
			++(*this);
			return copy;
		}

		NH_NODISCARD constexpr bool operator==(const ConstIterator& other) const noexcept { return cell == other.cell; }
		NH_NODISCARD constexpr bool operator!=(const ConstIterator& other) const noexcept { return cell != other.cell; }

	private:
		friend struct Hashset;

		constexpr void AdvanceToOccupied() noexcept
		{
			while (cell != endCell && !cell->Occupied()) { ++cell; }
		}

		const Cell* cell = nullptr;
		const Cell* endCell = nullptr;
	};

	using Iterator = ConstIterator;

	/// <summary>
	/// Creates an empty Hashset with zero allocated buckets
	/// </summary>
	constexpr Hashset() noexcept = default;

	/// <summary>
	/// Creates an empty Hashset pre-reserved to hold at least count keys without rehashing
	/// </summary>
	explicit Hashset(U64 count);

	/// <summary>
	/// Creates a Hashset from an initializer list of keys
	/// </summary>
	Hashset(std::initializer_list<Key> list) requires CopyConstructible<Key>;

	/// <summary>
	/// Copy constructor
	/// </summary>
	Hashset(const Hashset& other) requires CopyConstructible<Key>;

	/// <summary>
	/// Move constructor
	/// </summary>
	Hashset(Hashset&& other) noexcept;

	/// <summary>
	/// Copy assignment operator
	/// </summary>
	Hashset& operator=(const Hashset& other) requires CopyConstructible<Key>;

	/// <summary>
	/// Move assignment operator
	/// </summary>
	Hashset& operator=(Hashset&& other) noexcept;

	~Hashset();

	/// <summary>
	/// Destroys all keys and frees backing bucket storage
	/// </summary>
	void Destroy() noexcept;

	/// <summary>
	/// Inserts key if not already present. Returns true if newly inserted.
	/// </summary>
	bool Insert(const Key& key) requires CopyConstructible<Key>;
	bool Insert(Key&& key);

	/// <summary>
	/// Constructs a key from args and inserts it if not already present. Returns true if newly inserted.
	/// </summary>
	template <class... Args>
	bool Emplace(Args&&... args) requires Constructible<Key, Args...>;

	/// <summary>
	/// Removes key if present. Returns true if a key was removed.
	/// </summary>
	bool Remove(const Key& key) noexcept;

	template <class LookupKey>
	bool Remove(const LookupKey& key) noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>;

	/// <summary>
	/// Removes the key at iterator and returns an iterator to the next key
	/// </summary>
	ConstIterator Remove(ConstIterator it) noexcept;

	/// <summary>
	/// Removes all keys matching predicate(const Key&). Returns number removed.
	/// </summary>
	template <class Predicate>
	U64 RemoveIf(Predicate&& predicate);

	/// <summary>
	/// Returns true if key is present in the Hashset
	/// </summary>
	NH_NODISCARD bool Contains(const Key& key) const noexcept;

	template <class LookupKey>
	NH_NODISCARD bool Contains(const LookupKey& key) const noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>;

	/// <summary>
	/// Looks up key and returns a pointer to the stored key or nullptr if absent
	/// </summary>
	NH_NODISCARD const Key* Get(const Key& key) const noexcept;

	template <class LookupKey>
	NH_NODISCARD const Key* Get(const LookupKey& key) const noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>;

	/// <summary>
	/// Reserves enough bucket capacity to hold at least count keys without rehashing
	/// </summary>
	void Reserve(U64 count);
	void operator()(U64 count) { Reserve(count); }

	/// <summary>
	/// Destroys all keys while retaining allocated bucket memory
	/// </summary>
	void Clear() noexcept;

	NH_NODISCARD U64 Size() const noexcept { return size; }
	NH_NODISCARD U64 Capacity() const noexcept { return capacity; }
	NH_NODISCARD bool Empty() const noexcept { return size == 0; }

	NH_NODISCARD bool operator==(const Hashset& other) const;

	NH_NODISCARD ConstIterator begin() const noexcept { return ConstIterator(cells, cells + capacity); }
	NH_NODISCARD ConstIterator cbegin() const noexcept { return ConstIterator(cells, cells + capacity); }
	NH_NODISCARD ConstIterator end() const noexcept { return ConstIterator(cells + capacity, cells + capacity); }
	NH_NODISCARD ConstIterator cend() const noexcept { return ConstIterator(cells + capacity, cells + capacity); }

private:
	NH_NODISCARD static constexpr U64 NormalizeHash(U64 hash) noexcept
	{
		return hash == 0 ? 1ULL : hash;
	}

	NH_NODISCARD static constexpr U64 BucketCountFor(U64 entryCount) noexcept
	{
		if (entryCount == 0) { return 0; }
		U64 needed = (entryCount * 4 + 2) / 3;
		if (needed < MinCapacity) { needed = MinCapacity; }
		return BitCeiling(needed);
	}

	NH_NODISCARD constexpr U64 ProbeDistance(U64 hash, U64 slot) const noexcept
	{
		return (slot - (hash & capMask)) & capMask;
	}

	NH_NODISCARD bool NeedsGrow() const noexcept
	{
		return capacity == 0 || (size + 1) * 4 > capacity * 3;
	}

	template <class LookupKey>
	NH_NODISCARD U64 FindSlot(const LookupKey& key, U64 hash) const noexcept;

	void Rehash(U64 newCapacity);
	void InsertUniqueKey(U64 hash, Key&& key) noexcept;
	void EraseSlot(U64 slot) noexcept;

	template <class K>
	bool InsertInternal(K&& key);

	U64 size = 0;
	U64 capacity = 0;
	U64 capMask = 0;
	Cell* cells = nullptr;
	[[no_unique_address]] HasherType hasher{};
};

template <class Key, class HasherType>
inline Hashset<Key, HasherType>::Hashset(U64 count)
{
	Reserve(count);
}

template <class Key, class HasherType>
inline Hashset<Key, HasherType>::Hashset(std::initializer_list<Key> list)
	requires CopyConstructible<Key>
{
	if (list.size() > 0)
	{
		Reserve(static_cast<U64>(list.size()));
		for (const Key& key : list)
		{
			Insert(key);
		}
	}
}

template <class Key, class HasherType>
inline Hashset<Key, HasherType>::Hashset(const Hashset& other)
	requires CopyConstructible<Key>
	: hasher(other.hasher)
{
	if (other.capacity == 0) { return; }

	cells = AllocateElements<Cell>(other.capacity);
	capacity = other.capacity;
	capMask = other.capMask;

	for (U64 i = 0; i < capacity; ++i)
	{
		if (other.cells[i].Occupied())
		{
			cells[i].hash = other.cells[i].hash;
			::new (cells[i].storage) Key(*other.cells[i].KeyPtr());
		}
		else
		{
			cells[i].hash = 0;
		}
	}
	size = other.size;
}

template <class Key, class HasherType>
inline Hashset<Key, HasherType>::Hashset(Hashset&& other) noexcept
	: size(other.size), capacity(other.capacity), capMask(other.capMask), cells(other.cells), hasher(Move(other.hasher))
{
	other.size = 0;
	other.capacity = 0;
	other.capMask = 0;
	other.cells = nullptr;
}

template <class Key, class HasherType>
inline Hashset<Key, HasherType>& Hashset<Key, HasherType>::operator=(const Hashset& other)
	requires CopyConstructible<Key>
{
	if (this == &other) { return *this; }

	Destroy();
	hasher = other.hasher;

	if (other.capacity > 0)
	{
		cells = AllocateElements<Cell>(other.capacity);
		capacity = other.capacity;
		capMask = other.capMask;

		for (U64 i = 0; i < capacity; ++i)
		{
			if (other.cells[i].Occupied())
			{
				cells[i].hash = other.cells[i].hash;
				::new (cells[i].storage) Key(*other.cells[i].KeyPtr());
			}
			else
			{
				cells[i].hash = 0;
			}
		}
		size = other.size;
	}

	return *this;
}

template <class Key, class HasherType>
inline Hashset<Key, HasherType>& Hashset<Key, HasherType>::operator=(Hashset&& other) noexcept
{
	if (this == &other) { return *this; }

	Destroy();
	size = other.size;
	capacity = other.capacity;
	capMask = other.capMask;
	cells = other.cells;
	hasher = Move(other.hasher);

	other.size = 0;
	other.capacity = 0;
	other.capMask = 0;
	other.cells = nullptr;

	return *this;
}

template <class Key, class HasherType>
inline Hashset<Key, HasherType>::~Hashset()
{
	Destroy();
}

template <class Key, class HasherType>
inline void Hashset<Key, HasherType>::Destroy() noexcept
{
	if (cells)
	{
		if (size > 0)
		{
			for (U64 i = 0; i < capacity; ++i)
			{
				if (cells[i].Occupied())
				{
					cells[i].KeyPtr()->~Key();
					cells[i].hash = 0;
				}
			}
		}
		FreeElements(cells);
		cells = nullptr;
		size = 0;
		capacity = 0;
		capMask = 0;
	}
}

template <class Key, class HasherType>
template <class LookupKey>
inline U64 Hashset<Key, HasherType>::FindSlot(const LookupKey& key, U64 hash) const noexcept
{
	if (size == 0) { return U64_MAX; }

	U64 slot = hash & capMask;
	U64 dist = 0;

	while (true)
	{
		const Cell& c = cells[slot];
		if (c.hash == 0) { return U64_MAX; }
		if (c.hash == hash && *c.KeyPtr() == key) { return slot; }
		if (ProbeDistance(c.hash, slot) < dist) { return U64_MAX; }

		slot = (slot + 1) & capMask;
		++dist;
	}
}

template <class Key, class HasherType>
inline void Hashset<Key, HasherType>::InsertUniqueKey(U64 hash, Key&& key) noexcept
{
	U64 slot = hash & capMask;
	U64 dist = 0;

	while (true)
	{
		Cell& c = cells[slot];
		if (c.hash == 0)
		{
			::new (c.storage) Key(Move(key));
			c.hash = hash;
			++size;
			return;
		}

		U64 existingDist = ProbeDistance(c.hash, slot);
		if (existingDist < dist)
		{
			U64 tmpHash = c.hash;
			Key tmpKey(Move(*c.KeyPtr()));
			c.KeyPtr()->~Key();

			::new (c.storage) Key(Move(key));
			c.hash = hash;

			key.~Key();
			::new (&key) Key(Move(tmpKey));
			hash = tmpHash;
			dist = existingDist;
		}

		slot = (slot + 1) & capMask;
		++dist;
	}
}

template <class Key, class HasherType>
inline void Hashset<Key, HasherType>::Rehash(U64 newCapacity)
{
	newCapacity = newCapacity < MinCapacity ? MinCapacity : BitCeiling(newCapacity);

	Cell* oldCells = cells;
	U64 oldCapacity = capacity;

	cells = AllocateElements<Cell>(newCapacity);
	for (U64 i = 0; i < newCapacity; ++i)
	{
		cells[i].hash = 0;
	}
	capacity = newCapacity;
	capMask = newCapacity - 1;
	size = 0;

	if (oldCells)
	{
		for (U64 i = 0; i < oldCapacity; ++i)
		{
			if (oldCells[i].Occupied())
			{
				Key* oldKey = oldCells[i].KeyPtr();
				InsertUniqueKey(oldCells[i].hash, Move(*oldKey));
				oldKey->~Key();
			}
		}
		FreeElements(oldCells);
	}
}

template <class Key, class HasherType>
template <class K>
inline bool Hashset<Key, HasherType>::InsertInternal(K&& key)
{
	U64 hash = NormalizeHash(hasher(key));

	if (NeedsGrow())
	{
		if (size > 0 && FindSlot(key, hash) != U64_MAX) { return false; }

		Key incoming(Forward<K>(key));
		Rehash(capacity == 0 ? MinCapacity : capacity * 2);
		InsertUniqueKey(hash, Move(incoming));
		return true;
	}

	U64 slot = hash & capMask;
	U64 dist = 0;

	while (true)
	{
		Cell& c = cells[slot];
		if (c.hash == 0)
		{
			::new (c.storage) Key(Forward<K>(key));
			c.hash = hash;
			++size;
			return true;
		}

		if (c.hash == hash && *c.KeyPtr() == key) { return false; }

		U64 existingDist = ProbeDistance(c.hash, slot);
		if (existingDist < dist)
		{
			Key incoming(Forward<K>(key));

			while (true)
			{
				Cell& cur = cells[slot];
				if (cur.hash == 0)
				{
					::new (cur.storage) Key(Move(incoming));
					cur.hash = hash;
					++size;
					return true;
				}

				U64 curDist = ProbeDistance(cur.hash, slot);
				if (curDist < dist)
				{
					U64 tmpHash = cur.hash;
					Key tmpKey(Move(*cur.KeyPtr()));
					cur.KeyPtr()->~Key();

					::new (cur.storage) Key(Move(incoming));
					cur.hash = hash;

					incoming.~Key();
					::new (&incoming) Key(Move(tmpKey));
					hash = tmpHash;
					dist = curDist;
				}

				slot = (slot + 1) & capMask;
				++dist;
			}
		}

		slot = (slot + 1) & capMask;
		++dist;
	}
}

template <class Key, class HasherType>
inline void Hashset<Key, HasherType>::EraseSlot(U64 slot) noexcept
{
	cells[slot].KeyPtr()->~Key();
	cells[slot].hash = 0;
	--size;

	U64 hole = slot;
	U64 next = (hole + 1) & capMask;

	while (cells[next].hash != 0)
	{
		if (ProbeDistance(cells[next].hash, next) == 0) { break; }

		::new (cells[hole].storage) Key(Move(*cells[next].KeyPtr()));
		cells[hole].hash = cells[next].hash;
		cells[next].KeyPtr()->~Key();
		cells[next].hash = 0;

		hole = next;
		next = (next + 1) & capMask;
	}
}

template <class Key, class HasherType>
inline bool Hashset<Key, HasherType>::Insert(const Key& key)
	requires CopyConstructible<Key>
{
	return InsertInternal(key);
}

template <class Key, class HasherType>
inline bool Hashset<Key, HasherType>::Insert(Key&& key)
{
	return InsertInternal(Move(key));
}

template <class Key, class HasherType>
template <class... Args>
inline bool Hashset<Key, HasherType>::Emplace(Args&&... args)
	requires Constructible<Key, Args...>
{
	Key temp(Forward<Args>(args)...);
	return InsertInternal(Move(temp));
}

template <class Key, class HasherType>
inline bool Hashset<Key, HasherType>::Remove(const Key& key) noexcept
{
	U64 slot = FindSlot(key, NormalizeHash(hasher(key)));
	if (slot == U64_MAX) { return false; }

	EraseSlot(slot);
	return true;
}

template <class Key, class HasherType>
template <class LookupKey>
inline bool Hashset<Key, HasherType>::Remove(const LookupKey& key) noexcept
	requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
{
	U64 slot = FindSlot(key, NormalizeHash(hasher(key)));
	if (slot == U64_MAX) { return false; }

	EraseSlot(slot);
	return true;
}

template <class Key, class HasherType>
inline typename Hashset<Key, HasherType>::ConstIterator Hashset<Key, HasherType>::Remove(ConstIterator it) noexcept
{
	if (!it.Valid()) { return end(); }

	U64 slot = static_cast<U64>(it.cell - cells);
	EraseSlot(slot);

	if (slot == capacity - 1) { return end(); }

	return ConstIterator(cells + slot, cells + capacity);
}

template <class Key, class HasherType>
template <class Predicate>
inline U64 Hashset<Key, HasherType>::RemoveIf(Predicate&& predicate)
{
	if (size == 0) { return 0; }

	U64 start = 0;
	while (start < capacity && cells[start].Occupied()) { ++start; }

	U64 removed = 0;
	U64 visited = 0;
	U64 slot = (start + 1) & capMask;

	while (visited < capacity)
	{
		if (cells[slot].Occupied())
		{
			if (Invoke(predicate, static_cast<const Key&>(*cells[slot].KeyPtr())))
			{
				EraseSlot(slot);
				++removed;
				continue;
			}
		}

		slot = (slot + 1) & capMask;
		++visited;
	}

	return removed;
}

template <class Key, class HasherType>
inline bool Hashset<Key, HasherType>::Contains(const Key& key) const noexcept
{
	return FindSlot(key, NormalizeHash(hasher(key))) != U64_MAX;
}

template <class Key, class HasherType>
template <class LookupKey>
inline bool Hashset<Key, HasherType>::Contains(const LookupKey& key) const noexcept
	requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
{
	return FindSlot(key, NormalizeHash(hasher(key))) != U64_MAX;
}

template <class Key, class HasherType>
inline const Key* Hashset<Key, HasherType>::Get(const Key& key) const noexcept
{
	U64 slot = FindSlot(key, NormalizeHash(hasher(key)));
	return slot == U64_MAX ? nullptr : cells[slot].KeyPtr();
}

template <class Key, class HasherType>
template <class LookupKey>
inline const Key* Hashset<Key, HasherType>::Get(const LookupKey& key) const noexcept
	requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
{
	U64 slot = FindSlot(key, NormalizeHash(hasher(key)));
	return slot == U64_MAX ? nullptr : cells[slot].KeyPtr();
}

template <class Key, class HasherType>
inline void Hashset<Key, HasherType>::Reserve(U64 count)
{
	U64 requiredBuckets = BucketCountFor(count);
	if (requiredBuckets <= capacity) { return; }

	Rehash(requiredBuckets);
}

template <class Key, class HasherType>
inline void Hashset<Key, HasherType>::Clear() noexcept
{
	if (size == 0 || !cells) { return; }

	for (U64 i = 0; i < capacity; ++i)
	{
		if (cells[i].Occupied())
		{
			cells[i].KeyPtr()->~Key();
			cells[i].hash = 0;
		}
	}
	size = 0;
}

template <class Key, class HasherType>
inline bool Hashset<Key, HasherType>::operator==(const Hashset& other) const
{
	if (size != other.size) { return false; }

	for (U64 i = 0; i < capacity; ++i)
	{
		if (cells[i].Occupied() && !other.Contains(*cells[i].KeyPtr()))
		{
			return false;
		}
	}

	return true;
}
