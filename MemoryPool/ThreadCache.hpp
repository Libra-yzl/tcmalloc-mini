#pragma once

#include "common.hpp"
#include "CentralCache.hpp"

// 定义自由链表哈希桶的个数
//static const int NUM_FREELIST_ARR = 128;
//#define NUM_FREELIST_ARR 128
//constexpr int NUM_FREELIST_ARR = 128;
static const int NUM_FREELIST_ARR = 208; // 16+56+56+56+24


// thread-cache 本地分配内存
class ThreadCache
{
public:
	// 申请内存
	void* Alloc(size_t size)
	{
		assert(size <= MAX_BYTES);
		size_t align_size = classSize::RoundUp(size); // 计算出对齐数
		size_t index = classSize::Index(size); // 计算出对应哈希桶的下标
		if (!_freelists[index].Empty())
		{
			return _freelists[index].Pop();
		}
		else {
			// 向CentralCache申请内存
			return FetchFromCentralCache(index, align_size);
		}
	}

	// 回收内存对象
	void listRecla(FreeList& list, size_t size)
	{
		void* start = nullptr;
		void* end = nullptr;
		list.popRange(start, end, list.maxSize());

		CentralCache::GetInstance()->ReclaListToSpans(start, size);
	}

	// 释放内存
	void DeAlloc(void* obj, size_t size)
	{
		assert(obj);
		assert(size <= MAX_BYTES);

		// 找对应哈希桶位置的自由链表回收空间
		size_t index = classSize::Index(size);
		_freelists[index].Push(obj);

		// 链表长度过长（超过一个申请的批量的时候）回收
		if (_freelists[index].listSize() >= _freelists[index].maxSize())
		{
			listRecla(_freelists[index], size);
		}
	}

	// 从central-cache获取内存
	void* FetchFromCentralCache(size_t index, size_t size)
	{
		// 慢开始调节算法
#ifdef _WIN32
		size_t batchNum = min(classSize::gainSize(size), _freelists[index].maxSize());
#else
		size_t batchNum = std::min(classSize::gainSize(size), _freelists[index].maxSize());
#endif
		if (batchNum == _freelists[index].maxSize())
			_freelists[index].maxSize() += 1; // 每次增加1个对象 1,2,3,4...或者也可以+=2/3等等 

		void* start = nullptr;
		void* end = nullptr;
		// 实际申请到的对象
		size_t actual = CentralCache::GetInstance()->FetchRangeObj(start, end, batchNum, size);
		assert(actual >= 1);

		if (actual == 1)
		{
			assert(start == end);
			return start;
		}
		else
		{
			_freelists[index].pushRange(Next(start), end, actual-1); // 这里的actual为什么要-1?
			return start;
		}

		return nullptr;
	}
private:
	FreeList _freelists[NUM_FREELIST_ARR];
	//std::vector<FreeList> _freelists;
};
// 创建一个TLS变量 指针指向ThreadCache
//_declspec(thread) ThreadCache* pTLSThreadCache = nullptr;
//__declspec(thread)：属于 Windows/MSVC 编译器专用的旧扩展语法
//__thread: Linux/GCC 编译器专用的旧扩展语法
static thread_local ThreadCache* pTLSThreadCache = nullptr;
