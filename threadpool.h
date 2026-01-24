#ifndef THREADPOOL_H
#define THREADPOOL_H

#include "TaskQueue.h"
using namespace std;
class ThreadPool
{
public:
	explicit ThreadPool(int max, int min);
	~ThreadPool();

	//线程池获取任务
	void addTask(Task task);

	//获取总工作线程个数
	int getLiveNum()
	{
		pthread_mutex_lock(&mutexPool);
		int n = liveNum;
		pthread_mutex_unlock(&mutexPool);
		return n;
	}

	//获取忙线程个数
	int getBusyNum()
	{
		pthread_mutex_lock(&mutexPool);
		int n = busyNum;
		pthread_mutex_unlock(&mutexPool);
		return n;
	}

private:
	//工作线程入口函数
	static void* woker(void* arg);

	//管理线程入口函数
	static void* manager(void* arg);

private:
	TaskQueue taskqueue;
	pthread_t managerID;
	pthread_t *wokerIDs;

	int maxNum;
	int minNum;
	int liveNum = 0;
	int exitNum = 0;
	int busyNum = 0;

	pthread_mutex_t mutexPool;
	pthread_cond_t notEmpty;

	bool shutdown = false;
};

#endif // THREADPOOL_H