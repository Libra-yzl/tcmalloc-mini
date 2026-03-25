#pragma once
#include "common.hpp"
#ifdef _WIN32
#include <windows.h>
#else
//linux
#endif
using std::cout;
using std::endl;

#define __FLAG__

#ifndef __FLAG__
	static void* memoryAlloc(size_t page)
	{
	#ifdef _WIN32
		void* ptr = VirtualAlloc(0, page * (8 * 1024), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	#else
		//linux  brk() mmap()
	#endif
		if (ptr == nullptr) throw std::bad_alloc();
		return ptr;
	}
#endif

#define DEFAULT_MALLOC_SIZE (128*1024)
// 定长内存池
template <class T>
class FLMemPool
{
public:
	T* New()
	{
		T* obj = nullptr;

		// 重复利用空间
		if (_freelist)
		{
			void* next = *(void**)_freelist;
			obj = (T*)_freelist;
			_freelist = next;
		}
		else {
			// 32位/64位如果对象空间不够存放一个指针，则扩大空间
			size_t size = sizeof(T) <= sizeof(void*) ? sizeof(void*) : sizeof(T);
			if (_remain_bytes < size)
			{
				_remain_bytes = DEFAULT_MALLOC_SIZE;
				_memory = (char*)memoryAlloc(_remain_bytes /(8*1024));
				//_memory = (char*)malloc(_remain_bytes);
				if (_memory == nullptr)
				{
					throw std::bad_alloc();
				}
			}

			obj = (T*)_memory;
			_memory += size;
			_remain_bytes -= size;
		}

		// 显式调用对象的构造 - 定位new
		new(obj)T;

		return obj;
	}

	void Delete(T* obj)
	{
		obj->~T(); // 显式调用对象析构清理对象
		// 头插
		*(void**)obj = _freelist;
		_freelist = obj;
	}

private:
	char* _memory = nullptr; // 指向内存起始位置
	size_t _remain_bytes = 0; // 剩余的内存字节大小
	void* _freelist = nullptr; // 控制释放内存链表的头指针
};

struct TreeNode
{
	int _val;
	TreeNode* _left;
	TreeNode* _right;

	TreeNode(): _val(0), _left(nullptr), _right(nullptr)
	{}
};

void TestFLMemPool()
{
	const size_t Rounds = 10; // 申请释放的次数
	const size_t N = 100000; // 每次释放多少

	std::vector<TreeNode*> v1;
	v1.reserve(N);
	size_t begin1 = clock(); // 开始

	for (size_t i = 0; i < Rounds; ++i)
	{
		for (size_t j = 0; j < N; ++j)
		{
			v1.push_back(new TreeNode);
		}
		for (size_t j = 0; j < N; ++j)
		{
			delete v1[j];
		}
		v1.clear();
	}
	size_t end1 = clock(); // 结束

	std::vector<TreeNode*> v2;
	v2.reserve(N);
	FLMemPool<TreeNode> pool;
	size_t begin2 = clock(); // 开始
	for (size_t i = 0; i < Rounds; ++i)
	{
		for (size_t j = 0; j < N; ++j)
		{
			v2.push_back(pool.New());
		}
		for (size_t j = 0; j < N; ++j)
		{
			pool.Delete(v2[j]);
		}
		v2.clear();
	}
	size_t end2 = clock(); // 结束

	cout << "new cost time: " << end1 - begin1 << endl;
	cout << "pool cost time: " << end2 - begin2 << endl;
}
