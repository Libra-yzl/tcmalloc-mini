#pragma once
#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <algorithm>
#include <unordered_map>

#include <ctime>
#include <cassert>
#ifdef _WIN32
	#include <windows.h>
#else
	//linux
#endif


// 定义允许输入的最大字节数
static const int MAX_BYTES = 256 * 1024; // 256KB
static const int PAGE_SHIFT = 13;

// 在堆上按页申请空间
static void* memoryAlloc(size_t page)
{
	void* ptr = nullptr;
#ifdef _WIN32
	ptr = VirtualAlloc(0, page * (8 * 1024), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
#else
	//linux  brk() mmap()
#endif
	if (ptr == nullptr) throw std::bad_alloc();
	return ptr;
}

static void memoryFree(void* ptr)
{
#ifdef _WIN32
	VirtualFree(ptr, 0, MEM_RELEASE);
#else
	//linux  sbrk() unmmap()
#endif
}

// 取出自由链表中元素的头部指针
static void*& Next(void* ptr)
{
	return *(void**)ptr;
}
// 管理已经切分好的内存-自由链表
class FreeList
{
public:
	// 回收或申请空间
	void Push(void* obj)
	{
		assert(obj);
		// push_front
		//*(void**)obj = _freelist;
		Next(obj) = _freelist;
		_freelist = obj;
		++_listsize;
	}
	void pushRange(void* start, void* end, size_t actual_num)
	{
		Next(end) = _freelist;
		_freelist = start;

		// Debug
		//void* tmp = start;
		//int count = 0;
		//while (tmp)
		//{
		//	tmp = Next(tmp);
		//	++count;
		//}

		//if (actual_num != count)
		//{
		//	int i = 0;
		//}
		
		_listsize += actual_num; // 实际增加的长度
	}

	// 弹出空间
	void* Pop()
	{
		assert(_freelist);
		// pop_front
		void* tmp = _freelist;
		_freelist = Next(tmp);
		--_listsize;
		return tmp;
	}
	void popRange(void*& start, void*& end, size_t n)
	{
		assert(n <= _listsize);
		//assert(n >= _listsize); // 这里断言应该是哪一个呢？为什么？

		start = _freelist;
		end = _freelist;
		for (size_t i = 0; i < n - 1; ++i)
		{
			end = Next(end);
		}
		_freelist = Next(end);
		Next(end) = nullptr;
		_listsize -= n;
	}
	bool Empty() const { return _freelist == nullptr; }

	size_t& maxSize() { return _maxsize; }
	size_t listSize() const { return _listsize; }
private:
	void* _freelist = nullptr; // 自由链表的头
	size_t _maxsize = 1; // 通过mansize控制threadcache向centralcache申请对象时的批量大小
	size_t _listsize = 0; // 每个自由链表的长度
};

// 对齐映射规则
class classSize
{
private:
	static inline size_t _RoundUp(size_t size, size_t align) {
		//if (size % align == 0) return size;
		//else return (size / align + 1) * align; // [size/align+1] 向上对齐
		return (size + align - 1) & ~(align - 1);
	}
	//static inline size_t _Index(size_t size, size_t align)
	//{
	//	if (size % align == 0) return size / align - 1;
	//	else return size / align;
	//}
	static inline size_t _Index(size_t size, size_t align_shift)
	{
		return ((size + (1 << align_shift) - 1) >> align_shift) - 1;
	}
public:
	/*
	[0,128]							8byte(按8字节对齐 例如 1-8对齐到8 9-16对齐到16 17-24对齐到24)
	[128+1, 1024]					16byte(按16字节对齐 例如 128+1-128+16对齐到128+16 
														   128+16+1-128+16+16对齐到128+16+16)
	[1024+1,8*1024]					128byte
	[8*1024+1,64*1024]				1024byte
	[64*1024+1,256*1024]			8*1024byte
	*/
	// 计算对齐的数
	static inline size_t RoundUp(size_t size)
	{
		if (size <= 128) return _RoundUp(size, 8);
		else if (size <= 1024) return _RoundUp(size, 16);
		else if (size <= 8 * 1024) return _RoundUp(size, 128);
		else if (size <= 64 * 1024) return _RoundUp(size, 1024);
		else if (size <= 256 * 1024) return _RoundUp(size, 8 * 1024);
		else
		{
			//assert(false);
			//return -1;
			// 大于256KB后也对齐到页
			return _RoundUp(size, 1 << PAGE_SHIFT);
		}
	}
	// 计算位置下标
	static inline size_t Index(size_t size)
	{
		// 对应对齐数下哈希桶的数量
		//int align_arr[4] = { 128 / 8,
		//					(1024 - 128 + 1) / 16,
		//					(8 * 1024 - 1024 + 1) / 128,
		//					(64 * 1024 - 8 * 1024 + 1) / 1024 };
		int align_arr[4] = { 16, 56, 56, 56 };
		if (size <= 128) return _Index(size, 3);
		else if (size <= 1024) return _Index(size-128, 4) + align_arr[0];
		else if (size <= 8 * 1024) return _Index(size-1024, 7) + align_arr[0] + align_arr[1];
		else if (size <= 64 * 1024) return _Index(size-8*1024, 10) + align_arr[0] + align_arr[1] + align_arr[2];
		else if (size <= 256 * 1024) return _Index(size-64*1024, 13) + align_arr[0] + align_arr[1] + align_arr[2] + align_arr[3];
		else {
			assert(false);
			return -1;
		}
	}

	// ThreadCache从CentralCache一次获取多少
	static size_t gainSize(size_t size)
	{
		assert(size > 0);
		size_t num = MAX_BYTES / size;
		if (num < 2) num = 2;
		if (num > 512) num = 512;

		return num;
	}

	// 计算一次向系统申请多少页
	static size_t gainPageSize(size_t size)
	{
		size_t num = gainSize(size);
		size_t page = num * size;

		page >>= PAGE_SHIFT;
		if (page == 0) return 1;
		return page + 1; // 这里是page+1 还是 page? 向上对齐 页数计算会向下取整 1.5 -> 1
	}
};

#ifdef _WIN64
typedef unsigned long long PAGE_ID;
#elif _WIN32
typedef size_t PAGE_ID;
#elif
//linux
#endif
// 管理多个连续页大块内存跨度结构
struct Span
{
	PAGE_ID _pageid = 0; // 大块内存的起始页号
	size_t _n = 0; // 页数

	// Span结构
	Span* _prev = nullptr;
	Span* _next = nullptr;
	size_t _obj_size = 0; // 保存切分出去的对象的大小

	size_t _usecount = 0; // thread-cache申请span的计数器
	void* _freelist = nullptr; // 小块的自由链表的头

	bool _use_flag = false; // 标志是否在使用当前span
};

// 带头双向循环链表
class SpanList
{
public:
	SpanList()
	{
		_head = new Span;
		_head->_prev = _head;
		_head->_next = _head;
	}

	Span* begin() { return _head->_next; }
	Span* end() { return _head; }

	void Insert(Span* pos, Span* node)
	{
		assert(pos);
		assert(node);
		node->_next = pos;
		pos->_prev->_next = node;
		node->_prev = pos->_prev;
		pos->_prev = node;
	}

	void Erase(Span* pos)
	{
		assert(pos);
		assert(pos != _head);
		pos->_prev->_next = pos->_next;
		pos->_next->_prev = pos->_prev;
	}

	Span* popFront()
	{
		assert(_head->_next != _head);
		Span* node = _head->_next;
		Erase(node);
		return node;
	}

	void pushFront(Span* node)
	{
		Insert(begin(), node);
	}

	bool Empty()
	{
		return _head->_next == _head;
	}
private:
	Span* _head;
public:
	std::mutex _mtx; // 桶锁 - 多线程获取不同哈希桶下的对象时不需要加锁
};
