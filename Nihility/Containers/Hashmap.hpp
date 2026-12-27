#pragma once

#include "Defines.hpp"
#include "Platform/Memory.hpp"
#include "Containers/Hash.hpp"

#include <initializer_list>
#include <new>

template <class Key, class Value, class HasherType = Hashing::DefaultHasher>
struct Hashmap
{
	using KeyType = Key;
	using ValueType = Value;

	struct Entry
	{
		Key key;
		Value value;
	};

private:
	static constexpr U64 MinCapacity = 8;

	struct Cell
	{
		U64 hash = 0;
		alignas(Entry) U8 storage[sizeof(Entry)];

		NH_NODISCARD bool Occupied() const noexcept { return hash != 0; }
		NH_NODISCARD Entry* EntryPtr() noexcept { return std::launder(reinterpret_cast<Entry*>(storage)); }
		NH_NODISCARD const Entry* EntryPtr() const noexcept { return std::launder(reinterpret_cast<const Entry*>(storage)); }
	};

public:
	template <bool IsConst>
	struct IteratorBase
	{
		using CellPtr = Conditional<IsConst, const Cell*, Cell*>;
		using EntryRef = Conditional<IsConst, const Entry&, Entry&>;
		using EntryPointer = Conditional<IsConst, const Entry*, Entry*>;
		using ValueRef = Conditional<IsConst, const Value&, Value&>;

		constexpr IteratorBase() noexcept = default;
		constexpr IteratorBase(CellPtr current, CellPtr end) noexcept : cell(current), endCell(end)
		{
			AdvanceToOccupied();
		}

		constexpr IteratorBase(const IteratorBase<false>& other) noexcept requires IsConst
			: cell(other.cell), endCell(other.endCell)
		{}

		NH_NODISCARD constexpr bool Valid() const noexcept { return cell != endCell && cell->Occupied(); }
		NH_NODISCARD constexpr explicit operator bool() const noexcept { return Valid(); }

		NH_NODISCARD EntryRef operator*() const noexcept { return *cell->EntryPtr(); }
		NH_NODISCARD EntryPointer operator->() const noexcept { return cell->EntryPtr(); }

		NH_NODISCARD const Key& GetKey() const noexcept { return cell->EntryPtr()->key; }
		NH_NODISCARD ValueRef GetValue() const noexcept { return cell->EntryPtr()->value; }

		IteratorBase& operator++() noexcept
		{
			if (cell != endCell)
			{
				++cell;
				AdvanceToOccupied();
			}
			return *this;
		}

		IteratorBase operator++(int) noexcept
		{
			IteratorBase copy = *this;
			++(*this);
			return copy;
		}

		template <bool OtherConst>
		NH_NODISCARD constexpr bool operator==(const IteratorBase<OtherConst>& other) const noexcept
		{
			return cell == other.cell;
		}

		template <bool OtherConst>
		NH_NODISCARD constexpr bool operator!=(const IteratorBase<OtherConst>& other) const noexcept
		{
			return cell != other.cell;
		}

	private:
		friend struct Hashmap;
		template <bool> friend struct IteratorBase;

		constexpr void AdvanceToOccupied() noexcept
		{
			while (cell != endCell && !cell->Occupied()) { ++cell; }
		}

		CellPtr cell = nullptr;
		CellPtr endCell = nullptr;
	};

	using Iterator = IteratorBase<false>;
	using ConstIterator = IteratorBase<true>;

	/// <summary>
	/// Creates an empty Hashmap with zero allocated buckets
	/// </summary>
	constexpr Hashmap() noexcept = default;

	/// <summary>
	/// Creates an empty Hashmap pre-reserved to hold at least count entries without rehashing
	/// </summary>
	explicit Hashmap(U64 count);

	/// <summary>
	/// Creates a Hashmap from an initializer list of { key, value } entries
	/// </summary>
	Hashmap(std::initializer_list<Entry> list) requires (CopyConstructible<Key> && CopyConstructible<Value>);

	/// <summary>
	/// Copy constructor
	/// </summary>
	Hashmap(const Hashmap& other) requires (CopyConstructible<Key> && CopyConstructible<Value>);

	/// <summary>
	/// Move constructor
	/// </summary>
	Hashmap(Hashmap&& other) noexcept;

	/// <summary>
	/// Copy assignment operator
	/// </summary>
	Hashmap& operator=(const Hashmap& other) requires (CopyConstructible<Key> && CopyConstructible<Value>);

	/// <summary>
	/// Move assignment operator
	/// </summary>
	Hashmap& operator=(Hashmap&& other) noexcept;

	~Hashmap();

	/// <summary>
	/// Destroys all entries and frees backing bucket storage
	/// </summary>
	void Destroy() noexcept;

	/// <summary>
	/// Inserts (key, value) if key is not already present. Returns true if inserted.
	/// </summary>
	bool Insert(const Key& key, const Value& value) requires (CopyConstructible<Key> && CopyConstructible<Value>);
	bool Insert(const Key& key, Value&& value) requires CopyConstructible<Key>;
	bool Insert(Key&& key, const Value& value) requires CopyConstructible<Value>;
	bool Insert(Key&& key, Value&& value);

	/// <summary>
	/// Constructs value in-place for key if key is not already present. Returns true if inserted.
	/// </summary>
	template <class K, class... Args>
	bool Emplace(K&& key, Args&&... args) requires (Constructible<Key, K> && Constructible<Value, Args...>);

	/// <summary>
	/// Inserts or overwrites the value associated with key, returning a reference to the stored value
	/// </summary>
	template <class K, class V>
	Value& InsertOrAssign(K&& key, V&& value) requires (Constructible<Key, K> && Constructible<Value, V>);

	/// <summary>
	/// Returns a pointer to the existing value for key, or inserts value and returns a pointer to it
	/// </summary>
	Value* GetInsert(const Key& key, const Value& value) requires (CopyConstructible<Key> && CopyConstructible<Value>);
	Value* GetInsert(const Key& key, Value&& value) requires CopyConstructible<Key>;
	Value* GetInsert(Key&& key, Value&& value);

	/// <summary>
	/// Returns a pointer to the existing value for key, or constructs one in-place with args
	/// </summary>
	template <class K, class... Args>
	Value* TryEmplace(K&& key, Args&&... args) requires (Constructible<Key, K> && Constructible<Value, Args...>);

	/// <summary>
	/// Looks up key without inserting. Returns pointer to value or nullptr if absent.
	/// </summary>
	template <class Self>
	NH_NODISCARD auto* Get(this Self&& self, const Key& key) noexcept
	{
		using RetVal = Conditional<IsConst<RemoveReference<Self>>, const Value, Value>;
		if (self.size == 0) { return static_cast<RetVal*>(nullptr); }
		U64 slot = self.FindSlot(key, NormalizeHash(self.hasher(key)));
		if (slot == U64_MAX) { return static_cast<RetVal*>(nullptr); }
		return static_cast<RetVal*>(&self.cells[slot].EntryPtr()->value);
	}

	template <class Self, class LookupKey>
	NH_NODISCARD auto* Get(this Self&& self, const LookupKey& key) noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
	{
		using RetVal = Conditional<IsConst<RemoveReference<Self>>, const Value, Value>;
		if (self.size == 0) { return static_cast<RetVal*>(nullptr); }
		U64 slot = self.FindSlot(key, NormalizeHash(self.hasher(key)));
		if (slot == U64_MAX) { return static_cast<RetVal*>(nullptr); }
		return static_cast<RetVal*>(&self.cells[slot].EntryPtr()->value);
	}

	/// <summary>
	/// Returns true if key is present in the Hashmap
	/// </summary>
	NH_NODISCARD bool Contains(const Key& key) const noexcept;

	template <class LookupKey>
	NH_NODISCARD bool Contains(const LookupKey& key) const noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>;

	/// <summary>
	/// Returns a pointer to the value for key, default-inserting if absent
	/// </summary>
	Value* Request(const Key& key) requires (CopyConstructible<Key> && DefaultConstructible<Value>);
	Value* Request(Key&& key) requires DefaultConstructible<Value>;

	/// <summary>
	/// Returns a pointer to the value for key using a caller-supplied hash, default-inserting if absent
	/// </summary>
	Value* RequestWithHash(const Key& key, U64 hash) requires (CopyConstructible<Key> && DefaultConstructible<Value>);

	/// <summary>
	/// Returns a pointer to the value for key (default-inserting if absent) and writes its current bucket handle
	/// </summary>
	Value* Request(const Key& key, U64& outHandle) requires (CopyConstructible<Key> && DefaultConstructible<Value>);

	/// <summary>
	/// Returns the bucket handle for key, or U64_MAX if absent (valid until next mutating operation)
	/// </summary>
	NH_NODISCARD U64 GetHandle(const Key& key) const noexcept;

	template <class LookupKey>
	NH_NODISCARD U64 GetHandle(const LookupKey& key) const noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>;

	/// <summary>
	/// Obtains a pointer to the value at handle, or nullptr if handle is invalid/empty
	/// </summary>
	template <class Self>
	NH_NODISCARD auto* Obtain(this Self&& self, U64 handle) noexcept
	{
		using RetVal = Conditional<IsConst<RemoveReference<Self>>, const Value, Value>;
		if (handle >= self.capacity || !self.cells[handle].Occupied()) { return static_cast<RetVal*>(nullptr); }
		return static_cast<RetVal*>(&self.cells[handle].EntryPtr()->value);
	}

	/// <summary>
	/// Removes the entry with key. Returns true if an entry was removed.
	/// </summary>
	bool Remove(const Key& key) noexcept;

	template <class LookupKey>
	bool Remove(const LookupKey& key) noexcept
		requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>;

	/// <summary>
	/// Removes the entry at bucket handle. Returns true if an entry was removed.
	/// </summary>
	bool RemoveHandle(U64 handle) noexcept;

	/// <summary>
	/// Removes the entry at iterator and returns an iterator to the next entry
	/// </summary>
	Iterator Remove(Iterator it) noexcept;

	/// <summary>
	/// Removes all entries matching predicate(key, value) or predicate(entry). Returns number removed.
	/// </summary>
	template <class Predicate>
	U64 RemoveIf(Predicate&& predicate);

	/// <summary>
	/// Returns a reference to the value for key, default-inserting if absent
	/// </summary>
	Value& operator[](const Key& key) requires (CopyConstructible<Key> && DefaultConstructible<Value>);
	Value& operator[](Key&& key) requires DefaultConstructible<Value>;

	/// <summary>
	/// Reserves enough bucket capacity to hold at least count entries without rehashing
	/// </summary>
	void Reserve(U64 count);
	void operator()(U64 count) { Reserve(count); }

	/// <summary>
	/// Destroys all entries while retaining allocated bucket memory
	/// </summary>
	void Clear() noexcept;

	NH_NODISCARD U64 Size() const noexcept { return size; }
	NH_NODISCARD U64 Capacity() const noexcept { return capacity; }
	NH_NODISCARD bool Empty() const noexcept { return size == 0; }

	NH_NODISCARD bool operator==(const Hashmap& other) const;

	NH_NODISCARD Iterator begin() noexcept { return Iterator(cells, cells + capacity); }
	NH_NODISCARD ConstIterator begin() const noexcept { return ConstIterator(cells, cells + capacity); }
	NH_NODISCARD ConstIterator cbegin() const noexcept { return ConstIterator(cells, cells + capacity); }
	NH_NODISCARD Iterator end() noexcept { return Iterator(cells + capacity, cells + capacity); }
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
	U64 InsertUniqueEntry(U64 hash, Entry&& entry) noexcept;
	void EraseSlot(U64 slot) noexcept;

	template <class K, class... Args>
	bool EmplaceInternal(U64 hash, K&& key, U64& outSlot, Args&&... args);

	U64 size = 0;
	U64 capacity = 0;
	U64 capMask = 0;
	Cell* cells = nullptr;
	[[no_unique_address]] HasherType hasher{};
};

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>::Hashmap(U64 count)
{
	Reserve(count);
}

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>::Hashmap(std::initializer_list<Entry> list)
	requires (CopyConstructible<Key> && CopyConstructible<Value>)
{
	if (list.size() > 0)
	{
		Reserve(static_cast<U64>(list.size()));
		for (const Entry& entry : list)
		{
			InsertOrAssign(entry.key, entry.value);
		}
	}
}

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>::Hashmap(const Hashmap& other)
	requires (CopyConstructible<Key> && CopyConstructible<Value>)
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
			::new (cells[i].storage) Entry(*other.cells[i].EntryPtr());
		}
		else
		{
			cells[i].hash = 0;
		}
	}
	size = other.size;
}

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>::Hashmap(Hashmap&& other) noexcept
	: size(other.size), capacity(other.capacity), capMask(other.capMask), cells(other.cells), hasher(Move(other.hasher))
{
	other.size = 0;
	other.capacity = 0;
	other.capMask = 0;
	other.cells = nullptr;
}

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>& Hashmap<Key, Value, HasherType>::operator=(const Hashmap& other)
	requires (CopyConstructible<Key> && CopyConstructible<Value>)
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
				::new (cells[i].storage) Entry(*other.cells[i].EntryPtr());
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

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>& Hashmap<Key, Value, HasherType>::operator=(Hashmap&& other) noexcept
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

template <class Key, class Value, class HasherType>
inline Hashmap<Key, Value, HasherType>::~Hashmap()
{
	Destroy();
}

template <class Key, class Value, class HasherType>
inline void Hashmap<Key, Value, HasherType>::Destroy() noexcept
{
	if (cells)
	{
		if (size > 0)
		{
			for (U64 i = 0; i < capacity; ++i)
			{
				if (cells[i].Occupied())
				{
					cells[i].EntryPtr()->~Entry();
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

template <class Key, class Value, class HasherType>
template <class LookupKey>
inline U64 Hashmap<Key, Value, HasherType>::FindSlot(const LookupKey& key, U64 hash) const noexcept
{
	if (size == 0) { return U64_MAX; }

	U64 slot = hash & capMask;
	U64 dist = 0;

	while (true)
	{
		const Cell& c = cells[slot];
		if (c.hash == 0) { return U64_MAX; }
		if (c.hash == hash && c.EntryPtr()->key == key) { return slot; }
		if (ProbeDistance(c.hash, slot) < dist) { return U64_MAX; }

		slot = (slot + 1) & capMask;
		++dist;
	}
}

template <class Key, class Value, class HasherType>
inline U64 Hashmap<Key, Value, HasherType>::InsertUniqueEntry(U64 hash, Entry&& entry) noexcept
{
	U64 slot = hash & capMask;
	U64 dist = 0;
	U64 insertedSlot = U64_MAX;

	while (true)
	{
		Cell& c = cells[slot];
		if (c.hash == 0)
		{
			::new (c.storage) Entry(Move(entry));
			c.hash = hash;
			++size;
			return insertedSlot == U64_MAX ? slot : insertedSlot;
		}

		U64 existingDist = ProbeDistance(c.hash, slot);
		if (existingDist < dist)
		{
			if (insertedSlot == U64_MAX) { insertedSlot = slot; }

			U64 tmpHash = c.hash;
			Entry tmpEntry(Move(*c.EntryPtr()));
			c.EntryPtr()->~Entry();

			::new (c.storage) Entry(Move(entry));
			c.hash = hash;

			entry.~Entry();
			::new (&entry) Entry(Move(tmpEntry));
			hash = tmpHash;
			dist = existingDist;
		}

		slot = (slot + 1) & capMask;
		++dist;
	}
}

template <class Key, class Value, class HasherType>
inline void Hashmap<Key, Value, HasherType>::Rehash(U64 newCapacity)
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
				Entry* oldEntry = oldCells[i].EntryPtr();
				InsertUniqueEntry(oldCells[i].hash, Move(*oldEntry));
				oldEntry->~Entry();
			}
		}
		FreeElements(oldCells);
	}
}

template <class Key, class Value, class HasherType>
template <class K, class... Args>
inline bool Hashmap<Key, Value, HasherType>::EmplaceInternal(U64 hash, K&& key, U64& outSlot, Args&&... args)
{
	if (NeedsGrow())
	{
		if (size > 0)
		{
			U64 existing = FindSlot(key, hash);
			if (existing != U64_MAX)
			{
				outSlot = existing;
				return false;
			}
		}

		Entry incoming{ Key(Forward<K>(key)), Value(Forward<Args>(args)...) };
		Rehash(capacity == 0 ? MinCapacity : capacity * 2);
		outSlot = InsertUniqueEntry(hash, Move(incoming));
		return true;
	}

	U64 slot = hash & capMask;
	U64 dist = 0;

	while (true)
	{
		Cell& c = cells[slot];
		if (c.hash == 0)
		{
			::new (c.storage) Entry{ Key(Forward<K>(key)), Value(Forward<Args>(args)...) };
			c.hash = hash;
			++size;
			outSlot = slot;
			return true;
		}

		if (c.hash == hash && c.EntryPtr()->key == key)
		{
			outSlot = slot;
			return false;
		}

		U64 existingDist = ProbeDistance(c.hash, slot);
		if (existingDist < dist)
		{
			Entry incoming{ Key(Forward<K>(key)), Value(Forward<Args>(args)...) };
			U64 insertedSlot = slot;

			while (true)
			{
				Cell& cur = cells[slot];
				if (cur.hash == 0)
				{
					::new (cur.storage) Entry(Move(incoming));
					cur.hash = hash;
					++size;
					outSlot = insertedSlot;
					return true;
				}

				U64 curDist = ProbeDistance(cur.hash, slot);
				if (curDist < dist)
				{
					U64 tmpHash = cur.hash;
					Entry tmpEntry(Move(*cur.EntryPtr()));
					cur.EntryPtr()->~Entry();

					::new (cur.storage) Entry(Move(incoming));
					cur.hash = hash;

					incoming.~Entry();
					::new (&incoming) Entry(Move(tmpEntry));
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

template <class Key, class Value, class HasherType>
inline void Hashmap<Key, Value, HasherType>::EraseSlot(U64 slot) noexcept
{
	cells[slot].EntryPtr()->~Entry();
	cells[slot].hash = 0;
	--size;

	U64 hole = slot;
	U64 next = (hole + 1) & capMask;

	while (cells[next].hash != 0)
	{
		if (ProbeDistance(cells[next].hash, next) == 0) { break; }

		::new (cells[hole].storage) Entry(Move(*cells[next].EntryPtr()));
		cells[hole].hash = cells[next].hash;
		cells[next].EntryPtr()->~Entry();
		cells[next].hash = 0;

		hole = next;
		next = (next + 1) & capMask;
	}
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::Insert(const Key& key, const Value& value)
	requires (CopyConstructible<Key> && CopyConstructible<Value>)
{
	U64 slot = 0;
	return EmplaceInternal(NormalizeHash(hasher(key)), key, slot, value);
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::Insert(const Key& key, Value&& value)
	requires CopyConstructible<Key>
{
	U64 slot = 0;
	return EmplaceInternal(NormalizeHash(hasher(key)), key, slot, Move(value));
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::Insert(Key&& key, const Value& value)
	requires CopyConstructible<Value>
{
	U64 slot = 0;
	return EmplaceInternal(NormalizeHash(hasher(key)), Move(key), slot, value);
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::Insert(Key&& key, Value&& value)
{
	U64 slot = 0;
	return EmplaceInternal(NormalizeHash(hasher(key)), Move(key), slot, Move(value));
}

template <class Key, class Value, class HasherType>
template <class K, class... Args>
inline bool Hashmap<Key, Value, HasherType>::Emplace(K&& key, Args&&... args)
	requires (Constructible<Key, K> && Constructible<Value, Args...>)
{
	U64 slot = 0;
	return EmplaceInternal(NormalizeHash(hasher(key)), Forward<K>(key), slot, Forward<Args>(args)...);
}

template <class Key, class Value, class HasherType>
template <class K, class V>
inline Value& Hashmap<Key, Value, HasherType>::InsertOrAssign(K&& key, V&& value)
	requires (Constructible<Key, K> && Constructible<Value, V>)
{
	U64 slot = 0;
	if (!EmplaceInternal(NormalizeHash(hasher(key)), Forward<K>(key), slot, Forward<V>(value)))
	{
		cells[slot].EntryPtr()->value = Forward<V>(value);
	}
	return cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::GetInsert(const Key& key, const Value& value)
	requires (CopyConstructible<Key> && CopyConstructible<Value>)
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hasher(key)), key, slot, value);
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::GetInsert(const Key& key, Value&& value)
	requires CopyConstructible<Key>
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hasher(key)), key, slot, Move(value));
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::GetInsert(Key&& key, Value&& value)
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hasher(key)), Move(key), slot, Move(value));
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
template <class K, class... Args>
inline Value* Hashmap<Key, Value, HasherType>::TryEmplace(K&& key, Args&&... args)
	requires (Constructible<Key, K> && Constructible<Value, Args...>)
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hasher(key)), Forward<K>(key), slot, Forward<Args>(args)...);
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::Contains(const Key& key) const noexcept
{
	return FindSlot(key, NormalizeHash(hasher(key))) != U64_MAX;
}

template <class Key, class Value, class HasherType>
template <class LookupKey>
inline bool Hashmap<Key, Value, HasherType>::Contains(const LookupKey& key) const noexcept
	requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
{
	return FindSlot(key, NormalizeHash(hasher(key))) != U64_MAX;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::Request(const Key& key)
	requires (CopyConstructible<Key> && DefaultConstructible<Value>)
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hasher(key)), key, slot);
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::Request(Key&& key)
	requires DefaultConstructible<Value>
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hasher(key)), Move(key), slot);
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::RequestWithHash(const Key& key, U64 hash)
	requires (CopyConstructible<Key> && DefaultConstructible<Value>)
{
	U64 slot = 0;
	EmplaceInternal(NormalizeHash(hash), key, slot);
	return &cells[slot].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline Value* Hashmap<Key, Value, HasherType>::Request(const Key& key, U64& outHandle)
	requires (CopyConstructible<Key> && DefaultConstructible<Value>)
{
	EmplaceInternal(NormalizeHash(hasher(key)), key, outHandle);
	return &cells[outHandle].EntryPtr()->value;
}

template <class Key, class Value, class HasherType>
inline U64 Hashmap<Key, Value, HasherType>::GetHandle(const Key& key) const noexcept
{
	return FindSlot(key, NormalizeHash(hasher(key)));
}

template <class Key, class Value, class HasherType>
template <class LookupKey>
inline U64 Hashmap<Key, Value, HasherType>::GetHandle(const LookupKey& key) const noexcept
	requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
{
	return FindSlot(key, NormalizeHash(hasher(key)));
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::Remove(const Key& key) noexcept
{
	U64 slot = FindSlot(key, NormalizeHash(hasher(key)));
	if (slot == U64_MAX) { return false; }

	EraseSlot(slot);
	return true;
}

template <class Key, class Value, class HasherType>
template <class LookupKey>
inline bool Hashmap<Key, Value, HasherType>::Remove(const LookupKey& key) noexcept
	requires Hashing::TransparentLookupKey<LookupKey, Key, HasherType>
{
	U64 slot = FindSlot(key, NormalizeHash(hasher(key)));
	if (slot == U64_MAX) { return false; }

	EraseSlot(slot);
	return true;
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::RemoveHandle(U64 handle) noexcept
{
	if (handle >= capacity || !cells[handle].Occupied()) { return false; }

	EraseSlot(handle);
	return true;
}

template <class Key, class Value, class HasherType>
inline typename Hashmap<Key, Value, HasherType>::Iterator Hashmap<Key, Value, HasherType>::Remove(Iterator it) noexcept
{
	if (!it.Valid()) { return end(); }

	U64 slot = static_cast<U64>(it.cell - cells);
	EraseSlot(slot);

	if (slot == capacity - 1) { return end(); }

	return Iterator(cells + slot, cells + capacity);
}

template <class Key, class Value, class HasherType>
template <class Predicate>
inline U64 Hashmap<Key, Value, HasherType>::RemoveIf(Predicate&& predicate)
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
			Entry* entry = cells[slot].EntryPtr();
			bool match = false;
			if constexpr (InvocableR<bool, Predicate&, const Key&, Value&>)
			{
				match = Invoke(predicate, static_cast<const Key&>(entry->key), entry->value);
			}
			else
			{
				match = Invoke(predicate, *entry);
			}

			if (match)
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

template <class Key, class Value, class HasherType>
inline Value& Hashmap<Key, Value, HasherType>::operator[](const Key& key)
	requires (CopyConstructible<Key> && DefaultConstructible<Value>)
{
	return *Request(key);
}

template <class Key, class Value, class HasherType>
inline Value& Hashmap<Key, Value, HasherType>::operator[](Key&& key)
	requires DefaultConstructible<Value>
{
	return *Request(Move(key));
}

template <class Key, class Value, class HasherType>
inline void Hashmap<Key, Value, HasherType>::Reserve(U64 count)
{
	U64 requiredBuckets = BucketCountFor(count);
	if (requiredBuckets <= capacity) { return; }

	Rehash(requiredBuckets);
}

template <class Key, class Value, class HasherType>
inline void Hashmap<Key, Value, HasherType>::Clear() noexcept
{
	if (size == 0 || !cells) { return; }

	for (U64 i = 0; i < capacity; ++i)
	{
		if (cells[i].Occupied())
		{
			cells[i].EntryPtr()->~Entry();
			cells[i].hash = 0;
		}
	}
	size = 0;
}

template <class Key, class Value, class HasherType>
inline bool Hashmap<Key, Value, HasherType>::operator==(const Hashmap& other) const
{
	if (size != other.size) { return false; }

	for (U64 i = 0; i < capacity; ++i)
	{
		if (cells[i].Occupied())
		{
			const Entry* entry = cells[i].EntryPtr();
			const Value* otherVal = other.Get(entry->key);
			if (!otherVal || !(*otherVal == entry->value)) { return false; }
		}
	}

	return true;
}
