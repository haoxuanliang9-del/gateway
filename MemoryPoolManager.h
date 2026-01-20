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


	size_t connMallocCount() { return objPool_.getMallocCount(); }
	size_t connFreeCount() { return objPool_.getFreeCount(); }  // 新增
	size_t jsonMallocCount() { return cJsonPool_.getMallocCount();}
	size_t jsonFreeCount() { return cJsonPool_.getFreeCount(); }   // 新增

private:
	MemoryPoolManager()
		: objPool_(8*1024, 256, 16)
		, cJsonPool_(4*1024, 64, 16)
	{}

	MemoryPool objPool_;
	MemoryPool cJsonPool_;

};

