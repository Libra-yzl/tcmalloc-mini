#pragma once
#include "common.hpp"
#include "PageCache.hpp"

static const int NUM_SPANLIST_ARR = 208; // 与FreeList的数组元素个数相同

class CentralCache
{
public:
	static CentralCache* GetInstance()
	{
		return &_instance;
	}

	// 从CentralCache获取一定数量的对象给ThreadCache
	size_t FetchRangeObj(void*& start, void*& end, size_t batch, size_t size)
	{
		size_t index = classSize::Index(size);
		//std::unique_lock<std::mutex> lock(_spanlists[index]._mtx); // RAII
		_spanlists[index]._mtx.lock(); // 加锁

		Span* span = getOneSpan(_spanlists[index], size);
		assert(span);
		assert(span->_freelist);
		
		// 从span中获取batch个对象
		// 如果不够的话有多少对象拿多少对象 最终返回实际拿到的对象数量
		start = span->_freelist;
		end = start;
		size_t actual = 1; // 实际获取到对象的数量 freelist不为空这里最少都有1个对象
		for (size_t i = 0; i < batch - 1 && Next(end) != nullptr; ++i)
		{
			end = Next(end);
			++actual;
		}
		span->_usecount += actual;
		// 断开链接 freelist->(start->1->2->end)->3->4->nullptr
		//         freelist->3->4->nullptr
		span->_freelist = Next(end); // 指向end的下一块对象空间
		Next(end) = nullptr; 

		//void* tmp = start;
		//int i = 0;
		//while (tmp && ++i) tmp = Next(tmp);
		//if (i != actual) int x = 1;

		_spanlists[index]._mtx.unlock(); // 解锁
		return actual;
	}

	// 获取一个非空的span
	Span* getOneSpan(SpanList& list, size_t size)
	{
		// 查找当前的spanlist中是否还有未分配的span
		Span* it = list.begin();
		while (it != list.end())
		{
			if (it->_freelist != nullptr) return it;
			it = it->_next;
		}
		// 到这里需要先把CentralCache的桶锁解开 如果其他线程有释放内存的操作不会被阻塞
		list._mtx.unlock();

		// 走到这里CentralCache一定为空了 找PageCache
		PageCache::getInstance()->_mtx.lock(); // 找PageCache时需要加锁
		Span* span = PageCache::getInstance()->newSpan(classSize::gainPageSize(size));
		span->_obj_size = size; // 保存申请的对象大小
		span->_use_flag = true;
		PageCache::getInstance()->_mtx.unlock(); // 申请完后解开pagecache的锁

		// 对获取的span进行切分 不需要再加回桶锁 因为这会其他线程还访问不到这个span 为什么？
		// 因为还没有挂到对应的位置 即使其他线程在访问那也访问不到这个span
		char* start = (char*)(span->_pageid << PAGE_SHIFT); // 通过页号计算span的起始位置
		size_t bytes = span->_n << PAGE_SHIFT; // 通过页数计算总字节数
		char* end = start + bytes;

		// 切分大块内存
		span->_freelist = start; // 取出一块做头 尾插
		char* tail = start;
		start += size;
		while (start < end)
		{
			Next(tail) = start;
			tail = start;
			start += size;
		}
		Next(tail) = nullptr;
		// 将这个span插入到spanlist中

		//void* tmp = start;
		//int i = 0;
		//while (tmp && ++i) tmp = Next(tmp);
		//if (i != bytes / size) int x = 1;

		list._mtx.lock();			// 向桶内插入时再加回锁
		list.pushFront(span);
		return span;
	}

	// 将一定数量的对象还给Span 不一定是一个span
	void ReclaListToSpans(void* start, size_t size)
	{
		size_t index = classSize::Index(size); // 计算对应桶的下标
		_spanlists[index]._mtx.lock();

		while (start)
		{
			void* next = Next(start);
			Span* span = PageCache::getInstance()->objForSpan(start);
			// 头插进span
			Next(start) = span->_freelist;
			span->_freelist = start;
			span->_usecount--; // 收回一个对象自减1 直到成为0
			if (span->_usecount == 0)
			{
				// span已全部回收完 可还给PageCache
				_spanlists[index].Erase(span);
				span->_freelist = nullptr;
				span->_next = nullptr;
				span->_prev = nullptr;

				_spanlists[index]._mtx.unlock(); // 这里解锁是为了允许其他线程也可以返回内存对象
				PageCache::getInstance()->_mtx.lock();
				PageCache::getInstance()->ReclaSpanToPageCache(span);
				PageCache::getInstance()->_mtx.unlock();
				_spanlists[index]._mtx.lock();
			}
			start = next;
		}

		_spanlists[index]._mtx.unlock();
	}
private:
	SpanList _spanlists[NUM_SPANLIST_ARR];
private:
	// 单例模式
	CentralCache()
	{ }
	CentralCache(const CentralCache&) = delete;
	CentralCache& operator=(const CentralCache&) = delete;
	static CentralCache _instance;
};
CentralCache CentralCache::_instance;