#include "FLMemPool.hpp"
#include "ConcurrentAlloc.hpp"
#include <atomic>

void Alloc1()
{
	for (size_t i = 0; i < 3; ++i)
	{
		void* ptr = ConcurrentAlloc(5);
	}
}

void Alloc2()
{
	for (size_t i = 0; i < 3; ++i)
	{
		void* ptr = ConcurrentAlloc(7);
	}
}

void TestTLS()
{
	std::thread t1(Alloc1);
	t1.join();

	std::thread t2(Alloc2);
	t2.join();
}

void TestConcurrentAlloc()
{
	void* p1 = ConcurrentAlloc(1);
	void* p2 = ConcurrentAlloc(1);
	void* p3 = ConcurrentAlloc(1);
	void* p4 = ConcurrentAlloc(1);

	cout << p1 << endl;
	cout << p2 << endl;
	cout << p3 << endl;
	cout << p4 << endl;

	//for (size_t i = 0; i < 1024; ++i)
	//{
	//	void* p5 = ConcurrentAlloc(1);
	//}
	//void* p6 = ConcurrentAlloc(1);
}

void TestConcurrentDealloc()
{
	void* p1 = ConcurrentAlloc(1);
	void* p2 = ConcurrentAlloc(100);
	void* p3 = ConcurrentAlloc(1000);
	void* p4 = ConcurrentAlloc(2000);
	void* p5 = ConcurrentAlloc(1);
	void* p6 = ConcurrentAlloc(1);
	void* p7 = ConcurrentAlloc(2200);
	
	cout << p1 << endl;
	cout << p2 << endl;
	cout << p3 << endl;
	cout << p4 << endl;
	cout << p5 << endl;
	cout << p6 << endl;
	cout << p7 << endl;

	//ConcurrentFree(p1, 1);
	//ConcurrentFree(p2, 1);
	//ConcurrentFree(p3, 1);
	//ConcurrentFree(p4, 1);
	//ConcurrentFree(p5, 1);
	//ConcurrentFree(p6, 1);
	//ConcurrentFree(p7, 1);
	ConcurrentFree(p1);
	ConcurrentFree(p2);
	ConcurrentFree(p3);
	ConcurrentFree(p4);
	ConcurrentFree(p5);
	ConcurrentFree(p6);
	ConcurrentFree(p7);
}

void TestConcurrentAlloc1()
{
	std::vector<void*> vp;
	vp.reserve(5);
	for (size_t i = 0; i < 5; ++i)
	{
		void* p = ConcurrentAlloc(1);
		vp.emplace_back(p);
	}

	for (size_t i = 0; i < vp.size(); ++i)
	{
		//ConcurrentFree(vp[i], 1);
		ConcurrentFree(vp[i]);
	}
}

void TestConcurrentAlloc2()
{
	std::vector<void*> vp;
	for (size_t i = 0; i < 5; ++i)
	{
		void* p = ConcurrentAlloc(1);
		vp.emplace_back(p);
	}

	for (size_t i = 0; i < vp.size(); ++i)
	{
		ConcurrentFree(vp[i]);
	}
}

void Testthread()
{
	std::thread t1(TestConcurrentAlloc1);
	std::thread t2(TestConcurrentAlloc2);
	
	t1.join();
	t2.join();
}

void TestAlloc()
{
	void* ptr = ConcurrentAlloc(257 * 1024);
	//ConcurrentFree(ptr, 257 * 1024);
	ConcurrentFree(ptr);
	ptr = ConcurrentAlloc(129 * 8 * 1024);
	ConcurrentFree(ptr);
}


// ntimes 一轮申请和释放内存的次数
// rounds 轮次
void BenchmarkMalloc(size_t ntimes, size_t nworks, size_t rounds)
{
	std::vector<std::thread> vthread(nworks);
	std::atomic<size_t> malloc_costtime = 0;
	std::atomic<size_t> free_costtime = 0;

	for (size_t k = 0; k < nworks; ++k)
	{
		vthread[k] = std::thread([&, k]() {
			std::vector<void*> v;
			v.reserve(ntimes);

			for (size_t j = 0; j < rounds; ++j)
			{
				size_t begin1 = clock();
				for (size_t i = 0; i < ntimes; i++)
				{
					v.push_back(malloc(16));
					//v.push_back(malloc((16 + i) % 8192 + 1));
				}
				size_t end1 = clock();

				size_t begin2 = clock();
				for (size_t i = 0; i < ntimes; i++)
				{
					free(v[i]);
				}
				size_t end2 = clock();
				v.clear();

				malloc_costtime += (end1 - begin1);
				free_costtime += (end2 - begin2);
			}
			});
	}

	for (auto& t : vthread)
	{
		t.join();
	}

	printf("%zu个线程并发执行%zu轮次，每轮次malloc %zu次: 花费：%zu ms\n",
		nworks, rounds, ntimes, malloc_costtime.load());

	printf("%zu个线程并发执行%zu轮次，每轮次free %zu次: 花费：%zu ms\n",
		nworks, rounds, ntimes, free_costtime.load());

	printf("%zu个线程并发malloc&free %zu次，总计花费：%zu ms\n",
		nworks, nworks * rounds * ntimes, malloc_costtime.load() + free_costtime.load());
}


// 单轮次申请释放次数 线程数 轮次
void BenchmarkConcurrentMalloc(size_t ntimes, size_t nworks, size_t rounds)
{
	std::vector<std::thread> vthread(nworks);
	std::atomic<size_t> malloc_costtime = 0;
	std::atomic<size_t> free_costtime = 0;

	for (size_t k = 0; k < nworks; ++k)
	{
		vthread[k] = std::thread([&]() {
			std::vector<void*> v;
			v.reserve(ntimes);

			for (size_t j = 0; j < rounds; ++j)
			{
				size_t begin1 = clock();
				for (size_t i = 0; i < ntimes; i++)
				{
					//v.push_back(ConcurrentAlloc(16));
					v.push_back(ConcurrentAlloc((16 + i) % 8192 + 1));
				}
				size_t end1 = clock();

				size_t begin2 = clock();
				for (size_t i = 0; i < ntimes; i++)
				{
					ConcurrentFree(v[i]);
				}
				size_t end2 = clock();
				v.clear();

				malloc_costtime += (end1 - begin1);
				free_costtime += (end2 - begin2);
			}
			});
	}

	for (auto& t : vthread)
	{
		t.join();
	}

	printf("%zu个线程并发执行%zu轮次，每轮次concurrent alloc %zu次: 花费：%zu ms\n",
		nworks, rounds, ntimes, malloc_costtime.load());

	printf("%zu个线程并发执行%zu轮次，每轮次concurrent dealloc %zu次: 花费：%zu ms\n",
		nworks, rounds, ntimes, free_costtime.load());

	printf("%zu个线程并发concurrent alloc&dealloc %zu次，总计花费：%zu ms\n",
		nworks, nworks * rounds * ntimes, malloc_costtime.load() + free_costtime.load());
}

void TestBench()
{
	size_t n = 100000;
	cout << "==========================================================" << endl;
	BenchmarkConcurrentMalloc(n, 4, 10);
	cout << endl << endl;

	//BenchmarkMalloc(n, 4, 10);
	//cout << "==========================================================" << endl;

}

int main()
{
	//TestFLMemPool();
	//TestTLS();
	//TestConcurrentAlloc();
	//TestConcurrentDealloc();
	//Testthread();
	//TestAlloc();
	TestBench();
	return 0;
}

