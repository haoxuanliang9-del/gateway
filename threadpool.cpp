#include "threadpool.h"
#include<string>
#include<string.h>
#include<unistd.h>
ThreadPool::ThreadPool(int max, int min)
	: maxNum(max)
	, minNum(min)
{
	do {
		if (pthread_mutex_init(&mutexPool, NULL) != 0 || pthread_cond_init(&notEmpty, NULL) != 0)
			break;

		wokerIDs = new pthread_t[maxNum];
		memset(wokerIDs, 0, maxNum * sizeof(pthread_t));
		for (int i = 0; i < minNum; i++)
		{
			if (pthread_create(&wokerIDs[i], NULL, &woker, this) == 0)
			{
				liveNum++;
			}
		}

		if (pthread_create(&managerID, NULL, &manager, this) != 0)
			break;

		return;
	} while (0);

	if (wokerIDs) delete[] wokerIDs;
}

ThreadPool::~ThreadPool()
{
	shutdown = true;
	pthread_join(managerID, NULL);

	for (int i = 0; i < liveNum; i++)
	{
		pthread_cond_signal(&notEmpty);
	}


	delete[] wokerIDs;

	pthread_mutex_destroy(&mutexPool);
	pthread_cond_destroy(&notEmpty);
}

void ThreadPool::addTask(Task task)
{
	if (shutdown)
		return;
	taskqueue.addTask(task);

	pthread_cond_signal(&notEmpty);
}


void* ThreadPool::woker(void* arg)
{
	ThreadPool* pool = static_cast<ThreadPool*>(arg);
	while (true) 
	{
		pthread_mutex_lock(&pool->mutexPool);//这个例子可有可无
		/*
		无：无论是否有资源都会被阻塞，且唤醒后被阻塞线程会依次获得mutex进入临界区，可能出现操作空队列情况
		if：只在无资源时阻塞，但仍存在操作空队列情况
		while：只在无资源时阻塞，且唤醒后依次抢到mutex后会再次检查是否有资源（有资源则进入临界区，无资源会再次被pthread_cond_wait阻塞）
		*/
		while(pool->taskqueue.taskNumber() == 0 && pool->shutdown==false)
		{
			pthread_cond_wait(&pool->notEmpty, &pool->mutexPool);//pthread_cond_wait无论是否有资源都会阻塞线程，直到被唤醒

			if (pool->exitNum > 0)
			{
				if (pool->liveNum > pool->minNum)
				{
					
					pthread_t tid = pthread_self();
					for (int i = 0; i < pool->liveNum; i++)
					{
						if (pool->wokerIDs[i] == tid)
						{
							pool->wokerIDs[i] = 0;
							break;
						}
					}
					pool->exitNum--;
					pool->liveNum--;
					pthread_mutex_unlock(&pool->mutexPool);
					pthread_exit(NULL);
				}
				else
				{
					pool->exitNum = 0;
				}
			}
		}
		if (pool->shutdown == true)
		{
			pthread_mutex_unlock(&pool->mutexPool);
			pthread_exit(NULL);
		}
			

		//取出一个任务
		Task t = pool->taskqueue.takeTask();

		//执行其中函数
		pool->busyNum++;
		pthread_mutex_unlock(&pool->mutexPool);
		t.function(t.arg);
		
		//更新busyNum

		pthread_mutex_lock(&pool->mutexPool);
		pool->busyNum--;
		pthread_mutex_unlock(&pool->mutexPool);

	}
	

	return nullptr;
}

void* ThreadPool::manager(void* arg)
{
	ThreadPool* pool = static_cast<ThreadPool*>(arg);
	while (!pool->shutdown)
	{
		sleep(3);

		pthread_mutex_lock(&pool->mutexPool);
		size_t queueSize = pool->taskqueue.taskNumber();
		int liveNum = pool->liveNum;
		int busyNum = pool->busyNum;
		pthread_mutex_unlock(&pool->mutexPool);

		if (static_cast<int>(queueSize) > liveNum && liveNum < pool->maxNum)
		{
			pthread_mutex_lock(&pool->mutexPool);
			int counter = 0;
			for (int i = 0; i < pool->maxNum && counter < 2 && pool->liveNum < pool->maxNum; ++i)
			{
				if (pool->wokerIDs[i] == 0)
				{
					pthread_create(&pool->wokerIDs[i], NULL, woker, pool);
					counter++;
					pool->liveNum++;
				}
			}
			pthread_mutex_unlock(&pool->mutexPool);
		}

		if (busyNum * 2 < liveNum && liveNum > pool->minNum)
		{
			pthread_mutex_lock(&pool->mutexPool);
			pool->exitNum = 2;
			pthread_mutex_unlock(&pool->mutexPool);

			for (int i = 0; i < 2; i++)
			{
				pthread_cond_signal(&pool->notEmpty);
			}
		}

	}

	return nullptr;
}
