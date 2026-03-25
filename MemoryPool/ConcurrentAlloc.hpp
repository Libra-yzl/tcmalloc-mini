#pragma once
#include "common.hpp"
#include "ThreadCache.hpp"

static void* ConcurrentAlloc(size_t size)
{
	if (size > MAX_BYTES)
	{
		// 找堆
		size_t align = classSize::RoundUp(size); // 计算对齐数
		size_t page = align >> PAGE_SHIFT;
		PageCache::getInstance()->_mtx.lock();
		Span* span = PageCache::getInstance()->newSpan(page);
		span->_obj_size = size;
		PageCache::getInstance()->_mtx.unlock();
		void* ptr = (void*)(span->_pageid << PAGE_SHIFT);
		return ptr;
	}
	else 
	{
		// TLS变量每个线程独有一份
		if (pTLSThreadCache == nullptr)
		{
			static FLMemPool<ThreadCache> tcflmpool;
			//pTLSThreadCache = new ThreadCache;
			pTLSThreadCache = tcflmpool.New();
		}
		//cout << "thread id = " << std::this_thread::get_id() << " : " << pTLSThreadCache << endl;
		return pTLSThreadCache->Alloc(size);
	}
}

static void ConcurrentFree(void* ptr)
{
	Span* span = PageCache::getInstance()->objForSpan(ptr);
	size_t size = span->_obj_size;
	if (size > MAX_BYTES)
	{

		PageCache::getInstance()->_mtx.lock();
		PageCache::getInstance()->ReclaSpanToPageCache(span);
		PageCache::getInstance()->_mtx.unlock();
	}
	else 
	{
		assert(pTLSThreadCache);
		pTLSThreadCache->DeAlloc(ptr, size);
	}
}