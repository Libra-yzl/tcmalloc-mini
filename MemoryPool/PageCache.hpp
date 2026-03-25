#pragma once
#include "common.hpp"
#include "FLMemPool.hpp"


// 直接映射页数
static const size_t PAGE_NUM = 129; // 跳过0下标 不要0页
class PageCache
{
public:
	static PageCache* getInstance() { return &_instance; }

	Span* objForSpan(void* obj)
	{
		PAGE_ID id = (PAGE_ID)obj >> PAGE_SHIFT;
		std::unique_lock<std::mutex> lock(_mtx); // 这里不加锁就需要在访问时单独加锁解锁
		std::unordered_map<PAGE_ID, Span*>::iterator it = _idforspan.find(id);
		if (it != _idforspan.end())
		{
			return it->second;
		}
		assert(false); // 找不到一定是出错了
		return nullptr;
	}

	// 获取一个size页的span
	Span* newSpan(size_t npage)
	{
		assert(npage > 0);
		// 超过管理最大页的向堆申请
		if (npage > PAGE_NUM - 1)
		{
			void* ptr = memoryAlloc(npage);
			//Span* span = new Span;
			Span* span = _flmempool.New();
			span->_pageid = (PAGE_ID)ptr >> PAGE_SHIFT;
			span->_n = npage;

			_idforspan[span->_pageid] = span; // 建立映射
			return span;
		}
		else
		{
			if (!_spanlists[npage].Empty())
			{
				// 直接返回的也需要建立映射
				Span* span = _spanlists[npage].popFront();
				for (PAGE_ID i = 0; i < span->_n; ++i)
				{
					_idforspan[span->_pageid + i] = span;
				}
				return span;
			}
			// 检查后面的桶里面有没有span 如果有就切分
			for (size_t i = npage + 1; i < PAGE_NUM; ++i)
			{
				if (!_spanlists[i].Empty())
				{
					Span* nSpan = _spanlists[i].popFront();
					//Span* kSpan = new Span; // 这里为啥要new span？
					Span* kSpan = _flmempool.New();

					kSpan->_pageid = nSpan->_pageid;
					kSpan->_n = npage;

					nSpan->_pageid += npage;
					nSpan->_n -= npage;

					// 将切分过了的nspan挂到对应桶位置
					_spanlists[nSpan->_n].pushFront(nSpan);

					for (PAGE_ID i = 0; i < kSpan->_n; ++i)
					{
						_idforspan[kSpan->_pageid + i] = kSpan; // 这几页都是属于kSpan这个大块结构的 建立映射
					}

					// 将n-k的span与首尾页号建立映射关系
					_idforspan[nSpan->_pageid] = nSpan;
					_idforspan[nSpan->_pageid + nSpan->_n - 1] = nSpan;

					return kSpan;
				}
			}

			// 到这里说明整个pagecache都是空的了
			//Span* bigSpan = new Span; // 找堆申请
			Span* bigSpan = _flmempool.New();
			void* ptr = memoryAlloc(PAGE_NUM - 1);
			bigSpan->_pageid = (PAGE_ID)ptr >> PAGE_SHIFT;
			bigSpan->_n = PAGE_NUM - 1;

			_spanlists[bigSpan->_n].pushFront(bigSpan);

			return newSpan(npage); // 递归调用一次 保证有页可切
		}
	}

	// 回收span 合并页
	void ReclaSpanToPageCache(Span* span)
	{
		// 超过管理最大页的还给堆
		if (span->_n > PAGE_NUM - 1)
		{
			memoryFree((void*)(span->_pageid << PAGE_SHIFT));
			//delete span;
			_flmempool.Delete(span);
			return;
		}
		// 合并可以缓解内存碎片 - 外碎片
		// 向前合并
		while (true)
		{
			PAGE_ID prev_id = span->_pageid - 1;
			std::unordered_map<PAGE_ID, Span*>::iterator it = _idforspan.find(prev_id);
			if (it == _idforspan.end()) break; // 前面的页号没了 停止合并
			Span* prev_span = it->second;
			if (prev_span->_use_flag == true) break; // 前面的相邻页正在使用 停止合并
			if (prev_span->_n + span->_n > PAGE_NUM - 1) break; // 合并的页超过了管理的最大页 停止合并
			// 开始合并
			span->_pageid = prev_span->_pageid;
			span->_n += prev_span->_n;

			// 释放之前需要先将要释放的span从对应的SpanList中移除
			_spanlists[prev_span->_n].Erase(prev_span);
			//delete prev_span;
			_flmempool.Delete(prev_span);
		}
		// 向后合并
		while (true)
		{
			PAGE_ID next_id = span->_pageid + span->_n;
			std::unordered_map<PAGE_ID, Span*>::iterator it = _idforspan.find(next_id);
			if (it == _idforspan.end()) break; // 后面的页号没了 停止合并
			Span* next_span = it->second;
			if (next_span->_use_flag == true) break; // 后面的相邻页正在使用 停止合并
			if (next_span->_n + span->_n > PAGE_NUM - 1) break; // 合并的页超过了管理的最大页 停止合并
			// 开始合并
			span->_n += next_span->_n;

			// 释放之前需要先将要释放的span从对应的SpanList中移除
			_spanlists[next_span->_n].Erase(next_span);
			//delete next_span;
			_flmempool.Delete(next_span);
		}
		// 将合并后的span挂到对应位置
		_spanlists[span->_n].pushFront(span);
		span->_use_flag = false; // 确保不再使用
		// 将首尾页号映射存入idforspan中
		_idforspan[span->_pageid] = span;
		_idforspan[span->_pageid + span->_n - 1] = span; // 1000 5 1000-1004
	}

private:
	PageCache() {}
	PageCache(const PageCache&) = delete;
	PageCache& operator=(const PageCache&) = delete;

private:
	SpanList _spanlists[PAGE_NUM];
	static PageCache _instance;
	std::unordered_map<PAGE_ID, Span*> _idforspan; // 构建页号与对应span的映射 便于回收时快速找到对应span

	FLMemPool<Span> _flmempool; // 使用定长内存池申请对象
public:
	std::mutex _mtx;
};

PageCache PageCache::_instance;