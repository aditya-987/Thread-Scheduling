#include <stdio.h>
#include <stdlib.h>
#include <iostream>
#include <chrono>
#include <array>
#include <string>
#include <deque>
#include <queue>
#include <unistd.h>
#include <pthread.h>
#include "thread_types.h"
#include "worker_threads.h"
#include "timing_utils.h"

// pthread conditional variable to start/resume the thread
constexpr std::size_t kThreadCount = 4;
std::array<pthread_cond_t, kThreadCount> resume;

// pthread conditional variable to wait for threads to finish init
std::array<pthread_cond_t, kThreadCount> init;

// pthread conditional variable to signal when the thread's task is done
pthread_cond_t a_task_is_done;

// pthread conditional variable to allow the scheduler to wait for a thread to preempt
pthread_cond_t preempt_task;

// tcbs for each thread
std::array<ThreadCtrlBlk, kThreadCount> tcb;

// active scheduling mode: 0 = FIFO, 1 = EDF, 2 = RM
int active_schedule = 0;

struct ReadyTask
{
	int id;
	long priority;
	long sequence;
};

struct ReadyTaskCompare
{
	bool operator()(const ReadyTask& lhs, const ReadyTask& rhs) const
	{
		if (lhs.priority != rhs.priority) {
			return lhs.priority > rhs.priority;
		}

		return lhs.sequence > rhs.sequence;
	}
};

// ready queues of threads
std::deque<int> fifo_ready_queue;
std::priority_queue<ReadyTask, std::vector<ReadyTask>, ReadyTaskCompare> priority_ready_queue;
long ready_sequence = 0;

// number of tasks that did not miss deadline
int num_of_alive_tasks = 4;

// -1 = no thread working, <number> = thread <number> currently working
int running_thread = -1;

// 0 = don't preempt, 1 = preempt current running thread
int preempt = 0;

// mutex used to protect variables defined in this file
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

// mutex used for the task done pthread conditional variable
pthread_mutex_t taskDoneMutex = PTHREAD_MUTEX_INITIALIZER;

// marks the "start time"
std::chrono::steady_clock::time_point t_global_start;

// used to tell threads when to stop working (after 240 iterations)
int global_work = 0;

void fifo_schedule(void);
void edf_schedule(void);
void rm_schedule(void);

void enqueue_ready_task(int id)
{
	if (active_schedule == 0) {
		fifo_ready_queue.push_back(id);
		return;
	}

	long priority = (active_schedule == 1) ? tcb[id].deadline : tcb[id].period;
	priority_ready_queue.push(ReadyTask{id, priority, ready_sequence++});
}

bool ready_queue_empty(void)
{
	if (active_schedule == 0) {
		return fifo_ready_queue.empty();
	}

	return priority_ready_queue.empty();
}

int ready_queue_front_id(void)
{
	if (active_schedule == 0) {
		return fifo_ready_queue.front();
	}

	return priority_ready_queue.top().id;
}

void pop_ready_task(void)
{
	if (active_schedule == 0) {
		fifo_ready_queue.pop_front();
		return;
	}

	priority_ready_queue.pop();
}

bool ready_task_higher_priority(int candidate_id, int running_id)
{
	if (active_schedule == 1) {
		return tcb[candidate_id].deadline < tcb[running_id].deadline;
	}

	if (active_schedule == 2) {
		return tcb[candidate_id].period < tcb[running_id].period;
	}

	return false;
}

int main(int argc, char** argv)
{
	if(argc !=2 || atoi(argv[1]) < 0 || atoi(argv[1]) > 2)
	{
		std::cout << "[ERROR] Expecting 1 argument, but got " << argc-1 << std::endl;
		std::cout<< "[USAGE] p3_exec <0, 1, or 2>" << std::endl;
		return 0;
	}
	int schedule = atoi(argv[1]);
	active_schedule = schedule;

	// pthreads 
	std::array<pthread_t, kThreadCount> tid;
	std::array<bool, kThreadCount> thread_started{};

	// global start time
	t_global_start = std::chrono::steady_clock::now();

	// initialize all tcbs
	tcb[0].id = 0;
	tcb[0].task_time = 200;
	tcb[0].period = 1000;
	tcb[0].deadline = 1000;

	tcb[1].id = 1;
	tcb[1].task_time = 500;
	tcb[1].period = 2000;
	tcb[1].deadline = 2000;

	tcb[2].id = 2;
	tcb[2].task_time = 1000;
	tcb[2].period = 4000;
	tcb[2].deadline = 4000;

	tcb[3].id = 3;
	tcb[3].task_time = 1000;
	tcb[3].period = 6000;
	tcb[3].deadline = 6000;

	// initialize all pthread conditional variables
	for (std::size_t i = 0; i < kThreadCount; i++) {
		pthread_cond_init(&resume[i], NULL);
		pthread_cond_init(&init[i], NULL);
	}
	pthread_cond_init(&a_task_is_done, NULL);
	pthread_cond_init(&preempt_task, NULL);

	// allow all threads to work
	global_work = 1;
	std::cout << "[Main] Create worker threads" << std::endl;

	// create pthreads and pass their respective tcb as a parameter
	pthread_mutex_lock(&mutex);
	for (std::size_t i = 0; i < kThreadCount; i++) {
		if(pthread_create(&tid[i], NULL, threadfunc, &tcb[i])) {
			std::cerr << "Error creating thread" << std::endl;
			continue;
		}
		thread_started[i] = true;
		// Wait until the threads are ready and in the ready queue
		pthread_cond_wait(&init[i], &mutex);
	}
	pthread_mutex_unlock(&mutex);

	// Reset the global time and skip the initial wait
	t_global_start = std::chrono::steady_clock::now();

	for (int i = 0; i < 240; i++) {
		// Select scheduler based on argv[1]
		switch(schedule) {
			case 0:
				fifo_schedule();
				break;
			case 1:
				edf_schedule();
				break;
			case 2:
				rm_schedule();
				break;
		}

		// Wait until the next 100ms interval or until a task is done
		int sleep = (100 - (get_time_stamp() % 100)) % 100;
		pthread_mutex_lock(&mutex);
		int alive_tasks = num_of_alive_tasks;
		pthread_mutex_unlock(&mutex);
		if (alive_tasks > 0) {
			timed_wait_for_task_complition(sleep);
		} else {
			std::cout << "All the tasks missed the deadline" << std::endl;
			break;
		}
	}

	// after 240 iterations finish off all threads
	std::cout << "[Main] It's time to finish the threads" << std::endl;

	std::cout << "[Main] Locks" << std::endl;
	pthread_mutex_lock(&mutex);
	global_work = 0;
	pthread_mutex_unlock(&mutex);

	// signal all the processes in the ready queue so they finish
	pthread_mutex_lock(&mutex);
	while (!ready_queue_empty()) {
		pthread_cond_signal(&resume[ready_queue_front_id()]);
		pop_ready_task();
	}

	std::cout << "[Main] Unlocks" << std::endl;
	pthread_mutex_unlock(&mutex);

	for (std::size_t i = 0; i < kThreadCount; i++) {
		if (thread_started[i] && pthread_join(tid[i], NULL)) {
			std::cerr << "Error joining thread" << std::endl;
		}
	}

	return 0;
}
void fifo_schedule(void)
{
	pthread_mutex_lock(&mutex);

	if (!ready_queue_empty() && running_thread == -1){
		pthread_cond_signal(&(resume[ready_queue_front_id()]));
		pop_ready_task();

	}
	pthread_mutex_unlock(&mutex);
	// std::cout << running_thread << "end" << std::endl;

}

void edf_schedule(void)
{
	pthread_mutex_lock(&mutex);
	if (!ready_queue_empty()){
		if (running_thread != -1 && ready_task_higher_priority(ready_queue_front_id(), running_thread)) {
			preempt = 1;
			while (preempt) {
				pthread_cond_wait(&preempt_task, &mutex);
			}
		}

		if (!ready_queue_empty() && running_thread == -1) {
			pthread_cond_signal(&(resume[ready_queue_front_id()]));
			pop_ready_task();
		}
	}

	pthread_mutex_unlock(&mutex);
}

void rm_schedule(void)
{
	pthread_mutex_lock(&mutex);
	if (!ready_queue_empty()){
		if (running_thread != -1 && ready_task_higher_priority(ready_queue_front_id(), running_thread)) {
			preempt = 1;
			while (preempt) {
				pthread_cond_wait(&preempt_task, &mutex);
			}
		}

		if (!ready_queue_empty() && running_thread == -1) {
			pthread_cond_signal(&(resume[ready_queue_front_id()]));
			pop_ready_task();
		}
	}
	pthread_mutex_unlock(&mutex);
}
