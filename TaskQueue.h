#pragma once
#include<queue>
#include<pthread.h>
using callback = void (*)(void* arg);

struct Task
{
	Task()
	{
		function = nullptr;
		arg = nullptr;
	}
	Task(callback f, void *a)
	{
		function = f;
		arg = a;
	}
	callback function;
	void* arg;
};
class TaskQueue
{
public:
	explicit TaskQueue();
	~TaskQueue();

	void addTask(Task task);
	Task takeTask();

	size_t taskNumber()
	{
		return m_taskQ.size();
	}


private:
	std::queue<Task> m_taskQ;
	pthread_mutex_t m_mutex;
};

