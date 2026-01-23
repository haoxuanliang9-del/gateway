#pragma once
#include "memorypool.h"


class MemoryPoolManager
{
public:
	static MemoryPoolManager& getInstance()
	{
		static MemoryPoolManager instance;
		return instance;
	}
	
	void *allocateObject(size_t size)
	{
		return objPool_.allocate(size);
	}
	
	void deallocateObject(void* ptr)
	{
		objPool_.deallocate(ptr);
	}

	void* allocateCJson(size_t size)
	{
		return cJsonPool_.allocate(size);
	}

	void deallocateCJson(void* ptr)
	{
		cJsonPool_.deallocate(ptr);
	}

	void* allocateBuffer(size_t size)
	{
		return bufPool_.allocate(size);
	}

	void deallocateBuffer(void* ptr)
	{
		bufPool_.deallocate(ptr);
	}


	size_t connMallocCount() { return objPool_.getMallocCount(); }
	size_t connFreeCount() { return objPool_.getFreeCount(); }
	size_t jsonMallocCount() { return cJsonPool_.getMallocCount();}
	size_t jsonFreeCount() { return cJsonPool_.getFreeCount(); }
	size_t bufMallocCount() { return bufPool_.getMallocCount(); }
	size_t bufFreeCount() { return bufPool_.getFreeCount(); }  


private:
	MemoryPoolManager()
		: objPool_(8*1024, 256, 16)
		, cJsonPool_(4*1024, 64, 16)
		, bufPool_(32 * 1024, 1024, 16)
	{}

	MemoryPool objPool_;
	MemoryPool cJsonPool_;
	MemoryPool bufPool_;

};

